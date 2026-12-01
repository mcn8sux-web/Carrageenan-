#pragma once
#include "Common.h"

namespace carrageenan
{
// Transposes audio without changing its length (Signalsmith Stretch, MIT licence).
// Offline: used for clips, so playback costs nothing extra. Returns false if cancelled.
bool pitchShiftBuffer (const juce::AudioBuffer<float>& in, juce::AudioBuffer<float>& out, double sampleRate,
                       double semitones, std::function<bool (double progress)> progress = {});
}
