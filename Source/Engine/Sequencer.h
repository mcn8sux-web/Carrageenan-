#pragma once
#include "Model.h"
#include "MusicKey.h"

// ============================================================================
//  Step sequencer + arpeggiator. Turns a track's StepPattern into MIDI for one
//  audio block. Everything is worked out from the song position (and a fixed
//  seed for "chance"), so a freeze, a stem or an export sounds exactly like
//  playback.
// ============================================================================

namespace carrageenan
{
struct SequencerContext
{
    const MusicalKey& key;
    double startBeat, endBeat;          // this block
    double samplesPerBeat;
    int numSamples;
    bool songRolling;                   // false: arp runs on its own clock for live playing
};

// Adds note-ons that start in this block and note-offs that are due, to `out`.
void runSequencer (Track&, const SequencerContext&, juce::MidiBuffer& out);

// Sends every pending note-off now (stop, seek, pattern switched off).
void releaseSequencerNotes (Track&, juce::MidiBuffer& out, int sample = 0);

// The notes an arpeggiator would hold at `beat` (from the track's MIDI clips and keyboard).
int heldNotesAt (const Track&, double beat, bool includeClips, int* out, int maxNotes);

// Genre starting points
struct PatternPreset { const char* name; const char* genre; StepPattern::Mode mode; };
const std::vector<PatternPreset>& patternPresets();
void applyPreset (StepPattern&, int presetIndex, const MusicalKey& key);   // fills the slot being edited
} // namespace carrageenan
