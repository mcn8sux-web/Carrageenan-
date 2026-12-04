#pragma once
#include "Common.h"

namespace carrageenan
{
// Transposes audio and/or changes its speed (Signalsmith Stretch, MIT licence).
// timeRatio = new length / old length (1 = same speed; 120 -> 60 BPM is 2.0).
// Offline: used for clips, so playback costs nothing extra. Returns false if cancelled.
bool pitchShiftBuffer (const juce::AudioBuffer<float>& in, juce::AudioBuffer<float>& out, double sampleRate,
                       double semitones, std::function<bool (double progress)> progress = {}, double timeRatio = 1.0);
}
