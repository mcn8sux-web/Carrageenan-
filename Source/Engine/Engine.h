#pragma once
#include "Model.h"
#include "MusicKey.h"
#include "Tempo.h"

namespace carrageenan
{

// ============================================================================
//  The audio engine: owns the sound card, the plugins, the tracks and the
//  transport. GUI code changes tracks only while holding `lock`
//  (use Engine::ScopedEdit), and the audio thread skips a block rather than
//  waiting if the GUI is busy, so audio never stalls.
// ============================================================================
class Engine : public juce::AudioIODeviceCallback,
               public juce::AudioPlayHead,
               public juce::ChangeBroadcaster,
               private juce::Timer
{
public:
    Engine();
    ~Engine() override;

    void initialise();
    void shutdown();

    // --- Devices & plugins --------------------------------------------------
    juce::AudioDeviceManager deviceManager;
    juce::AudioPluginFormatManager formatManager;
    juce::KnownPluginList knownPlugins;
    juce::FileSearchPath pluginSearchPath;   // VST3 folders
    juce::FileSearchPath vst2SearchPath;     // VST2 folders (only used when VST2 support is built in)
    juce::AudioPluginFormat* findFormat (const juce::String& name) const;
    bool vst2Available() const { return findFormat ("VST") != nullptr; }
    static juce::FileSearchPath defaultVst2Folders();
    juce::File appDataFolder() const;
    juce::File deadMansPedalFile() const { return appDataFolder().getChildFile ("scan-in-progress.txt"); }
    void saveSettings();
    void savePluginList();
    juce::StringArray failedPlugins() const;

    std::unique_ptr<juce::AudioPluginInstance> createPlugin (const juce::PluginDescription&, juce::String& error);
    bool setInstrument (int trackId, const juce::PluginDescription&, juce::String& error);
    bool insertEffect (int trackId, int slotIndex, const juce::PluginDescription&, juce::String& error);
    void removeEffect (int trackId, int slotIndex);
    void removeInstrument (int trackId);

    // --- Tracks ---------------------------------------------------------------
    juce::CriticalSection lock;
    // Lock the song for an edit. By default this also saves an undo step first;
    // pass addUndoStep = false for the 2nd, 3rd... change of a drag (one drag = one undo).
    struct ScopedEdit
    {
        explicit ScopedEdit (Engine& e, const juce::String& undoName = "Edit", bool addUndoStep = true)
            : first (e, undoName, addUndoStep), sl (e.lock), engine (e) {}
        ~ScopedEdit() { engine.markDirty(); }
        struct CheckpointFirst { CheckpointFirst (Engine& e, const juce::String& n, bool cp) { if (cp) e.checkpoint (n); } } first;
        juce::ScopedLock sl;
        Engine& engine;
    };

    // --- Undo / redo ------------------------------------------------------------
    void checkpoint (const juce::String& name);                                  // save an undo step now
    void checkpointCoalesced (const juce::String& key, const juce::String& name); // one step per continuous slider move
    bool canUndo() const { return ! undoStack.empty(); }
    bool canRedo() const { return ! redoStack.empty(); }
    juce::String nextUndoName() const { return undoStack.empty() ? juce::String() : undoStack.back().name; }
    juce::String nextRedoName() const { return redoStack.empty() ? juce::String() : redoStack.back().name; }
    bool undo();
    bool redo();
    void clearHistory();
    // While one of these exists, edits don't add undo steps (e.g. building a template, dropping 8 stems = 1 step).
    struct ScopedNoUndo
    {
        explicit ScopedNoUndo (Engine& e) : engine (e) { ++engine.suppressUndo; }
        ~ScopedNoUndo() { --engine.suppressUndo; }
        Engine& engine;
    };

    std::vector<std::unique_ptr<Track>> tracks;
    Track* addTrack (TrackType, const juce::String& name);
    void removeTrack (int trackId);
    void moveTrack (int trackId, int delta);
    Track* findTrack (int id) const;
    int indexOfTrack (int id) const;
    std::atomic<int> selectedTrackId { 0 };
    Track* selectedTrack() const { return findTrack (selectedTrackId.load()); }
    void prepareTrack (Track&);   // allocates buffers for the current device settings (call under lock)

    // Audio clips
    bool addAudioClipFromFile (Track&, const juce::File& file, double startBeat, bool copyIntoProject, juce::String& error);
    void loadClipAudio (AudioClip&); // (re)loads + resamples to the engine rate (and applies its pitch shift)

    // ---- Keys and pitch (remixes) ----
    keys::Guess guessKeyFromSong() const;                 // from the MIDI notes and sequencer lines (drums left out)
    static keys::Guess analyseClip (const AudioClip&);    // the clip's own audio, before any pitch shift
    // Pitch shift: work out the new audio on any thread with makeShiftedAudio, then apply it
    // on the message thread (one undo step).
    // timeRatio: new length / original length; 0 or less keeps the clip's current speed.
    static std::shared_ptr<juce::AudioBuffer<float>> makeShiftedAudio (const AudioClip&, double sampleRate, float semitones, float cents,
                                                                      std::function<bool (double)> progress, double timeRatio = -1.0);
    bool applyClipPitch (int trackId, int clipIndex, float semitones, float cents, std::shared_ptr<juce::AudioBuffer<float>> shifted,
                         double timeRatio = -1.0);

    // ---- Tempo (remixes) ----
    static TempoGuess analyseClipTempo (const AudioClip&);    // the clip's own audio, before any stretch
    double downbeatBeatPosition (const AudioClip&) const;     // where its first detected "1" sits on the timeline
    bool alignClipToBar (int trackId, int clipIndex);         // move it so that "1" lands on the nearest bar line

    // --- Transport --------------------------------------------------------------
    std::atomic<bool> playing { false }, recording { false }, looping { false }, metronome { false }, countIn { false };
    std::atomic<double> bpm { 120.0 };
    std::atomic<double> loopStart { 0.0 }, loopEnd { 16.0 };
    MusicalKey songKey;                     // edit with ScopedEdit (the sequencer reads it)
    std::atomic<float> masterVolumeDb { 0.0f };
    std::atomic<float> masterMeterL { 0.0f }, masterMeterR { 0.0f };
    std::atomic<bool> masterClipped { false };
    std::atomic<bool> renderingOffline { false };

    // Called (on the message thread) just before a plugin instance is destroyed,
    // so the UI can close its window first.
    std::function<void (juce::AudioProcessor*)> onPluginWillBeDeleted;

    double getPositionBeats() const;
    void setPositionBeats (double beats);
    void play();
    void stop();
    void togglePlay() { if (playing) stop(); else play(); }
    void startRecording();
    void stopRecording();
    double songEndBeats() const;   // end of the last clip (call under lock or from message thread)
    double samplesPerBeat() const { return sampleRate * 60.0 / bpm.load(); }
    double getSampleRate() const { return sampleRate; }
    int getBlockSize() const { return blockSize; }
    double latencyMs() const;

    // Tuner: while open, the chosen input channel is copied here for pitch detection,
    // and (optionally) the speakers are muted so you only hear your instrument.
    std::atomic<bool> tunerActive { false }, tunerMutesOutput { true };
    std::atomic<int> tunerChannel { 0 };
    int readTunerInput (float* dest, int maxSamples);   // message thread

    // Live MIDI: laptop keyboard and USB keyboards play the selected track.
    juce::MidiKeyboardState keyboardState;
    juce::MidiMessageCollector midiCollector;

    // --- Project -------------------------------------------------------------------
    juce::String projectName { "Untitled song" };
    juce::File projectFolder, projectFile;
    std::atomic<bool> dirty { false };
    void markDirty() { dirty = true; sendChangeMessage(); }
    void newProject();
    bool saveProject (const juce::File& file);
    bool saveNewVersion();                 // song-v2.carrageenan etc. in the same folder, sharing the Audio files
    bool loadProject (const juce::File& file, juce::String& error);
    juce::File audioFolder() const { return projectFolder.getChildFile ("Audio"); }
    static juce::File defaultProjectsFolder();
    void autosave();

    // --- Offline rendering (used by export) -------------------------------------------
    // Renders [startBeat, endBeat) plus `tailSeconds` into `out` (stereo) at the engine rate.
    // onlyTrackId != 0 renders just that track (for stems); preFader also ignores its fader,
    // pan and the master volume (for freezing).
    bool renderOffline (double startBeat, double endBeat, double tailSeconds,
                        juce::AudioBuffer<float>& out, std::function<bool (double progress)> progress,
                        int onlyTrackId = 0, bool preFader = false);

    // --- Freeze ------------------------------------------------------------------------
    // Step 1 (any thread): render the track to a file in Audio/Frozen. Step 2 (message thread): switch it over.
    bool renderFreezeFile (int trackId, juce::File& fileOut, juce::String& error, std::function<bool (double)> progress);
    bool applyFreeze (int trackId, const juce::File& file, juce::String& error);
    void unfreeze (int trackId);
    bool hasContentToRender (const Track&) const;

    // --- AudioIODeviceCallback --------------------------------------------------------
    void audioDeviceIOCallbackWithContext (const float* const* in, int numIn, float* const* out, int numOut,
                                           int numSamples, const juce::AudioIODeviceCallbackContext&) override;
    void audioDeviceAboutToStart (juce::AudioIODevice*) override;
    void audioDeviceStopped() override;

    // --- AudioPlayHead -------------------------------------------------------------------
    juce::Optional<PositionInfo> getPosition() const override;

private:
    void timerCallback() override;
    void renderBlock (juce::AudioBuffer<float>& master, int numSamples, const float* const* in, int numIn, bool offline);
    void collectMidiForTrack (Track&, double startBeat, double endBeat, int numSamples, bool live);
    void addAudioClips (Track&, juce::int64 startSample, int numSamples);
    void preparePlugin (juce::AudioPluginInstance&);
    void instantiateTrackPlugins (Track&);
    void finishRecordings();

    struct TrackState
    {
        int id = 0;
        juce::String name;
        TrackType type = TrackType::audio;
        juce::Colour colour;
        float volumeDb = 0, pan = 0;
        bool mute = false, solo = false, monitor = false, stereoInput = false;
        int inputChannel = 0;
        std::vector<AudioClip> audioClips;
        std::vector<MidiClip> midiClips;
        StepPattern pattern;
        PluginSlot instrument;
        std::vector<PluginSlot> effects;
        int duckSourceId = 0;
        float duckDepth = 0.5f, duckReleaseMs = 150.0f;
        bool frozen = false;
        AudioClip frozenAudio;
    };
    struct Snapshot
    {
        juce::String name;
        double bpm = 120, loopStart = 0, loopEnd = 16;
        MusicalKey key;
        bool looping = false;
        float masterVolumeDb = 0;
        int selectedTrack = 0;
        std::vector<TrackState> tracks;
    };
    Snapshot makeSnapshot (const juce::String& name);
    void restoreSnapshot (const Snapshot&);
    std::vector<Snapshot> undoStack, redoStack;
    int suppressUndo = 0;
    juce::String lastCoalesceKey;
    juce::int64 lastCoalesceMs = 0;
    static constexpr size_t maxUndoSteps = 100;

    double sampleRate = 48000.0;
    int blockSize = 512;
    std::atomic<juce::int64> positionSamples { 0 };
    juce::int64 metronomeClickRemaining = 0;
    double metronomePhase = 0;
    bool metronomeAccent = false;
    int nextTrackId = 1;
    juce::dsp::Limiter<float> safetyLimiter;   // protects your ears / speakers while playing live
    juce::AudioBuffer<float> masterBuffer;
    juce::MidiBuffer liveMidi;
    int renderOnlyTrack = 0;
    bool renderPreFader = false;
    void destroySlot (PluginSlot&);
    float lastMasterGain = 1.0f;

    // Recording
    struct ActiveRecording
    {
        int trackId = 0;
        juce::File file;
        std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter> writer;
        int firstChannel = 0;
        bool stereo = false;
        double startBeat = 0;
    };
    juce::CriticalSection recordLock;
    std::vector<std::unique_ptr<ActiveRecording>> activeRecordings;
    juce::TimeSliceThread writerThread { "Carrageenan recorder" };
    juce::int64 recordStartSample = 0;

    struct RecordedMidi { int trackId; double beat; juce::MidiMessage message; };
    juce::AbstractFifo midiFifo { 4096 };
    std::vector<RecordedMidi> midiFifoData = std::vector<RecordedMidi> (4096);
    std::map<int, std::vector<RecordedMidi>> pendingMidi;  // message thread

    juce::AbstractFifo tunerFifo { 1 << 16 };
    std::vector<float> tunerData = std::vector<float> (1 << 16);

    juce::AudioFormatManager audioFormats;
    juce::int64 lastAutosaveMs = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Engine)
};

} // namespace carrageenan
