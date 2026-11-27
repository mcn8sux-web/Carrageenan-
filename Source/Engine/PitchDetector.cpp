#include "PitchDetector.h"
#include <algorithm>

namespace carrageenan
{

void PitchDetector::setSampleRate (double sr, double lowestHz)
{
    sampleRate = sr;
    // Analyse at ~22-24 kHz: plenty for tuning, and 4x less work at 88.2/96 kHz.
    decimation = std::max (1, (int) std::floor (sr / 22000.0));
    const double rate = sr / decimation;
    maxLag = (int) std::ceil (rate / lowestHz) + 2;
    window = maxLag;                       // integration window = longest period
    buffer.assign ((size_t) ((window + maxLag) * decimation), 0.0f);
    work.assign ((size_t) (window + maxLag), 0.0f);
    diff.assign ((size_t) maxLag + 1, 0.0);
}

PitchDetector::Result PitchDetector::analyse (const float* samples)
{
    Result r;
    const int n = window + maxLag;

    // Decimate with a simple box filter (removes most aliasing above the tuning range)
    double energy = 0.0;
    for (int i = 0; i < n; ++i)
    {
        float s = 0.0f;
        for (int k = 0; k < decimation; ++k)
            s += samples[i * decimation + k];
        s /= (float) decimation;
        work[(size_t) i] = s;
        energy += (double) s * s;
    }
    const double rms = std::sqrt (energy / n);
    r.levelDb = 20.0 * std::log10 (std::max (rms, 1.0e-9));
    if (r.levelDb < -55.0)
        return r;

    // Remove DC
    double mean = 0.0;
    for (int i = 0; i < n; ++i) mean += work[(size_t) i];
    mean /= n;
    for (int i = 0; i < n; ++i) work[(size_t) i] -= (float) mean;

    // YIN difference function and cumulative mean normalised difference
    diff[0] = 1.0;
    double running = 0.0;
    const double rate = sampleRate / decimation;
    const int minLag = std::max (2, (int) (rate / 1400.0));
    for (int tau = 1; tau <= maxLag; ++tau)
    {
        double d = 0.0;
        const float* a = work.data();
        const float* b = work.data() + tau;
        for (int j = 0; j < window; ++j)
        {
            const double x = (double) a[j] - (double) b[j];
            d += x * x;
        }
        running += d;
        diff[(size_t) tau] = running > 0.0 ? d * tau / running : 1.0;
    }

    // First dip under the threshold, then walk down to its minimum
    const double threshold = 0.15;
    int best = -1;
    for (int tau = minLag; tau < maxLag; ++tau)
    {
        if (diff[(size_t) tau] < threshold)
        {
            while (tau + 1 < maxLag && diff[(size_t) tau + 1] < diff[(size_t) tau])
                ++tau;
            best = tau;
            break;
        }
    }
    if (best < 0)
    {
        // no clear dip: take the global minimum if it's reasonably periodic
        best = minLag;
        for (int tau = minLag; tau < maxLag; ++tau)
            if (diff[(size_t) tau] < diff[(size_t) best])
                best = tau;
        if (diff[(size_t) best] > 0.35)
            return r;
    }

    // Parabolic interpolation for sub-sample accuracy
    double lag = best;
    if (best > 1 && best < maxLag)
    {
        const double y0 = diff[(size_t) best - 1], y1 = diff[(size_t) best], y2 = diff[(size_t) best + 1];
        const double den = y0 - 2.0 * y1 + y2;
        if (std::abs (den) > 1.0e-12)
            lag += 0.5 * (y0 - y2) / den;
    }

    r.found = true;
    r.frequency = rate / lag;
    r.confidence = std::clamp (1.0 - diff[(size_t) best], 0.0, 1.0);
    return r;
}

} // namespace carrageenan
