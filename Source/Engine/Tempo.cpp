#include "Tempo.h"
#include <cmath>

namespace carrageenan
{

namespace
{
    // Onset strength: how much new energy arrives in each short frame (spectral flux),
    // for the whole spectrum and for the low end (kick / bass) separately.
    struct Onsets
    {
        std::vector<float> all, low;
        double framesPerSecond = 0.0;
        std::vector<std::array<float, 12>> chroma;   // harmony over time (for finding chord changes)
        double chromaFramesPerSecond = 0.0, chromaCentreSeconds = 0.0;
    };

    Onsets onsetEnvelope (const juce::AudioBuffer<float>& in, double sampleRate, double maxSeconds)
    {
        Onsets o;
        const int dec = juce::jmax (1, (int) std::round (sampleRate / 11025.0));
        const double sr = sampleRate / dec;
        const int total = juce::jmin (in.getNumSamples(), (int) (maxSeconds * sampleRate));
        std::vector<float> mono ((size_t) (total / dec));
        for (size_t i = 0; i < mono.size(); ++i)
        {
            float acc = 0;
            for (int j = 0; j < dec; ++j)
                for (int ch = 0; ch < in.getNumChannels(); ++ch)
                    acc += in.getSample (ch, (int) i * dec + j);
            mono[i] = acc / (float) (dec * juce::jmax (1, in.getNumChannels()));
        }

        constexpr int order = 9, size = 1 << order, hop = 64;
        if ((int) mono.size() < size * 4) return o;
        juce::dsp::FFT fft (order);
        juce::dsp::WindowingFunction<float> window ((size_t) size, juce::dsp::WindowingFunction<float>::hann, false);
        std::vector<float> frame ((size_t) size * 2), prev ((size_t) size / 2, 0.0f);
        const int lowBin = juce::jmax (2, (int) (160.0 / (sr / size)));

        for (size_t start = 0; start + size <= mono.size(); start += hop)
        {
            std::fill (frame.begin(), frame.end(), 0.0f);
            std::copy (mono.begin() + (long) start, mono.begin() + (long) start + size, frame.begin());
            window.multiplyWithWindowingTable (frame.data(), (size_t) size);
            fft.performFrequencyOnlyForwardTransform (frame.data(), true);
            float flux = 0, fluxLow = 0;
            for (int k = 1; k < size / 2; ++k)
            {
                const float m = std::log1p (100.0f * frame[(size_t) k]);   // log compression evens out loud and quiet parts
                const float d = m - prev[(size_t) k];
                if (d > 0) { flux += d; if (k <= lowBin) fluxLow += d; }
                prev[(size_t) k] = m;
            }
            o.all.push_back (flux);
            o.low.push_back (fluxLow);
        }
        o.framesPerSecond = sr / hop;

        // Chroma (pitch classes, 50-1000 Hz) in longer frames: the bass note / chord at each moment
        {
            constexpr int cOrder = 11, cSize = 1 << cOrder, cHop = 256;
            juce::dsp::FFT cfft (cOrder);
            juce::dsp::WindowingFunction<float> cwin ((size_t) cSize, juce::dsp::WindowingFunction<float>::hann, false);
            std::vector<float> cf ((size_t) cSize * 2);
            const double bin = sr / cSize;
            for (size_t start = 0; start + cSize <= mono.size(); start += cHop)
            {
                std::fill (cf.begin(), cf.end(), 0.0f);
                std::copy (mono.begin() + (long) start, mono.begin() + (long) start + cSize, cf.begin());
                cwin.multiplyWithWindowingTable (cf.data(), (size_t) cSize);
                cfft.performFrequencyOnlyForwardTransform (cf.data(), true);
                std::array<float, 12> c {};
                for (int k = (int) (50.0 / bin); k < (int) (1000.0 / bin); ++k)
                {
                    const double midi = 69.0 + 12.0 * std::log2 (k * bin / 440.0);
                    c[(size_t) (((int) std::round (midi)) % 12 + 12) % 12] += cf[(size_t) k] * cf[(size_t) k];
                }
                o.chroma.push_back (c);
            }
            o.chromaFramesPerSecond = sr / cHop;
            o.chromaCentreSeconds = 0.5 * cSize / sr;   // frame f is centred at f / fps + this
        }

        // Remove the slow trend and keep only rises
        auto clean = [] (std::vector<float>& v)
        {
            const int w = 16;
            std::vector<float> out (v.size());
            double sum = 0;
            for (int i = 0; i < (int) v.size(); ++i)
            {
                sum += v[(size_t) i];
                if (i >= 2 * w + 1) sum -= v[(size_t) (i - 2 * w - 1)];
                const int count = juce::jmin (i + 1, 2 * w + 1);
                const int centre = i - w;
                if (centre >= 0)
                    out[(size_t) centre] = juce::jmax (0.0f, v[(size_t) centre] - (float) (sum / count));
            }
            v.swap (out);
        };
        clean (o.all);
        clean (o.low);
        // put the low-end envelope on the same scale as the full one
        double sa = 0, sl = 0;
        for (auto v : o.all) sa += v;
        for (auto v : o.low) sl += v;
        if (sl > 0)
            for (auto& v : o.low) v *= (float) (sa / sl);
        return o;
    }

