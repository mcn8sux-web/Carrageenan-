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
                       double semitones, std::function<bool (double)> progress, double timeRatio)
{
    timeRatio = juce::jlimit (0.25, 4.0, timeRatio);
    const bool stretching = std::abs (timeRatio - 1.0) > 1.0e-6;
    const int channels = juce::jmax (1, in.getNumChannels());
    const int n = in.getNumSamples();
    const int outN = (int) std::llround (n * timeRatio);
    out.setSize (channels, outN);
    out.clear();
    if (n == 0) return true;
    if (std::abs (semitones) < 1.0e-4 && ! stretching)
    {
        out.makeCopyOf (in);
        return true;
    }

    signalsmith::stretch::SignalsmithStretch<float> stretch;
    // Offline, so latency doesn't matter: long analysis blocks (about a third of a second) keep
    // low notes within a cent of the target pitch. The default, shorter blocks drift 4-8 cents
    // sharp on low vocals and bass, which defeats the point of fixing tuning.
    // When the speed changes too, shorter blocks keep drum hits sharp (a few cents of pitch
    // accuracy matter less than smeared transients there).
    if (stretching)
        stretch.presetDefault (channels, (float) sampleRate);
    else
    {
        const int block = juce::nextPowerOfTwo ((int) (sampleRate * 0.34));
        stretch.configure (channels, block, block / 16);
    }
    stretch.setTransposeSemitones ((float) semitones);

    // Whole clip in one go. Very short clips are padded with silence.
    const int minLen = 2 * (stretch.blockSamples() + stretch.intervalSamples());
    const int len = juce::jmax (n, (int) std::ceil (minLen / juce::jmin (1.0, timeRatio)));
    const int dstLen = (int) std::llround (len * timeRatio);
    juce::AudioBuffer<float> src (channels, len), dst (channels, dstLen);
    src.clear();
    for (int ch = 0; ch < channels; ++ch)
        src.copyFrom (ch, 0, in, juce::jmin (ch, in.getNumChannels() - 1), 0, n);
    if (progress && ! progress (0.1)) return false;

    if (! stretch.exact (src.getArrayOfReadPointers(), len, dst.getArrayOfWritePointers(), dstLen))
        return false;
    for (int ch = 0; ch < channels; ++ch)
        out.copyFrom (ch, 0, dst, ch, 0, juce::jmin (outN, dstLen));
    if (progress) progress (1.0);
    return true;
}

} // namespace carrageenan
