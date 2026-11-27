#pragma once
#include <vector>
#include <cmath>

// ============================================================================
//  Pitch detection for the guitar & bass tuner (YIN algorithm with parabolic
//  interpolation). Works down to a 6-string bass low B (~31 Hz) and up to
//  about 1.3 kHz. Plain C++ so it can be tested on its own.
// ============================================================================
namespace carrageenan
{

class PitchDetector
{
public:
    struct Result
    {
        bool found = false;
        double frequency = 0.0;   // Hz
        double confidence = 0.0;  // 0..1
        double levelDb = -120.0;  // input level of the analysed window
    };

    void setSampleRate (double sr, double lowestHz = 27.0);
    int windowSize() const { return (int) buffer.size(); }   // samples needed per analysis

    // `samples` must hold windowSize() samples (oldest first).
    Result analyse (const float* samples);

    // Helpers for showing a note
    static double noteNumber (double frequency, double a4 = 440.0) { return 69.0 + 12.0 * std::log2 (frequency / a4); }
    static double frequencyOf (double note, double a4 = 440.0) { return a4 * std::pow (2.0, (note - 69.0) / 12.0); }

private:
    double sampleRate = 48000.0;
    int decimation = 1, window = 0, maxLag = 0;
    std::vector<float> buffer, work;
    std::vector<double> diff;
};

} // namespace carrageenan
