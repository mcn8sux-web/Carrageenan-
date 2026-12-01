#pragma once
#include "Common.h"
#include <array>

// ============================================================================
//  Song keys: scales, "is this note in key?", and key detection from notes or
//  audio (for remixes: what key is this acapella in, and is it tuned to A440?).
// ============================================================================

namespace carrageenan
{

struct MusicalKey
{
    int root = -1;          // 0 = C ... 11 = B; -1 = no key set
    int scale = 1;          // index into scaleNames()

    bool isSet() const { return root >= 0 && root < 12; }
    bool operator== (const MusicalKey& o) const { return root == o.root && scale == o.scale; }
    bool operator!= (const MusicalKey& o) const { return ! (*this == o); }
};

namespace keys
{
    const juce::StringArray& scaleNames();          // Major, Minor, Harmonic minor, Phrygian, Dorian, Minor pentatonic...
    const juce::StringArray& noteNames();           // C, C#, D ...
    juce::String describe (const MusicalKey&);      // "E minor" / "No key set"
    bool scaleHasNote (int scale, int semitoneFromRoot);
    bool inKey (const MusicalKey&, int midiNote);   // always true when no key is set
    bool isRoot (const MusicalKey&, int midiNote);
    int snap (const MusicalKey&, int midiNote);     // nearest in-key note (ties go down)
    bool isMinorish (int scale);                    // minor-type scales (for relative major/minor maths)

    using Chroma = std::array<double, 12>;

    struct Guess
    {
        MusicalKey key;             // best guess (major or minor)
        MusicalKey runnerUp;        // second best (often the relative major/minor)
        double confidence = 0.0;    // 0..1, how far ahead of the runner-up
        double tuningCents = 0.0;   // audio only: how far from A440 tuning (-50..+50)
        bool valid = false;
    };

    // Krumhansl-Kessler key profiles against a pitch-class histogram.
    Guess guessFromChroma (const Chroma&);

    // Notes (pitch, start, length): weighted by length.
    Chroma chromaFromNotes (const std::vector<std::array<double, 3>>& notes);

    // Audio: spectral peaks -> tuning offset and pitch classes. Works best on
    // vocals, bass or single instruments; full mixes are harder (drums, overtones).
    Guess analyseAudio (const juce::AudioBuffer<float>&, double sampleRate, double maxSecondsToRead = 240.0);

    // How many semitones to move something in key `from` so it matches key `to`
    // (-6..+6, smallest move; uses the relative major/minor when the modes differ).
    int semitonesBetween (const MusicalKey& from, const MusicalKey& to);

    juce::String describeGuess (const Guess&);      // "F# minor (or A major), tuned 30 cents flat"
}

} // namespace carrageenan
