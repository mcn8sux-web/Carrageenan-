#pragma once
#include "Common.h"
#include "MusicKey.h"

// ============================================================================
//  Carrageenan project data model.
//  Positions on the timeline are measured in beats (quarter notes).
//  The message thread owns and edits this data; the audio thread only reads
//  it while holding Engine::lock (see Engine.h).
// ============================================================================

namespace carrageenan
{

struct Note
{
    double start = 0.0;     // beats from the clip start
    double length = 0.25;   // beats
    int pitch = 60;
    float velocity = 0.8f;
};

struct MidiClip
{
    juce::String name { "MIDI" };
    double start = 0.0;     // beats on the timeline
    double length = 16.0;   // beats
    std::vector<Note> notes;
};

struct AudioClip
{
    juce::String name;
    juce::File file;        // the WAV/MP3/etc. on disk (inside the project's Audio folder)
    double start = 0.0;     // beats on the timeline
    double offsetSeconds = 0.0; // audio skipped at the start of the file (used to trim recording latency)

    // Loaded audio, resampled to the engine's sample rate. Shared so that the
    // audio thread never sees a half-replaced buffer.
    std::shared_ptr<juce::AudioBuffer<float>> buffer;
    double bufferRate = 0.0;

    // Pitch shift (for remixes): the clip plays transposed by this much, at the same speed.
    float pitchSemitones = 0.0f;
    float pitchCents = 0.0f;
    std::shared_ptr<juce::AudioBuffer<float>> original;   // unshifted audio, when shifted
    juce::String keyInfo;                                 // e.g. "F# minor, 30 cents flat" (from analysis)
    bool analysed = false;
    MusicalKey detectedKey;                               // of the original audio
    float detectedTuningCents = 0.0f;

    // Tempo (remixes): what the original audio's tempo is, and how much it's been stretched
    double timeRatio = 1.0;                               // new length / original length (1 = original speed)
    bool tempoAnalysed = false;
    double detectedBpm = 0.0;                             // of the original audio
    double downbeatSeconds = 0.0;                         // first "1" of a bar, in the original audio

    double currentBpm() const { return detectedBpm > 0 ? detectedBpm / timeRatio : 0.0; }
    double playOffsetSeconds() const { return offsetSeconds * timeRatio; }   // offset is kept in original-audio time
    double lengthSeconds() const { return buffer != nullptr && bufferRate > 0 ? juce::jmax (0.0, (double) buffer->getNumSamples() / bufferRate - playOffsetSeconds()) : 0.0; }
};

// One step of a pattern. Drum rows use on/accent/ratchet/chance; the note lane
// (bass/lead sequencer and arpeggiator rhythm) uses all of it.
struct Step
{
    bool on = false;
    bool accent = false;
    int ratchet = 1;        // 1..4 hits inside the step (industrial rolls)
    int chance = 100;       // 0..100 % chance the step plays (variation)
    int note = 40;          // note lane: MIDI note
    float gate = 0.5f;      // note lane: length as a fraction of the step (1 = legato)
    bool slide = false;     // note lane: glide into the next note (overlaps it)
};

struct StepPattern
{
    static constexpr int numRows = 6;
    static constexpr int numSteps = 16;
    static constexpr int numSlots = 3;           // A, B, Fill

    enum class Mode { drums = 0, notes = 1, arp = 2 };
    enum class ArpOrder { up = 0, down, upDown, random, asPlayed, chord };

    bool enabled = false;
    Mode mode = Mode::drums;
    float swing = 0.0f;                         // 0 .. 0.5 (fraction of a 16th step)
    juce::String rowNames[numRows] { "Kick", "Snare", "Clap", "Closed hat", "Open hat", "Tom" };
    int rowNotes[numRows] { 36, 38, 39, 42, 46, 45 }; // General MIDI drum notes
    int rowLength[numRows] { 16, 16, 16, 16, 16, 16 }; // shorter rows loop sooner (polymeter)
    int laneLength = 16;
    bool keyLock = true;                        // note lane snaps to the song key
    int seed = 1;                               // makes "chance" repeatable (same song = same render)

