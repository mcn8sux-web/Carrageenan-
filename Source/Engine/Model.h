#pragma once
#include "Common.h"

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

    double lengthSeconds() const { return buffer != nullptr && bufferRate > 0 ? juce::jmax (0.0, (double) buffer->getNumSamples() / bufferRate - offsetSeconds) : 0.0; }
};

struct StepPattern
{
    static constexpr int numRows = 6;
    static constexpr int numSteps = 16;
    bool enabled = false;
    float swing = 0.0f;                         // 0 .. 0.5 (fraction of a 16th step)
    juce::String rowNames[numRows] { "Kick", "Snare", "Clap", "Closed hat", "Open hat", "Tom" };
    int rowNotes[numRows] { 36, 38, 39, 42, 46, 45 }; // General MIDI drum notes
    bool steps[numRows][numSteps] {};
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
};

// Helpers for turning plugin state into text and back (for the project file).
juce::String pluginStateToBase64 (juce::AudioPluginInstance&);
void restorePluginState (juce::AudioPluginInstance&, const juce::String& base64);

juce::var trackToVar (const Track&);
std::unique_ptr<Track> trackFromVar (const juce::var&, const juce::File& projectFolder); // plugins created later by Engine

juce::Colour colourForIndex (int index);

} // namespace carrageenan
