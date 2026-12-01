#include "MusicKey.h"
#include <cmath>
#include <complex>

namespace carrageenan
{
namespace keys
{

namespace
{
    struct ScaleDef { const char* name; std::vector<int> notes; bool minorish; };

    const std::vector<ScaleDef>& scaleDefs()
    {
        static const std::vector<ScaleDef> defs {
            { "Major",             { 0, 2, 4, 5, 7, 9, 11 }, false },
            { "Minor",             { 0, 2, 3, 5, 7, 8, 10 }, true  },
            { "Harmonic minor",    { 0, 2, 3, 5, 7, 8, 11 }, true  },
            { "Phrygian",          { 0, 1, 3, 5, 7, 8, 10 }, true  },
            { "Dorian",            { 0, 2, 3, 5, 7, 9, 10 }, true  },
            { "Minor pentatonic",  { 0, 3, 5, 7, 10 },       true  },
            { "Major pentatonic",  { 0, 2, 4, 7, 9 },        false },
            { "Phrygian dominant", { 0, 1, 4, 5, 7, 8, 10 }, true  },
        };
        return defs;
    }

    // Krumhansl-Kessler probe-tone profiles
    const double majorProfile[12] { 6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88 };
    const double minorProfile[12] { 6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17 };

    double correlate (const Chroma& c, const double* profile, int root)
    {
        double mc = 0, mp = 0;
        for (int i = 0; i < 12; ++i) { mc += c[(size_t) i]; mp += profile[i]; }
        mc /= 12.0; mp /= 12.0;
        double num = 0, dc = 0, dp = 0;
        for (int i = 0; i < 12; ++i)
        {
            const double a = c[(size_t) ((i + root) % 12)] - mc, b = profile[i] - mp;
            num += a * b; dc += a * a; dp += b * b;
        }
        return (dc <= 0 || dp <= 0) ? 0.0 : num / std::sqrt (dc * dp);
    }
}

const juce::StringArray& scaleNames()
{
    static const juce::StringArray names = []
    {
        juce::StringArray a;
        for (auto& d : scaleDefs()) a.add (d.name);
        return a;
    }();
    return names;
}

const juce::StringArray& noteNames()
{
    static const juce::StringArray n { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return n;
}

juce::String describe (const MusicalKey& k)
{
    if (! k.isSet()) return "No key set";
    const auto& defs = scaleDefs();
    const int s = juce::jlimit (0, (int) defs.size() - 1, k.scale);
    return noteNames()[k.root] + " " + juce::String (defs[(size_t) s].name).toLowerCase();
}

bool scaleHasNote (int scale, int semi)
{
    const auto& defs = scaleDefs();
    const auto& notes = defs[(size_t) juce::jlimit (0, (int) defs.size() - 1, scale)].notes;
    semi = ((semi % 12) + 12) % 12;
    return std::find (notes.begin(), notes.end(), semi) != notes.end();
}

bool isMinorish (int scale)
{
    const auto& defs = scaleDefs();
    return defs[(size_t) juce::jlimit (0, (int) defs.size() - 1, scale)].minorish;
}

bool inKey (const MusicalKey& k, int note)  { return ! k.isSet() || scaleHasNote (k.scale, note - k.root); }
bool isRoot (const MusicalKey& k, int note) { return k.isSet() && ((note - k.root) % 12 + 12) % 12 == 0; }

int snap (const MusicalKey& k, int note)
{
    if (! k.isSet()) return note;
    for (int d = 0; d <= 6; ++d)
    {
        if (inKey (k, note - d)) return juce::jlimit (0, 127, note - d);
        if (inKey (k, note + d)) return juce::jlimit (0, 127, note + d);
    }
    return note;
}

Guess guessFromChroma (const Chroma& c)
{
    Guess g;
    double total = 0;
    for (auto v : c) total += v;
    if (total <= 0) return g;

    double best = -2, second = -2;
    for (int minor = 0; minor < 2; ++minor)
        for (int root = 0; root < 12; ++root)
        {
            const double r = correlate (c, minor ? minorProfile : majorProfile, root);
            MusicalKey k { root, minor ? 1 : 0 };
            if (r > best)        { second = best; g.runnerUp = g.key; best = r; g.key = k; }
            else if (r > second) { second = r; g.runnerUp = k; }
        }
    g.confidence = juce::jlimit (0.0, 1.0, (best - second) * 6.0);
    g.valid = best > 0.2;
    return g;
}

Chroma chromaFromNotes (const std::vector<std::array<double, 3>>& notes)
{
    Chroma c {};
    for (auto& n : notes)
        c[(size_t) (((int) n[0] % 12 + 12) % 12)] += juce::jmax (0.05, n[2]);
    return c;
}

Guess analyseAudio (const juce::AudioBuffer<float>& in, double sampleRate, double maxSeconds)
{
    Guess g;
    if (in.getNumSamples() == 0 || sampleRate <= 0) return g;

    // Mono, decimated to about 12 kHz (only up to ~2 kHz matters here)
    const int dec = juce::jmax (1, (int) std::round (sampleRate / 12000.0));
    const double sr = sampleRate / dec;
    const int total = juce::jmin (in.getNumSamples(), (int) (maxSeconds * sampleRate));
    std::vector<float> mono ((size_t) (total / dec));
    for (size_t i = 0; i < mono.size(); ++i)
    {
        float acc = 0;
        for (int j = 0; j < dec; ++j)
            for (int ch = 0; ch < in.getNumChannels(); ++ch)
                acc += in.getSample (ch, (int) i * dec + j);
        mono[i] = acc / (float) (dec * in.getNumChannels());
    }

    constexpr int order = 13, size = 1 << order, hop = size / 2;
    if ((int) mono.size() < size) mono.resize ((size_t) size, 0.0f);
    juce::dsp::FFT fft (order);
    juce::dsp::WindowingFunction<float> window ((size_t) size, juce::dsp::WindowingFunction<float>::hann, false);
    std::vector<float> frame ((size_t) size * 2);

    float loudest = 0;
    for (auto v : mono) loudest = juce::jmax (loudest, std::abs (v));
    if (loudest < 1.0e-4f) return g;

    struct Peak { double midi; double weight; };
    std::vector<Peak> peaks;
    const double binHz = sr / size;
    const int kMin = juce::jmax (2, (int) (60.0 / binHz)), kMax = juce::jmin (size / 2 - 2, (int) (2100.0 / binHz));

    for (size_t start = 0; start + size <= mono.size(); start += hop)
    {
        std::fill (frame.begin(), frame.end(), 0.0f);
        std::copy (mono.begin() + (long) start, mono.begin() + (long) start + size, frame.begin());
        float rms = 0;
        for (int i = 0; i < size; ++i) rms += frame[(size_t) i] * frame[(size_t) i];
        if (std::sqrt (rms / size) < loudest * 0.01f) continue;   // skip silence
        window.multiplyWithWindowingTable (frame.data(), (size_t) size);
        fft.performFrequencyOnlyForwardTransform (frame.data(), true);

        float frameMax = 0;
        for (int k = kMin; k <= kMax; ++k) frameMax = juce::jmax (frameMax, frame[(size_t) k]);
        if (frameMax <= 0) continue;
        for (int k = kMin; k <= kMax; ++k)
        {
            const float b = frame[(size_t) k];
            if (b < frameMax * 0.1f || b <= frame[(size_t) k - 1] || b < frame[(size_t) k + 1]) continue;
            const double la = std::log (frame[(size_t) k - 1] + 1e-12), lb = std::log (b + 1e-12), lc = std::log (frame[(size_t) k + 1] + 1e-12);
            const double denom = la - 2.0 * lb + lc;
            const double p = denom != 0 ? juce::jlimit (-0.5, 0.5, 0.5 * (la - lc) / denom) : 0.0;
            const double f = (k + p) * binHz;
            if (f < 55.0) continue;
            peaks.push_back ({ 69.0 + 12.0 * std::log2 (f / 440.0), std::sqrt ((double) b / frameMax) });
        }
    }
    if (peaks.empty()) return g;

    // Tuning: circular mean of each peak's distance from the nearest semitone.
    // Low peaks are vague (few FFT bins per semitone), so above ~150 Hz counts most.
    std::complex<double> sum;
    for (auto& pk : peaks)
    {
        const double dev = pk.midi - std::round (pk.midi);
        const double w = pk.weight * (pk.midi > 50.0 ? 1.0 : 0.25);
        sum += w * std::polar (1.0, juce::MathConstants<double>::twoPi * dev);
    }
    const double tuning = std::arg (sum) / juce::MathConstants<double>::twoPi;   // semitones, -0.5..0.5
    g.tuningCents = tuning * 100.0;

    Chroma c {};
    for (auto& pk : peaks)
    {
        const int n = (int) std::round (pk.midi - tuning);
        c[(size_t) ((n % 12 + 12) % 12)] += pk.weight;
    }
    auto tuningLess = g.tuningCents;
    g = guessFromChroma (c);
    g.tuningCents = tuningLess;
    return g;
}

int semitonesBetween (const MusicalKey& from, const MusicalKey& to)
{
    if (! from.isSet() || ! to.isSet()) return 0;
    int target = to.root;
    const bool fm = isMinorish (from.scale), tm = isMinorish (to.scale);
    if (fm && ! tm) target = to.root + 9;      // relative minor of the major key
    if (! fm && tm) target = to.root + 3;      // relative major of the minor key
    int d = ((target - from.root) % 12 + 12) % 12;
    if (d > 6) d -= 12;
    if (d == 6) d = -6;
    return d;
}

juce::String describeGuess (const Guess& g)
{
    if (! g.valid) return "Key unclear";
    juce::String s = describe (g.key);
    if (g.confidence < 0.5 && g.runnerUp.isSet())
        s << " (or " << describe (g.runnerUp) << ")";
    const int cents = (int) std::round (g.tuningCents);
    if (std::abs (cents) >= 8)
        s << ", tuned " << std::abs (cents) << " cents " << (cents < 0 ? "flat" : "sharp");
    return s;
}

} // namespace keys
} // namespace carrageenan
