#pragma once
#include "Common.h"

// ============================================================================
//  Tempo finder: BPM and beat positions of a piece of audio (for remixes).
// ============================================================================

namespace carrageenan
{
struct TempoGuess
{
    bool valid = false;
    double bpm = 0.0;                 // most likely tempo (60-180 preferred)
    double confidence = 0.0;          // 0..1
    double firstBeatSeconds = 0.0;    // first beat in the audio
    double firstDownbeatSeconds = 0.0;// best guess at the first "1" of a bar (4/4)
    double halfBpm() const   { return bpm / 2.0; }
    double doubleBpm() const { return bpm * 2.0; }
};

TempoGuess analyseTempo (const juce::AudioBuffer<float>&, double sampleRate, double maxSecondsToRead = 240.0);

// "124 BPM", "93.5 BPM", "128 BPM (or 64)"
juce::String describeTempo (double bpm);
} // namespace carrageenan
