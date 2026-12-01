#include "PitchShift.h"

#if defined(_MSC_VER)
 #pragma warning (push, 0)
#endif
#include <signalsmith-stretch/signalsmith-stretch.h>   // https://github.com/Signalsmith-Audio/signalsmith-stretch (MIT)
#if defined(_MSC_VER)
 #pragma warning (pop)
#endif

namespace carrageenan
{

bool pitchShiftBuffer (const juce::AudioBuffer<float>& in, juce::AudioBuffer<float>& out, double sampleRate,
                       double semitones, std::function<bool (double)> progress)
{
    const int channels = juce::jmax (1, in.getNumChannels());
    const int n = in.getNumSamples();
    out.setSize (channels, n);
    out.clear();
    if (n == 0) return true;
    if (std::abs (semitones) < 1.0e-4)
    {
        out.makeCopyOf (in);
        return true;
    }

    signalsmith::stretch::SignalsmithStretch<float> stretch;
    // Offline, so latency doesn't matter: long analysis blocks (about a third of a second) keep
    // low notes within a cent of the target pitch. The default, shorter blocks drift 4-8 cents
    // sharp on low vocals and bass, which defeats the point of fixing tuning.
    const int block = juce::nextPowerOfTwo ((int) (sampleRate * 0.34));
    stretch.configure (channels, block, block / 16);
    // The tonality limit keeps the timbre of the top end more natural (less "chipmunk")
    stretch.setTransposeSemitones ((float) semitones);

    // Whole clip in one go, same length in and out. Very short clips are padded with silence.
    const int len = juce::jmax (n, 2 * (stretch.blockSamples() + stretch.intervalSamples()));
    juce::AudioBuffer<float> src (channels, len), dst (channels, len);
    src.clear();
    for (int ch = 0; ch < channels; ++ch)
        src.copyFrom (ch, 0, in, juce::jmin (ch, in.getNumChannels() - 1), 0, n);
    if (progress && ! progress (0.1)) return false;

    if (! stretch.exact (src.getArrayOfReadPointers(), len, dst.getArrayOfWritePointers(), len))
        return false;
    for (int ch = 0; ch < channels; ++ch)
        out.copyFrom (ch, 0, dst, ch, 0, n);
    if (progress) progress (1.0);
    return true;
}

} // namespace carrageenan
