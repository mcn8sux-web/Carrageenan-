#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_dsp/juce_dsp.h>

// ============================================================================
//  "Safe export" signal processing, kept free of the rest of the app so it can
//  be tested on its own (see Tests/DspTests.cpp).
//
//  - Integrated loudness per ITU-R BS.1770-4 / EBU R128 (K-weighting + gating)
//  - True peak estimated with 4x oversampling
//  - Look-ahead brick-wall limiter driven by the true-peak estimate, with a
//    final check that guarantees the result never exceeds the ceiling
// ============================================================================
namespace carrageenan::dsp
{

double integratedLoudness (const juce::AudioBuffer<float>& audio, double sampleRate);   // LUFS (-inf if silent)
float truePeak (const juce::AudioBuffer<float>& audio);                                   // linear gain, 4x oversampled
inline float toDb (float gain) { return juce::Decibels::gainToDecibels (gain, -200.0f); }

void applyGainDb (juce::AudioBuffer<float>& audio, float db);

// Limits so that the true peak stays at or below ceilingDb (e.g. -1.0 dBTP).
// Returns the largest gain reduction applied, in dB (0 if nothing needed limiting).
float limitTruePeak (juce::AudioBuffer<float>& audio, double sampleRate, float ceilingDb,
                     float lookaheadMs = 1.5f, float releaseMs = 120.0f);

// Adds triangular dither at the 16-bit level (call before writing 16-bit files).
void addTpdfDither16 (juce::AudioBuffer<float>& audio, juce::Random&);

// High-quality sample-rate conversion (windowed sinc).
juce::AudioBuffer<float> resample (const juce::AudioBuffer<float>& in, double fromRate, double toRate);

struct SafeExportResult
{
    double loudnessBefore = 0, loudnessAfter = 0;
    float peakBeforeDb = 0, peakAfterDb = 0, maxReductionDb = 0;
};

// Normalises to targetLufs (if normalise is true) then limits to ceilingDb.
SafeExportResult makeSafe (juce::AudioBuffer<float>& audio, double sampleRate,
                           bool normalise, double targetLufs, float ceilingDb);

} // namespace carrageenan::dsp