    float sampleAt (const std::vector<float>& v, double pos)
    {
        if (pos < 0 || pos >= (double) v.size() - 1) return 0.0f;
        const int i = (int) pos;
        const float f = (float) (pos - i);
        return v[(size_t) i] * (1.0f - f) + v[(size_t) i + 1] * f;
    }

    // How well beats every `period` frames line up with onsets, at the best phase.
    // Beats are where the low end (kick, bass) hits as well; off-beats are often just hats.
    double gridScore (const std::vector<float>& env, const std::vector<float>& low, double period, double& bestPhase)
    {
        double best = -1;
        const int phases = juce::jmax (8, (int) (period * 2.0));
        for (int p = 0; p < phases; ++p)
        {
            const double phase = period * p / phases;
            double s = 0;
            int n = 0;
            for (double pos = phase; pos < (double) env.size() - 1; pos += period, ++n)
                s += sampleAt (env, pos) + sampleAt (low, pos);
            s /= juce::jmax (1, n);
            if (s > best) { best = s; bestPhase = phase; }
        }
        return best;
    }
}

TempoGuess analyseTempo (const juce::AudioBuffer<float>& in, double sampleRate, double maxSeconds)
{
    TempoGuess g;
    if (sampleRate <= 0 || in.getNumSamples() < (int) (sampleRate * 4.0)) return g;   // need a few seconds
    const auto o = onsetEnvelope (in, sampleRate, maxSeconds);
    if (o.all.size() < 200) return g;
    const auto& env = o.all;
    const double fps = o.framesPerSecond;

    double energy = 0;
    for (auto v : env) energy += (double) v * v;
    if (energy <= 1e-9) return g;

    // 1. Autocorrelation. A real beat repeats every 2 and 4 beats too (bars), so each candidate
    //    is scored on its multiples as well; then weighted towards ~120 BPM (how people hear tempo).
    const int minLag = (int) std::floor (fps * 60.0 / 220.0), maxLag = (int) std::ceil (fps * 60.0 / 50.0);
    const int acMax = juce::jmin ((int) env.size() / 2, maxLag * 4 + 2);
    std::vector<double> ac ((size_t) acMax + 1, 0.0);
    for (int lag = minLag; lag <= acMax; ++lag)
    {
        double s = 0;
        for (size_t i = 0; i + (size_t) lag < env.size(); ++i)
            s += (double) env[i] * env[i + (size_t) lag];
        ac[(size_t) lag] = s / (double) (env.size() - (size_t) lag);
    }
    auto acAt = [&ac, acMax] (int lag) { return lag <= acMax ? ac[(size_t) lag] : 0.0; };
    double bestScore = -1, secondScore = -1;
    int bestLag = 0;
    for (int lag = minLag + 1; lag <= maxLag; ++lag)
    {
        const bool peak = ac[(size_t) lag] >= ac[(size_t) lag - 1] && ac[(size_t) lag] >= ac[(size_t) lag + 1];
        if (! peak) continue;
        const double bpm = 60.0 * fps / lag;
        const double prior = std::exp (-0.5 * std::pow (std::log2 (bpm / 120.0) / 1.0, 2.0));
        const double score = (acAt (lag) + 0.5 * acAt (2 * lag) + 0.25 * acAt (4 * lag)) * prior;
        if (score > bestScore) { secondScore = bestScore; bestScore = score; bestLag = lag; }
        else if (score > secondScore) secondScore = score;
    }
    if (bestLag == 0) return g;

    // 2. Refine: search tempos near the estimate for the grid that best fits the whole track
    const double rough = 60.0 * fps / bestLag;
    double bestBpm = rough, bestFit = -1, bestPhase = 0;
    for (double bpm = rough * 0.96; bpm <= rough * 1.04; bpm += 0.05)
    {
        double phase = 0;
        const double fit = gridScore (env, o.low, 60.0 * fps / bpm, phase);
        if (fit > bestFit) { bestFit = fit; bestBpm = bpm; bestPhase = phase; }
    }
    for (double bpm = bestBpm - 0.06; bpm <= bestBpm + 0.06; bpm += 0.005)
    {
        double phase = 0;
        const double fit = gridScore (env, o.low, 60.0 * fps / bpm, phase);
        if (fit > bestFit) { bestFit = fit; bestBpm = bpm; bestPhase = phase; }
    }
    // Most produced music sits on a whole (or half) BPM: snap when it's that close
    const double whole = std::round (bestBpm), half = std::round (bestBpm * 2.0) / 2.0;
    if (std::abs (bestBpm - whole) < 0.04) bestBpm = whole;
    else if (std::abs (bestBpm - half) < 0.03) bestBpm = half;
    {
        double phase = 0;
        gridScore (env, o.low, 60.0 * fps / bestBpm, phase);
        bestPhase = phase;
    }

    // 3. Which beat is the "1"? Two clues: the kick tends to land there (that separates 1 and 3
    //    from 2 and 4), and chords / bass notes tend to change there (that separates 1 from 3).
    const double period = 60.0 * fps / bestBpm;
    double hitScore[4] {}, changeScore[4] {};
    for (int b = 0; b < 4; ++b)
        for (double pos = bestPhase + b * period; pos < (double) o.low.size() - 1; pos += 4 * period)
            hitScore[b] += sampleAt (o.low, pos) + 0.5 * sampleAt (env, pos);
    {
        // average harmony during each beat, then how different it is from the beat before
        const double beatSecs = 60.0 / bestBpm, startSecs = bestPhase / fps;
        std::vector<std::array<float, 12>> beats;
        for (double t = startSecs; ; t += beatSecs)
        {
            // frames centred inside this beat (skipping the first bit, where the drum hit is)
            const double from = t + 0.25 * beatSecs - o.chromaCentreSeconds, to = t + beatSecs - o.chromaCentreSeconds;
            const int f0 = juce::jmax (0, (int) std::ceil (from * o.chromaFramesPerSecond)), f1 = (int) (to * o.chromaFramesPerSecond);
            if (f1 >= (int) o.chroma.size()) break;
            if (f1 <= f0) { beats.push_back ({}); continue; }
            std::array<float, 12> avg {};
            for (int f = f0; f < f1; ++f)
                for (int i = 0; i < 12; ++i) avg[(size_t) i] += o.chroma[(size_t) f][(size_t) i];
            beats.push_back (avg);
        }
        for (size_t i = 1; i < beats.size(); ++i)
        {
            double dot = 0, na = 0, nb = 0;
            for (int k = 0; k < 12; ++k)
            {
                dot += (double) beats[i][(size_t) k] * beats[i - 1][(size_t) k];
                na += (double) beats[i][(size_t) k] * beats[i][(size_t) k];
                nb += (double) beats[i - 1][(size_t) k] * beats[i - 1][(size_t) k];
            }
            if (na > 0 && nb > 0)
                changeScore[i % 4] += 1.0 - dot / std::sqrt (na * nb);
        }
    }
    double hitMax = 1e-12, changeMax = 1e-12;
    for (int b = 0; b < 4; ++b) { hitMax = juce::jmax (hitMax, hitScore[b]); changeMax = juce::jmax (changeMax, changeScore[b]); }
    double bestBar = -1;
    int barPhase = 0;
    for (int b = 0; b < 4; ++b)
    {
        const double sc = hitScore[b] / hitMax + 0.8 * changeScore[b] / changeMax;
        if (sc > bestBar) { bestBar = sc; barPhase = b; }
    }

    // Frames are centred half a window later than where they start
    // (measured: with log compression the flux peaks as a hit enters the window, so this is
    //  most of a window length)
    const double windowSeconds = 512.0 / (sampleRate / juce::jmax (1, (int) std::round (sampleRate / 11025.0)));
    const double frameDelay = 0.75 * windowSeconds;
    g.bpm = bestBpm;
    g.firstBeatSeconds = juce::jmax (0.0, bestPhase / fps + frameDelay);
    g.firstDownbeatSeconds = juce::jmax (0.0, (bestPhase + barPhase * period) / fps + frameDelay);
    g.confidence = juce::jlimit (0.0, 1.0, secondScore > 0 ? (bestScore / secondScore - 1.0) * 2.0 : 1.0);
    g.valid = true;
    return g;
}

juce::String describeTempo (double bpm)
{
    if (bpm <= 0) return "Tempo unclear";
    const bool whole = std::abs (bpm - std::round (bpm)) < 0.01;
    return (whole ? juce::String ((int) std::round (bpm)) : juce::String (bpm, std::abs (bpm * 2 - std::round (bpm * 2)) < 0.01 ? 1 : 2)) + " BPM";
}

} // namespace carrageenan
