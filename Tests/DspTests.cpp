// Headless checks for the "safe export" DSP: run CarrageenanTests after building with -DCARRAGEENAN_BUILD_TESTS=ON
#include "Engine/ExportDsp.h"
#include "Engine/PitchDetector.h"
#include <cstdio>

using namespace carrageenan::dsp;

static int failures = 0;
static void check (bool ok, const char* what, double value)
{
    std::printf ("%s  %-58s %8.3f\n", ok ? "PASS" : "FAIL", what, value);
    if (! ok) ++failures;
}

static juce::AudioBuffer<float> sine (double sr, double seconds, double freq, float amp, int channels = 2)
{
    juce::AudioBuffer<float> b (channels, (int) (sr * seconds));
    for (int ch = 0; ch < channels; ++ch)
        for (int i = 0; i < b.getNumSamples(); ++i)
            b.setSample (ch, i, amp * (float) std::sin (juce::MathConstants<double>::twoPi * freq * i / sr));
    return b;
}

int main()
{
    const double sr = 48000.0;

    // EBU Tech 3341 style reference: a 1 kHz stereo sine at -23 dBFS reads -23 LUFS.
    {
        auto b = sine (sr, 20.0, 1000.0, juce::Decibels::decibelsToGain (-23.0f));
        const double l = integratedLoudness (b, sr);
        check (std::abs (l - (-23.0)) < 0.1, "1 kHz sine at -23 dBFS measures -23 LUFS", l);
    }
    {
        auto b = sine (44100.0, 10.0, 1000.0, juce::Decibels::decibelsToGain (-18.0f));
        const double l = integratedLoudness (b, 44100.0);
        check (std::abs (l - (-18.0)) < 0.1, "same at 44.1 kHz, -18 dBFS", l);
    }

    // Inter-sample peak: fs/4 sine at 45 degrees phase has true peak 3 dB above its samples.
    {
        juce::AudioBuffer<float> b (1, 48000);
        for (int i = 0; i < b.getNumSamples(); ++i)
            b.setSample (0, i, 0.5f * (float) std::sin (juce::MathConstants<double>::halfPi * i + juce::MathConstants<double>::pi / 4));
        const float samplePeak = b.getMagnitude (0, 0, b.getNumSamples());
        const float tp = truePeak (b);
        check (toDb (tp) - toDb (samplePeak) > 2.5f, "true peak finds +3 dB inter-sample overs", toDb (tp) - toDb (samplePeak));
    }

    // A mix that clips at +4 dB (like the user's 032122.mp3) comes out under -1 dBTP.
    {
        auto b = sine (sr, 6.0, 110.0, 0.6f);
        auto hits = sine (sr, 6.0, 2500.0, 1.0f);
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < b.getNumSamples(); ++i)
            {
                const float env = (i % 24000) < 2400 ? 1.0f : 0.0f; // loud transient twice a second
                b.addSample (ch, i, hits.getSample (ch, i) * env);
            }
        check (toDb (truePeak (b)) > 3.0f, "test mix starts above +3 dBTP", toDb (truePeak (b)));
        auto r = makeSafe (b, sr, true, -14.0, -1.0f);
        check (r.peakAfterDb <= -0.99f, "after safe export: true peak <= -1.0 dBTP", r.peakAfterDb);
        check (std::abs (r.loudnessAfter - (-14.0)) < 1.5, "loudness close to -14 LUFS target", r.loudnessAfter);
    }

    // Quiet material is turned up to target without clipping.
    {
        auto b = sine (sr, 10.0, 220.0, juce::Decibels::decibelsToGain (-30.0f));
        auto r = makeSafe (b, sr, true, -14.0, -1.0f);
        check (std::abs (r.loudnessAfter - (-14.0)) < 0.3, "quiet song normalised to -14 LUFS", r.loudnessAfter);
        check (r.peakAfterDb <= -0.99f, "and stays under the ceiling", r.peakAfterDb);
    }

    // Loud target (-9 LUFS) on dense material still never exceeds the ceiling.
    {
        // drum-like: decaying noise bursts every 1/8 note over a bass sine (high crest factor)
        auto b = sine (sr, 8.0, 55.0, 0.3f);
        juce::Random rng (1);
        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            const float t = (float) (i % 12000) / (float) sr;
            const float hit = (rng.nextFloat() * 2.0f - 1.0f) * std::exp (-t * 60.0f);
            for (int ch = 0; ch < 2; ++ch) b.addSample (ch, i, hit);
        }
        auto r = makeSafe (b, sr, true, -9.0, -1.0f);
        check (r.peakAfterDb <= -0.99f, "-9 LUFS loud master stays <= -1 dBTP", r.peakAfterDb);
        check (r.loudnessAfter > -10.5, "and actually gets loud (within 1.5 dB of -9)", r.loudnessAfter);
        check (r.maxReductionDb > 0.5f, "limiter engaged", r.maxReductionDb);
    }

    // Resampling keeps level and length.
    {
        auto b = sine (96000.0, 2.0, 1000.0, 0.5f);
        auto r = resample (b, 96000.0, 48000.0);
        check (std::abs (r.getNumSamples() - 96000) <= 1, "96k -> 48k length", r.getNumSamples());
        check (std::abs (r.getMagnitude (0, 1000, 90000) - 0.5f) < 0.01f, "96k -> 48k level", r.getMagnitude (0, 1000, 90000));
    }

    // ---- Tuner pitch detection ---------------------------------------------
    {
        struct Case { const char* name; double hz; };
        const Case cases[] = {
            { "6-string bass low B  (B0)", 30.87 }, { "bass low E  (E1)", 41.20 }, { "drop-C bass (C1)", 32.70 },
            { "bass A  (A1)", 55.00 }, { "8-string F#1", 46.25 }, { "7-string low B (B1)", 61.74 },
            { "guitar low E (E2)", 82.41 }, { "drop D (D2)", 73.42 }, { "guitar G (G3)", 196.00 },
            { "guitar high E (E4)", 329.63 }, { "12th fret high E (E5)", 659.26 },
            { "low E 12 cents sharp", 82.41 * std::pow (2.0, 12.0 / 1200.0) }, { "A string 7 cents flat", 110.0 * std::pow (2.0, -7.0 / 1200.0) } };
        for (double sr : { 44100.0, 48000.0, 96000.0 })
        {
            carrageenan::PitchDetector det;
            det.setSampleRate (sr);
            const int n = det.windowSize();
            std::vector<float> buf ((size_t) n);
            double worst = 0.0;
            const char* worstName = "";
            bool allFound = true;
            juce::Random rng (7);
            for (auto& c : cases)
            {
                // a plucked-string-like tone: strong 2nd harmonic (typical for bass), decaying, plus noise
                const double amps[] = { 0.5, 1.0, 0.6, 0.35, 0.2, 0.1 };
                for (int i = 0; i < n; ++i)
                {
                    double v = 0.0;
                    for (int h = 0; h < 6; ++h)
                        v += amps[h] * std::sin (juce::MathConstants<double>::twoPi * c.hz * (h + 1) * i / sr + h);
                    buf[(size_t) i] = (float) (0.15 * v * std::exp (-i / sr * 1.5) + 0.003 * (rng.nextFloat() - 0.5f));
                }
                auto r = det.analyse (buf.data());
                if (! r.found) { allFound = false; std::printf ("  not found: %s at %.0f Hz\n", c.name, sr); continue; }
                const double cents = 1200.0 * std::log2 (r.frequency / c.hz);
                if (std::abs (cents) > std::abs (worst)) { worst = cents; worstName = c.name; }
            }
            char label[128];
            std::snprintf (label, sizeof (label), "tuner @ %.1f kHz: all 13 notes found, worst error (cents)", sr / 1000.0);
            check (allFound && std::abs (worst) < 1.5, label, worst);
            if (std::abs (worst) >= 1.5) std::printf ("  worst: %s\n", worstName);
        }
        // silence and noise must not show a note
        carrageenan::PitchDetector det;
        det.setSampleRate (48000.0);
        std::vector<float> quiet ((size_t) det.windowSize(), 0.0f);
        check (! det.analyse (quiet.data()).found, "tuner ignores silence", 0);
        juce::Random rng (3);
        for (auto& v : quiet) v = 0.2f * (rng.nextFloat() - 0.5f);
        check (! det.analyse (quiet.data()).found, "tuner ignores white noise", 0);
    }

    std::printf ("\n%s (%d failure%s)\n", failures == 0 ? "ALL PASSED" : "SOME FAILED", failures, failures == 1 ? "" : "s");
    return failures == 0 ? 0 : 1;
}
