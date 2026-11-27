#include "ExportDsp.h"
#include <deque>

namespace carrageenan::dsp
{

// ----------------------------------------------------------------------------
//  Loudness (BS.1770-4)
// ----------------------------------------------------------------------------
namespace
{
struct Biquad
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    double process (double x)
    {
        const double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
};

void makeKWeighting (double sr, Biquad& shelf, Biquad& highPass)
{
    {   // stage 1: high shelf (head effects)
        const double f0 = 1681.974450955533, G = 3.999843853973347, Q = 0.7071752369554196;
        const double K = std::tan (juce::MathConstants<double>::pi * f0 / sr);
        const double Vh = std::pow (10.0, G / 20.0);
        const double Vb = std::pow (Vh, 0.4996667741545416);
        const double a0 = 1.0 + K / Q + K * K;
        shelf.b0 = (Vh + Vb * K / Q + K * K) / a0;
        shelf.b1 = 2.0 * (K * K - Vh) / a0;
        shelf.b2 = (Vh - Vb * K / Q + K * K) / a0;
        shelf.a1 = 2.0 * (K * K - 1.0) / a0;
        shelf.a2 = (1.0 - K / Q + K * K) / a0;
    }
    {   // stage 2: RLB high-pass
        const double f0 = 38.13547087602444, Q = 0.5003270373238773;
        const double K = std::tan (juce::MathConstants<double>::pi * f0 / sr);
        const double a0 = 1.0 + K / Q + K * K;
        highPass.b0 = 1.0; highPass.b1 = -2.0; highPass.b2 = 1.0;
        highPass.a1 = 2.0 * (K * K - 1.0) / a0;
        highPass.a2 = (1.0 - K / Q + K * K) / a0;
    }
}
} // namespace

double integratedLoudness (const juce::AudioBuffer<float>& audio, double sr)
{
    const int numCh = juce::jmin (2, audio.getNumChannels());
    const int n = audio.getNumSamples();
    if (numCh == 0 || n == 0 || sr <= 0)
        return -std::numeric_limits<double>::infinity();

    // K-weighted squares, summed per 100 ms step
    const int step = (int) std::round (sr * 0.1);
    const int numSteps = n / step;
    if (numSteps < 4)
        return -std::numeric_limits<double>::infinity();
    std::vector<double> stepEnergy ((size_t) numSteps, 0.0);
    for (int ch = 0; ch < numCh; ++ch)
    {
        Biquad s, h;
        makeKWeighting (sr, s, h);
        const float* d = audio.getReadPointer (ch);
        for (int i = 0; i < numSteps * step; ++i)
        {
            const double y = h.process (s.process (d[i]));
            stepEnergy[(size_t) (i / step)] += y * y;
        }
    }

    // 400 ms blocks with 75% overlap
    std::vector<double> blocks;
    for (int b = 0; b + 4 <= numSteps; ++b)
    {
        const double e = (stepEnergy[(size_t) b] + stepEnergy[(size_t) b + 1] + stepEnergy[(size_t) b + 2] + stepEnergy[(size_t) b + 3]) / (4.0 * step);
        blocks.push_back (e);
    }
    auto loud = [] (double z) { return -0.691 + 10.0 * std::log10 (juce::jmax (z, 1.0e-20)); };

    double sum = 0; int count = 0;
    for (auto z : blocks)
        if (loud (z) > -70.0) { sum += z; ++count; }
    if (count == 0)
        return -std::numeric_limits<double>::infinity();
    const double relativeGate = loud (sum / count) - 10.0;

    sum = 0; count = 0;
    for (auto z : blocks)
        if (loud (z) > -70.0 && loud (z) > relativeGate) { sum += z; ++count; }
    return count > 0 ? loud (sum / count) : -std::numeric_limits<double>::infinity();
}

// ----------------------------------------------------------------------------
//  True peak (4x oversampling, linked across channels)
// ----------------------------------------------------------------------------
namespace
{
// Returns, for every input sample, the largest absolute value of the 4x
// oversampled signal around it (all channels linked).
std::vector<float> truePeakEnvelope (const juce::AudioBuffer<float>& audio)
{
    const int numCh = audio.getNumChannels();
    const int n = audio.getNumSamples();
    std::vector<float> env ((size_t) n, 0.0f);
    if (n == 0 || numCh == 0)
        return env;

    const int chunk = 4096;
    juce::dsp::Oversampling<float> os ((size_t) numCh, 2, juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, true, true);
    os.initProcessing ((size_t) chunk);
    const int latency = (int) std::round (os.getLatencyInSamples());

    // Feed the signal followed by enough silence to flush the filter latency.
    const int total = n + latency + chunk;
    juce::AudioBuffer<float> block (numCh, chunk);
    for (int start = 0; start < total; start += chunk)
    {
        const int len = juce::jmin (chunk, total - start);
        block.clear();
        for (int ch = 0; ch < numCh; ++ch)
        {
            const int avail = juce::jlimit (0, len, n - start);
            if (avail > 0)
                block.copyFrom (ch, 0, audio, ch, start, avail);
        }
        juce::dsp::AudioBlock<float> b (block.getArrayOfWritePointers(), (size_t) numCh, (size_t) len);
        auto up = os.processSamplesUp (b);
        for (size_t ch = 0; ch < up.getNumChannels(); ++ch)
        {
            const float* d = up.getChannelPointer (ch);
            for (int i = 0; i < len * 4; ++i)
            {
                const int src = start + i / 4 - latency;
                if (src >= 0 && src < n)
                    env[(size_t) src] = juce::jmax (env[(size_t) src], std::abs (d[i]));
            }
        }
        os.processSamplesDown (b); // keep the oversampler's state consistent
    }
    // Never report less than the plain sample peak.
    for (int ch = 0; ch < numCh; ++ch)
    {
        const float* d = audio.getReadPointer (ch);
        for (int i = 0; i < n; ++i)
            env[(size_t) i] = juce::jmax (env[(size_t) i], std::abs (d[i]));
    }
    return env;
}
} // namespace

float truePeak (const juce::AudioBuffer<float>& audio)
{
    auto env = truePeakEnvelope (audio);
    float p = 0.0f;
    for (auto v : env)
        p = juce::jmax (p, v);
    return p;
}

void applyGainDb (juce::AudioBuffer<float>& audio, float db)
{
    audio.applyGain (juce::Decibels::decibelsToGain (db, -200.0f));
}

// ----------------------------------------------------------------------------
//  Limiter
// ----------------------------------------------------------------------------
float limitTruePeak (juce::AudioBuffer<float>& audio, double sr, float ceilingDb, float lookaheadMs, float releaseMs)
{
    const int n = audio.getNumSamples();
    if (n == 0)
        return 0.0f;
    const float ceiling = juce::Decibels::decibelsToGain (ceilingDb);
    float maxReduction = 1.0f;

    for (int pass = 0; pass < 4; ++pass)
    {
        auto env = truePeakEnvelope (audio);
        bool over = false;
        for (auto v : env)
            if (v > ceiling) { over = true; break; }
        if (! over)
            break;

        // Gain needed at each sample (a little extra headroom on later passes)
        const float target = ceiling * (pass == 0 ? 1.0f : std::pow (0.995f, (float) pass));
        std::vector<float> g ((size_t) n);
        for (int i = 0; i < n; ++i)
            g[(size_t) i] = env[(size_t) i] > target ? target / env[(size_t) i] : 1.0f;

        // 1) sliding minimum looking ahead W samples
        const int W = juce::jmax (1, (int) (sr * lookaheadMs / 1000.0));
        std::vector<float> m ((size_t) n);
        std::deque<int> q;
        for (int i = n - 1; i >= 0; --i)
        {
            while (! q.empty() && g[(size_t) q.back()] >= g[(size_t) i]) q.pop_back();
            q.push_back (i);
            while (q.front() > i + W - 1) q.pop_front();
            m[(size_t) i] = g[(size_t) q.front()];
        }
        // 2) moving average over the previous W samples: smooth attack, never above g
        std::vector<float> a ((size_t) n);
        double acc = 0.0;
        for (int i = 0; i < n; ++i)
        {
            acc += m[(size_t) i];
            if (i >= W) acc -= m[(size_t) (i - W)];
            const int count = juce::jmin (i + 1, W);
            // pad the start with 1.0 (no reduction) for a full window
            a[(size_t) i] = (float) ((acc + (W - count) * 1.0) / W);
        }
        // 3) release: gain may only rise slowly
        const float rel = 1.0f - std::exp (-1.0f / (float) (sr * releaseMs / 1000.0));
        float r = 1.0f;
        for (int i = 0; i < n; ++i)
        {
            r = juce::jmin (a[(size_t) i], r + (1.0f - r) * rel);
            r = juce::jmin (r, g[(size_t) i]);
            maxReduction = juce::jmin (maxReduction, r);
            for (int ch = 0; ch < audio.getNumChannels(); ++ch)
                audio.getWritePointer (ch)[i] *= r;
        }
    }

    // Guarantee: if anything is still over (filter ringing), turn the whole file down to fit.
    const float finalPeak = truePeak (audio);
    if (finalPeak > ceiling)
    {
        audio.applyGain (ceiling / finalPeak * 0.999f);
        maxReduction = juce::jmin (maxReduction, ceiling / finalPeak);
    }
    return -toDb (maxReduction);
}

void addTpdfDither16 (juce::AudioBuffer<float>& audio, juce::Random& rng)
{
    const float lsb = 1.0f / 32768.0f;
    for (int ch = 0; ch < audio.getNumChannels(); ++ch)
    {
        auto* d = audio.getWritePointer (ch);
        for (int i = 0; i < audio.getNumSamples(); ++i)
            d[i] += (rng.nextFloat() - rng.nextFloat()) * lsb;
    }
}

juce::AudioBuffer<float> resample (const juce::AudioBuffer<float>& in, double fromRate, double toRate)
{
    if (std::abs (fromRate - toRate) < 0.5)
        return in;
    const double ratio = fromRate / toRate;
    const int outLen = (int) std::floor (in.getNumSamples() / ratio);
    juce::AudioBuffer<float> out (in.getNumChannels(), outLen);
    for (int ch = 0; ch < in.getNumChannels(); ++ch)
    {
        juce::WindowedSincInterpolator interp;
        interp.process (ratio, in.getReadPointer (ch), out.getWritePointer (ch), outLen, in.getNumSamples(), 0);
    }
    return out;
}

SafeExportResult makeSafe (juce::AudioBuffer<float>& audio, double sr, bool normalise, double targetLufs, float ceilingDb)
{
    SafeExportResult r;
    r.loudnessBefore = integratedLoudness (audio, sr);
    r.peakBeforeDb = toDb (truePeak (audio));
    if (normalise && std::isfinite (r.loudnessBefore))
        applyGainDb (audio, (float) (targetLufs - r.loudnessBefore));
    r.maxReductionDb = limitTruePeak (audio, sr, ceilingDb);
    r.loudnessAfter = integratedLoudness (audio, sr);

    // Limiting removes some loudness; push back towards the target a couple of times
    // (like a mastering maximiser), but stop before it would squash the song.
    for (int i = 0; normalise && i < 3 && std::isfinite (r.loudnessAfter)
                    && r.loudnessAfter < targetLufs - 0.5 && r.maxReductionDb < 10.0f; ++i)
    {
        applyGainDb (audio, (float) (targetLufs - r.loudnessAfter));
        r.maxReductionDb = juce::jmax (r.maxReductionDb, limitTruePeak (audio, sr, ceilingDb));
        r.loudnessAfter = integratedLoudness (audio, sr);
    }
    r.peakAfterDb = toDb (truePeak (audio));
    return r;
}

} // namespace carrageenan::dsp