    // Arpeggiator (mode == arp): plays the notes held in MIDI clips or on the keyboard,
    // in the rhythm of the note lane's steps.
    ArpOrder arpOrder = ArpOrder::up;
    int arpRate = 1;                            // 0 = 1/8, 1 = 1/16, 2 = 1/16 triplet, 3 = 1/32
    int arpOctaves = 1;                         // 1..4

    struct Slot
    {
        Step drums[numRows][numSteps];
        Step lane[numSteps];
    } slots[numSlots];
    juce::String chain { "A" };                 // which slot plays in each bar, e.g. "AAAB" or "AAAF"
    int editSlot = 0;                           // slot shown in the editor

    Slot& edit()                                { return slots[juce::jlimit (0, numSlots - 1, editSlot)]; }
    const Slot& slotForBar (juce::int64 bar) const
    {
        const auto c = chain.trim().toUpperCase().removeCharacters (" ,-");
        if (c.isEmpty()) return slots[0];
        const auto ch = c[(int) (bar % c.length())];
        return slots[ch == 'B' ? 1 : (ch == 'F' || ch == 'C') ? 2 : 0];
    }
    static double arpStepBeats (int rate)       { return rate == 0 ? 0.5 : rate == 2 ? 1.0 / 6.0 : rate == 3 ? 0.125 : 0.25; }
};

enum class TrackType { audio, instrument };

struct PluginSlot
{
    juce::PluginDescription description;
    // Shared so the undo history can keep a removed plugin (with all its settings)
    // alive and put it straight back.
    std::shared_ptr<juce::AudioPluginInstance> instance;
    bool bypassed = false;
    juce::String pendingState;                  // state read from a project file, applied when the plugin loads
};

struct Track
{
    int id = 0;
    juce::String name;
    TrackType type = TrackType::audio;
    juce::Colour colour { 0xfff5a524 };

    float volumeDb = 0.0f;
    float pan = 0.0f;                           // -1 .. +1
    bool mute = false, solo = false, armed = false, monitor = false;
    int inputChannel = 0;                       // first input channel used when recording (mono)
    bool stereoInput = false;

    std::vector<AudioClip> audioClips;
    std::vector<MidiClip> midiClips;
    StepPattern pattern;

    PluginSlot instrument;                      // instrument tracks only
    std::vector<PluginSlot> effects;            // insert chain, processed in order

    // Sidechain ducking: this track dips whenever another track (usually the kick/drums) plays
    int duckSourceId = 0;                       // 0 = off
    float duckDepth = 0.5f;                     // 0..1 (1 = dips to silence)
    float duckReleaseMs = 150.0f;               // how fast it swells back

    // Freeze: the track is played from a rendered file and its plugins stop running
    bool frozen = false;
    AudioClip frozenAudio;                      // starts at bar 1

    // --- audio-thread state ---------------------------------------------
    juce::AudioBuffer<float> workBuffer;
    juce::MidiBuffer midiBuffer;
    float lastGainL = 1.0f, lastGainR = 1.0f;
    std::atomic<float> meterL { 0.0f }, meterR { 0.0f };
    bool needsAllNotesOff = false;
    bool processedThisBlock = false;
    float duckEnv = 0.0f, duckPeak = 0.0f;
    struct PendingOff { int note; double beat; };
    std::array<PendingOff, 256> pendingOffs {};   // notes the sequencer/arp started, and when they end
    int numPendingOffs = 0;
    std::array<bool, 128> liveHeld {};            // keys held on the keyboard (for the arpeggiator)
    double freeRunBeat = 0.0;                     // arp clock while the song is stopped
};

// Helpers for turning plugin state into text and back (for the project file).
juce::String pluginStateToBase64 (juce::AudioPluginInstance&);
void restorePluginState (juce::AudioPluginInstance&, const juce::String& base64);

juce::var trackToVar (const Track&);
std::unique_ptr<Track> trackFromVar (const juce::var&, const juce::File& projectFolder); // plugins created later by Engine

juce::Colour colourForIndex (int index);

} // namespace carrageenan
