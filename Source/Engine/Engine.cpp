#include "Engine.h"
#include "BuiltinPlugins.h"
#include "Sequencer.h"
#include "PitchShift.h"
#include "Tempo.h"

namespace carrageenan
{

Engine::Engine()
{
    formatManager.addDefaultFormats();   // VST3 (JUCE_PLUGINHOST_VST3=1)
    audioFormats.registerBasicFormats();
    writerThread.startThread();
    liveMidi.ensureSize (4096);
}

Engine::~Engine()
{
    writerThread.stopThread (2000);
}

juce::File Engine::appDataFolder() const
{
    auto f = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Carrageenan");
    f.createDirectory();
    return f;
}

juce::File Engine::defaultProjectsFolder()
{
    auto f = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Carrageenan Projects");
    f.createDirectory();
    return f;
}

void Engine::initialise()
{
    // Audio device: restore the last settings, otherwise the system default.
    std::unique_ptr<juce::XmlElement> savedDevice;
    auto deviceFile = appDataFolder().getChildFile ("audio-device.xml");
    if (deviceFile.existsAsFile())
        savedDevice = juce::parseXML (deviceFile);

    auto err = deviceManager.initialise (2, 2, savedDevice.get(), true);
    if (err.isNotEmpty())
    {
        DBG ("Audio device error: " + err);
    }

    // Every connected USB MIDI keyboard plays the selected track.
    for (auto& d : juce::MidiInput::getAvailableDevices())
        deviceManager.setMidiInputDeviceEnabled (d.identifier, true);
    deviceManager.addMidiInputDeviceCallback ({}, &midiCollector);

    // Plugins found last time
    auto pluginFile = appDataFolder().getChildFile ("plugins.xml");
    if (auto xml = juce::parseXML (pluginFile))
        knownPlugins.recreateFromXml (*xml);

    auto pathFile = appDataFolder().getChildFile ("plugin-folders.txt");
    if (pathFile.existsAsFile())
        pluginSearchPath = juce::FileSearchPath (pathFile.loadFileAsString().trim());
    if (pluginSearchPath.getNumPaths() == 0)
        if (auto* f = findFormat ("VST3"))
            pluginSearchPath = f->getDefaultLocationsToSearch();

    auto vst2File = appDataFolder().getChildFile ("plugin-folders-vst2.txt");
    if (vst2File.existsAsFile())
        vst2SearchPath = juce::FileSearchPath (vst2File.loadFileAsString().trim());
    if (vst2SearchPath.getNumPaths() == 0)
        vst2SearchPath = defaultVst2Folders();

    newProject();
    deviceManager.addAudioCallback (this);
    startTimer (50);
}

void Engine::shutdown()
{
    stopTimer();
    stop();
    clearHistory();
    deviceManager.removeAudioCallback (this);
    deviceManager.removeMidiInputDeviceCallback ({}, &midiCollector);
    saveSettings();
    juce::ScopedLock sl (lock);
    for (auto& t : tracks)
    {
        destroySlot (t->instrument);
        for (auto& s : t->effects)
            destroySlot (s);
    }
    tracks.clear();
    deviceManager.closeAudioDevice();
}

void Engine::saveSettings()
{
    if (auto xml = deviceManager.createStateXml())
        xml->writeTo (appDataFolder().getChildFile ("audio-device.xml"));
    appDataFolder().getChildFile ("plugin-folders.txt").replaceWithText (pluginSearchPath.toString());
    appDataFolder().getChildFile ("plugin-folders-vst2.txt").replaceWithText (vst2SearchPath.toString());
    savePluginList();
}

void Engine::savePluginList()
{
    if (auto xml = knownPlugins.createXml())
        xml->writeTo (appDataFolder().getChildFile ("plugins.xml"));
}

juce::AudioPluginFormat* Engine::findFormat (const juce::String& name) const
{
    for (auto* f : formatManager.getFormats())
        if (f->getName() == name)
            return f;
    return nullptr;
}

juce::FileSearchPath Engine::defaultVst2Folders()
{
    juce::FileSearchPath p;
   #if JUCE_PLUGINHOST_VST
    p = juce::VSTPluginFormat().getDefaultLocationsToSearch();   // includes the folder set in the Windows registry
   #endif
   #if JUCE_WINDOWS
    // The usual 64-bit VST2 folders. "Program Files (x86)" is left out on purpose: those are
    // 32-bit plugins, which a 64-bit program can't load.
    for (auto* path : { "C:\\Program Files\\VSTPlugins", "C:\\Program Files\\Steinberg\\VstPlugins",
                        "C:\\Program Files\\Common Files\\VST2", "C:\\Program Files\\Common Files\\Steinberg\\VST2",
                        "C:\\Program Files\\Native Instruments\\VSTPlugins 64 bit" })
        if (juce::File (path).isDirectory())
            p.addIfNotAlreadyThere (juce::File (path));
   #endif
    for (int i = p.getNumPaths(); --i >= 0;)
        if (p.getRawString (i).containsIgnoreCase ("(x86)"))
            p.remove (i);
    return p;
}

juce::StringArray Engine::failedPlugins() const
{
    return knownPlugins.getBlacklistedFiles();
}

double Engine::latencyMs() const
{
    if (auto* d = deviceManager.getCurrentAudioDevice())
    {
        const auto sr = d->getCurrentSampleRate();
        if (sr > 0)
            return 1000.0 * (d->getInputLatencyInSamples() + d->getOutputLatencyInSamples()) / sr;
    }
    return 0.0;
}

// ============================================================================
//  Plugins
// ============================================================================
void Engine::preparePlugin (juce::AudioPluginInstance& p)
{
    p.setPlayHead (this);
    p.enableAllBuses();
    p.setRateAndBufferSizeDetails (sampleRate, blockSize);
    p.prepareToPlay (sampleRate, blockSize);
}

std::unique_ptr<juce::AudioPluginInstance> Engine::createPlugin (const juce::PluginDescription& desc, juce::String& error)
{
    std::unique_ptr<juce::AudioPluginInstance> p;
    if (isBuiltinDescription (desc))
        p = createBuiltin (desc.fileOrIdentifier);
    else
        p = formatManager.createPluginInstance (desc, sampleRate, blockSize, error);

    if (p == nullptr)
    {
        if (error.isEmpty())
            error = "Couldn't open \"" + desc.name + "\".";
        return nullptr;
    }
    preparePlugin (*p);
    return p;
}

void Engine::destroySlot (PluginSlot& slot)
{
    if (slot.instance != nullptr)
    {
        if (onPluginWillBeDeleted)
            onPluginWillBeDeleted (slot.instance.get());
        slot.instance.reset();   // really deleted once the undo history lets go of it too
    }
}

bool Engine::setInstrument (int trackId, const juce::PluginDescription& desc, juce::String& error)
{
    auto p = createPlugin (desc, error);
    if (p == nullptr)
        return false;

    PluginSlot old;
    {
        ScopedEdit e (*this, "Change instrument");
        auto* t = findTrack (trackId);
        if (t == nullptr) return false;
        old = std::move (t->instrument);
        t->instrument.instance = std::move (p);
        t->instrument.description = t->instrument.instance->getPluginDescription();
        t->instrument.bypassed = false;
        prepareTrack (*t);
    }
    destroySlot (old);
    return true;
}

void Engine::removeInstrument (int trackId)
{
    PluginSlot old;
    {
        ScopedEdit e (*this, "Remove instrument");
        if (auto* t = findTrack (trackId))
        {
            old = std::move (t->instrument);
            t->instrument = {};
        }
    }
    destroySlot (old);
}

bool Engine::insertEffect (int trackId, int slotIndex, const juce::PluginDescription& desc, juce::String& error)
{
    auto p = createPlugin (desc, error);
    if (p == nullptr)
        return false;

    PluginSlot old;
    {
        ScopedEdit e (*this, "Add effect");
        auto* t = findTrack (trackId);
        if (t == nullptr) return false;
        PluginSlot slot;
        slot.instance = std::move (p);
        slot.description = slot.instance->getPluginDescription();
        if (slotIndex >= 0 && slotIndex < (int) t->effects.size())
        {
            old = std::move (t->effects[(size_t) slotIndex]);
            t->effects[(size_t) slotIndex] = std::move (slot);
        }
        else
            t->effects.push_back (std::move (slot));
        prepareTrack (*t);
    }
    destroySlot (old);
    return true;
}

void Engine::removeEffect (int trackId, int slotIndex)
{
    PluginSlot old;
    {
        ScopedEdit e (*this, "Remove effect");
        auto* t = findTrack (trackId);
        if (t == nullptr || slotIndex < 0 || slotIndex >= (int) t->effects.size()) return;
        old = std::move (t->effects[(size_t) slotIndex]);
        t->effects.erase (t->effects.begin() + slotIndex);
    }
    destroySlot (old);
}

void Engine::instantiateTrackPlugins (Track& t)
{
    auto load = [this] (PluginSlot& slot)
    {
        if (slot.description.name.isEmpty() && slot.description.fileOrIdentifier.isEmpty())
            return;
        juce::String err;
        // Prefer the description found by the latest scan (paths may have changed).
        juce::PluginDescription desc = slot.description;
        if (! isBuiltinDescription (desc))
        {
            const auto types = knownPlugins.getTypes();
            bool found = false;
            for (auto& known : types)
                if (known.isDuplicateOf (desc)) { desc = known; found = true; break; }
            if (! found)   // moved since the song was saved: same plugin, same format
                for (auto& known : types)
                    if (known.name == desc.name && known.manufacturerName == desc.manufacturerName
                        && known.pluginFormatName == desc.pluginFormatName)
                        { desc = known; break; }
        }
        slot.instance = createPlugin (desc, err);
        if (slot.instance != nullptr)
            restorePluginState (*slot.instance, slot.pendingState);
    };
    if (t.type == TrackType::instrument)
        load (t.instrument);
    for (auto& s : t.effects)
        load (s);
}

// ============================================================================
//  Tracks
// ============================================================================
Track* Engine::findTrack (int id) const
{
    for (auto& t : tracks)
        if (t->id == id)
            return t.get();
    return nullptr;
}

int Engine::indexOfTrack (int id) const
{
    for (size_t i = 0; i < tracks.size(); ++i)
        if (tracks[i]->id == id)
            return (int) i;
    return -1;
}

void Engine::prepareTrack (Track& t)
{
    int channels = 2;
    auto consider = [&] (PluginSlot& s)
    {
        if (s.instance != nullptr)
            channels = juce::jmax (channels, s.instance->getTotalNumInputChannels(), s.instance->getTotalNumOutputChannels());
    };
    consider (t.instrument);
    for (auto& s : t.effects)
        consider (s);
    t.workBuffer.setSize (channels, blockSize, false, true, true);
    t.midiBuffer.ensureSize (4096);
}

Track* Engine::addTrack (TrackType type, const juce::String& name)
{
    auto t = std::make_unique<Track>();
    t->id = nextTrackId++;
    t->type = type;
    t->name = name;
    t->colour = colourForIndex ((int) tracks.size());
    auto* raw = t.get();
    {
        ScopedEdit e (*this, "Add track");
        prepareTrack (*t);
        tracks.push_back (std::move (t));
    }
    selectedTrackId = raw->id;
    return raw;
}

void Engine::removeTrack (int trackId)
{
    std::unique_ptr<Track> old;
    {
        ScopedEdit e (*this, "Delete track");
        auto idx = indexOfTrack (trackId);
        if (idx < 0) return;
        old = std::move (tracks[(size_t) idx]);
        tracks.erase (tracks.begin() + idx);
        for (auto& t : tracks)
            if (t->duckSourceId == trackId)
                t->duckSourceId = 0;
    }
    destroySlot (old->instrument);
    for (auto& s : old->effects)
        destroySlot (s);
    if (selectedTrackId == trackId)
        selectedTrackId = tracks.empty() ? 0 : tracks.front()->id;
}

void Engine::moveTrack (int trackId, int delta)
{
    ScopedEdit e (*this, "Move track");
    auto idx = indexOfTrack (trackId);
    auto to = idx + delta;
    if (idx < 0 || to < 0 || to >= (int) tracks.size()) return;
    std::swap (tracks[(size_t) idx], tracks[(size_t) to]);
}

// ============================================================================
//  Audio clips
// ============================================================================
void Engine::loadClipAudio (AudioClip& c)
{
    std::unique_ptr<juce::AudioFormatReader> reader (audioFormats.createReaderFor (c.file));
    if (reader == nullptr || reader->lengthInSamples <= 0)
        return;

    const int numCh = juce::jlimit (1, 2, (int) reader->numChannels);
    juce::AudioBuffer<float> src (numCh, (int) reader->lengthInSamples);
    reader->read (&src, 0, (int) reader->lengthInSamples, 0, true, numCh > 1);

    auto result = std::make_shared<juce::AudioBuffer<float>>();
    if (std::abs (reader->sampleRate - sampleRate) < 1.0)
        *result = std::move (src);
    else
    {
        const double ratio = reader->sampleRate / sampleRate;
        const int outLen = (int) ((double) src.getNumSamples() / ratio);
        result->setSize (numCh, outLen);
        for (int ch = 0; ch < numCh; ++ch)
        {
            juce::LagrangeInterpolator interp;
            interp.process (ratio, src.getReadPointer (ch), result->getWritePointer (ch), outLen);
        }
    }
    c.original.reset();
    c.buffer = result;
    c.bufferRate = sampleRate;
    if (std::abs (c.pitchSemitones) > 0.001f || std::abs (c.pitchCents) > 0.05f || std::abs (c.timeRatio - 1.0) > 1.0e-6)
    {
        auto shifted = std::make_shared<juce::AudioBuffer<float>>();
        if (pitchShiftBuffer (*result, *shifted, sampleRate, c.pitchSemitones + c.pitchCents / 100.0, {}, c.timeRatio))
        {
            c.original = result;
            c.buffer = shifted;
        }
    }
    if (c.name.isEmpty())
        c.name = c.file.getFileNameWithoutExtension();
}

bool Engine::addAudioClipFromFile (Track& t, const juce::File& file, double startBeat, bool copyIntoProject, juce::String& error)
{
    juce::File target = file;
    if (copyIntoProject && ! file.isAChildOf (audioFolder()))
    {
        audioFolder().createDirectory();
        target = audioFolder().getNonexistentChildFile (file.getFileNameWithoutExtension(), file.getFileExtension(), false);
        if (! file.copyFileTo (target))
        {
            error = "Couldn't copy " + file.getFileName() + " into the project folder.";
            return false;
        }
    }
    AudioClip c;
    c.file = target;
    c.start = startBeat;
    loadClipAudio (c);
    if (c.buffer == nullptr)
    {
        error = "Couldn't read " + file.getFileName() + ". Try WAV, AIFF, FLAC, OGG or MP3.";
        return false;
    }
    ScopedEdit e (*this, "Import audio");
    t.audioClips.push_back (std::move (c));
    return true;
}

double Engine::songEndBeats() const
{
    double end = 0.0;
    const double spb = samplesPerBeat();
    for (auto& t : tracks)
    {
        for (auto& c : t->audioClips)
            end = juce::jmax (end, c.start + c.lengthSeconds() * sampleRate / spb);
        for (auto& c : t->midiClips)
            end = juce::jmax (end, c.start + c.length);
        if (t->pattern.enabled)
            end = juce::jmax (end, 16.0); // a pattern-only song: export 4 bars
    }
    return end;
}

// ============================================================================
//  Transport
// ============================================================================
double Engine::getPositionBeats() const
{
    return (double) positionSamples.load() / samplesPerBeat();
}

void Engine::setPositionBeats (double beats)
{
    positionSamples = (juce::int64) (juce::jmax (0.0, beats) * samplesPerBeat());
    juce::ScopedLock sl (lock);
    for (auto& t : tracks)
        t->needsAllNotesOff = true;
}

void Engine::play()
{
    playing = true;
    sendChangeMessage();
}

void Engine::stop()
{
    if (recording)
        stopRecording();
    playing = false;
    {
        juce::ScopedLock sl (lock);
        for (auto& t : tracks)
            t->needsAllNotesOff = true;
    }
    sendChangeMessage();
}

void Engine::startRecording()
{
    if (recording)
        return;
    audioFolder().createDirectory();
    const double startBeat = getPositionBeats();
    std::vector<std::unique_ptr<ActiveRecording>> recs;
    {
        juce::ScopedLock sl (lock);
        for (auto& t : tracks)
        {
            if (! t->armed || t->type != TrackType::audio)
                continue;
            auto r = std::make_unique<ActiveRecording>();
            r->trackId = t->id;
            r->firstChannel = t->inputChannel;
            r->stereo = t->stereoInput;
            r->startBeat = startBeat;
            r->file = audioFolder().getNonexistentChildFile (
                juce::File::createLegalFileName (t->name) + " take " + juce::Time::getCurrentTime().formatted ("%H%M%S"), ".wav", false);
            juce::WavAudioFormat wav;
            std::unique_ptr<juce::OutputStream> os (r->file.createOutputStream().release());
            if (os == nullptr)
                continue;
            auto writer = wav.createWriterFor (os, juce::AudioFormatWriterOptions{}.withSampleRate (sampleRate)
                                                       .withNumChannels (r->stereo ? 2 : 1).withBitsPerSample (24));
            if (writer == nullptr)
                continue;
            r->writer = std::make_unique<juce::AudioFormatWriter::ThreadedWriter> (writer.release(), writerThread, 65536);
            recs.push_back (std::move (r));
        }
    }
    {
        juce::ScopedLock rl (recordLock);
        activeRecordings = std::move (recs);
    }
    recordStartSample = positionSamples.load();
    recording = true;
    playing = true;
    sendChangeMessage();
}

void Engine::stopRecording()
{
    if (! recording)
        return;
    recording = false;
    checkpoint ("Record");
    ScopedNoUndo noUndo (*this);

    std::vector<std::unique_ptr<ActiveRecording>> done;
    {
        juce::ScopedLock rl (recordLock);
        done = std::move (activeRecordings);
        activeRecordings.clear();
    }

    // Shift takes earlier by the sound card's round-trip latency so they line up with what you heard.
    double latencySeconds = 0.0;
    if (auto* d = deviceManager.getCurrentAudioDevice())
        latencySeconds = (d->getInputLatencyInSamples() + d->getOutputLatencyInSamples()) / juce::jmax (1.0, d->getCurrentSampleRate());

    for (auto& r : done)
    {
        r->writer.reset(); // flushes and closes the file
        AudioClip c;
        c.file = r->file;
        c.start = r->startBeat;
        c.offsetSeconds = latencySeconds;
        loadClipAudio (c);
        if (c.buffer == nullptr)
            continue;
        ScopedEdit e (*this);
        if (auto* t = findTrack (r->trackId))
            t->audioClips.push_back (std::move (c));
    }

    finishRecordings();
    sendChangeMessage();
}

void Engine::finishRecordings()
{
    timerCallback(); // drain the MIDI fifo
    for (auto& [trackId, events] : pendingMidi)
    {
        if (events.empty())
            continue;
        std::map<int, std::pair<double, float>> open;
        std::vector<Note> notes;
        double first = 1.0e12, last = 0.0;
        for (auto& ev : events)
        {
            const auto& m = ev.message;
            if (m.isNoteOn())
                open[m.getNoteNumber()] = { ev.beat, m.getFloatVelocity() };
            else if (m.isNoteOff() && open.count (m.getNoteNumber()))
            {
                auto [s, vel] = open[m.getNoteNumber()];
                open.erase (m.getNoteNumber());
                notes.push_back ({ s, juce::jmax (0.05, ev.beat - s), m.getNoteNumber(), vel });
                first = juce::jmin (first, s);
                last = juce::jmax (last, ev.beat);
            }
        }
        for (auto& [pitch, sv] : open)
        {
            notes.push_back ({ sv.first, 0.5, pitch, sv.second });
            first = juce::jmin (first, sv.first);
            last = juce::jmax (last, sv.first + 0.5);
        }
        if (notes.empty())
            continue;
        MidiClip clip;
        clip.name = "Recorded";
        clip.start = std::floor (first / 4.0) * 4.0;
        clip.length = juce::jmax (4.0, std::ceil (last / 4.0) * 4.0 - clip.start);
        for (auto& n : notes)
            n.start -= clip.start;
        ScopedEdit e (*this);
        if (auto* t = findTrack (trackId))
            t->midiClips.push_back (std::move (clip));
    }
    pendingMidi.clear();
}

void Engine::timerCallback()
{
    // Move recorded MIDI from the audio thread's FIFO to the message thread.
    int start1, size1, start2, size2;
    midiFifo.prepareToRead (midiFifo.getNumReady(), start1, size1, start2, size2);
    for (int i = 0; i < size1; ++i) { auto& e = midiFifoData[(size_t) (start1 + i)]; pendingMidi[e.trackId].push_back (e); }
    for (int i = 0; i < size2; ++i) { auto& e = midiFifoData[(size_t) (start2 + i)]; pendingMidi[e.trackId].push_back (e); }
    midiFifo.finishedRead (size1 + size2);

    const auto now = juce::Time::currentTimeMillis();
    if (dirty && ! recording && now - lastAutosaveMs > 120000)
    {
        lastAutosaveMs = now;
        autosave();
    }
}

// ============================================================================
//  Project files
// ============================================================================
void Engine::newProject()
{
    stop();
    {
        juce::ScopedLock sl (lock);
        for (auto& t : tracks)
        {
            destroySlot (t->instrument);
            for (auto& s : t->effects)
                destroySlot (s);
        }
        tracks.clear();
    }
    projectName = "Song " + juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H%M");
    projectFolder = defaultProjectsFolder().getChildFile (projectName);   // created on first save / recording / import
    projectFile = projectFolder.getChildFile (projectName + ".carrageenan");
    bpm = 120.0;
    songKey = {};
    looping = false;
    loopStart = 0.0;
    loopEnd = 16.0;
    positionSamples = 0;
    dirty = false;
    clearHistory();
    sendChangeMessage();
}

bool Engine::saveProject (const juce::File& file)
{
    auto* root = new juce::DynamicObject();
    root->setProperty ("app", "Carrageenan");
    root->setProperty ("version", 1);
    root->setProperty ("bpm", bpm.load());
    root->setProperty ("keyRoot", songKey.root);
    root->setProperty ("keyScale", songKey.scale);
    root->setProperty ("looping", looping.load());
    root->setProperty ("loopStart", loopStart.load());
    root->setProperty ("loopEnd", loopEnd.load());
    root->setProperty ("masterVolumeDb", masterVolumeDb.load());
    juce::Array<juce::var> trackList;
    {
        juce::ScopedLock sl (lock);
        for (auto& t : tracks)
            trackList.add (trackToVar (*t));
    }
    root->setProperty ("tracks", trackList);

    // If the song moves to a new folder, bring its audio along.
    const auto newFolder = file.getParentDirectory();
    if (newFolder != projectFolder)
    {
        auto newAudio = newFolder.getChildFile ("Audio");
        newAudio.createDirectory();
        juce::ScopedLock sl (lock);
        for (auto& t : tracks)
            for (auto& c : t->audioClips)
            {
                auto dest = newAudio.getChildFile (c.file.getFileName());
                if (! dest.existsAsFile())
                    c.file.copyFileTo (dest);
                c.file = dest;
            }
    }

    newFolder.createDirectory();
    const auto json = juce::JSON::toString (juce::var (root), false);
    if (! file.replaceWithText (json))
        return false;
    if (file.getFileName() != "autosave.carrageenan")
    {
        projectFile = file;
        projectFolder = newFolder;
        projectName = file.getFileNameWithoutExtension();
        dirty = false;
        appDataFolder().getChildFile ("last-song.txt").replaceWithText (file.getFullPathName());
        sendChangeMessage();
    }
    return true;
}

bool Engine::saveNewVersion()
{
    auto base = projectFile.getFileNameWithoutExtension().upToLastOccurrenceOf (" v", false, false);
    if (base.isEmpty())
        base = projectFile.getFileNameWithoutExtension();
    for (int v = 2; v < 1000; ++v)
    {
        auto f = projectFolder.getChildFile (base + " v" + juce::String (v) + ".carrageenan");
        if (! f.existsAsFile())
            return saveProject (f);
    }
    return false;
}

void Engine::autosave()
{
    projectFolder.createDirectory();
    saveProject (projectFolder.getChildFile ("autosave.carrageenan"));
}

bool Engine::loadProject (const juce::File& file, juce::String& error)
{
    auto root = juce::JSON::parse (file);
    if (! root.isObject() || (root["app"].toString() != "Carrageenan" && root["app"].toString() != "Carry-On"))
    {
        error = file.getFileName() + " isn't a Carrageenan song.";
        return false;
    }
    newProject();
    {
        // remove the empty folder newProject() just made
        auto unused = projectFolder;
        unused.getChildFile ("Audio").deleteFile();
        unused.deleteFile();
    }
    projectFile = file;
    projectFolder = file.getParentDirectory();
    projectName = file.getFileNameWithoutExtension();
    bpm = (double) root["bpm"];
    if (bpm.load() < 20.0) bpm = 120.0;
    songKey = {};
    if (root.hasProperty ("keyRoot"))
        songKey = { (int) root["keyRoot"], (int) root["keyScale"] };
    looping = (bool) root["looping"];
    loopStart = (double) root["loopStart"];
    loopEnd = (double) root["loopEnd"];
    masterVolumeDb = (float) root["masterVolumeDb"];

    juce::StringArray missing;
    std::map<int, int> idMap;   // id saved in the file -> id in this session
    if (auto* arr = root["tracks"].getArray())
        for (auto& tv : *arr)
        {
            auto t = trackFromVar (tv, projectFolder);
            t->id = nextTrackId++;
            idMap[(int) tv["savedId"]] = t->id;
            if (t->frozen)
            {
                loadClipAudio (t->frozenAudio);
                if (t->frozenAudio.buffer == nullptr)
                {
                    t->frozen = false;   // the plugins are still there, so it just plays live
                    missing.add ("frozen audio for " + t->name + " (unfrozen it instead)");
                }
            }
            for (auto& c : t->audioClips)
            {
                loadClipAudio (c);
                if (c.buffer == nullptr)
                    missing.add ("audio file " + c.file.getFileName());
            }
            instantiateTrackPlugins (*t);
            if (t->type == TrackType::instrument && t->instrument.instance == nullptr && t->instrument.description.name.isNotEmpty())
                missing.add ("plugin " + t->instrument.description.name);
            for (auto& s : t->effects)
                if (s.instance == nullptr)
                    missing.add ("plugin " + s.description.name);
            juce::ScopedLock sl (lock);
            prepareTrack (*t);
            tracks.push_back (std::move (t));
        }

    for (auto& t : tracks)
        t->duckSourceId = idMap.count (t->duckSourceId) ? idMap[t->duckSourceId] : 0;
    if (! tracks.empty())
        selectedTrackId = tracks.front()->id;
    if (missing.size() > 0)
        error = "Opened, but these couldn't be found:\n" + missing.joinIntoString ("\n");
    appDataFolder().getChildFile ("last-song.txt").replaceWithText (file.getFullPathName());
    dirty = false;
    clearHistory();
    sendChangeMessage();
    return true;
}

// ============================================================================
//  Audio callback
// ============================================================================
void Engine::audioDeviceAboutToStart (juce::AudioIODevice* device)
{
    const double newRate = device->getCurrentSampleRate();
    const bool rateChanged = std::abs (newRate - sampleRate) > 1.0;
    // Keep the song position (in beats) when the sample rate changes.
    const double beats = getPositionBeats();
    sampleRate = newRate;
    blockSize = juce::jmax (32, device->getCurrentBufferSizeSamples());
    positionSamples = (juce::int64) (beats * samplesPerBeat());

    juce::ScopedLock sl (lock);
    masterBuffer.setSize (2, blockSize, false, true, true);
    safetyLimiter.prepare ({ sampleRate, (juce::uint32) blockSize, 2 });
    safetyLimiter.setThreshold (-0.3f);
    safetyLimiter.setRelease (50.0f);
    for (auto& t : tracks)
    {
        if (t->instrument.instance) preparePlugin (*t->instrument.instance);
        for (auto& s : t->effects)
            if (s.instance) preparePlugin (*s.instance);
        prepareTrack (*t);
        if (rateChanged)
        {
            for (auto& c : t->audioClips)
                loadClipAudio (c);
            if (t->frozen)
                loadClipAudio (t->frozenAudio);
        }
    }
}

void Engine::audioDeviceStopped() {}

void Engine::audioDeviceIOCallbackWithContext (const float* const* in, int numIn, float* const* out, int numOut,
                                               int numSamples, const juce::AudioIODeviceCallbackContext&)
{
    int done = 0;
    while (done < numSamples)
    {
        const int n = juce::jmin (blockSize, numSamples - done);

        // Pointers to this chunk of the input
        const float* inChunk[64] {};
        for (int ch = 0; ch < juce::jmin (numIn, 64); ++ch)
            inChunk[ch] = in[ch] != nullptr ? in[ch] + done : nullptr;

        // Tuner input
        if (tunerActive)
        {
            const int ch = tunerChannel.load();
            if (ch >= 0 && ch < numIn && inChunk[ch] != nullptr)
            {
                int s1, z1, s2, z2;
                tunerFifo.prepareToWrite (n, s1, z1, s2, z2);
                if (z1 > 0) std::copy (inChunk[ch], inChunk[ch] + z1, tunerData.begin() + s1);
                if (z2 > 0) std::copy (inChunk[ch] + z1, inChunk[ch] + z1 + z2, tunerData.begin() + s2);
                tunerFifo.finishedWrite (z1 + z2);
            }
        }

        // Record armed tracks
        if (recording)
        {
            juce::ScopedTryLock rl (recordLock);
            if (rl.isLocked())
                for (auto& r : activeRecordings)
                {
                    static const float silence[8192] {};
                    const float* chans[2] { silence, silence };
                    if (r->firstChannel < numIn && inChunk[r->firstChannel] != nullptr) chans[0] = inChunk[r->firstChannel];
                    if (r->stereo && r->firstChannel + 1 < numIn && inChunk[r->firstChannel + 1] != nullptr) chans[1] = inChunk[r->firstChannel + 1];
                    if (n <= 8192)
                        r->writer->write (chans, n);
                }
        }

        juce::ScopedTryLock sl (lock);
        if (sl.isLocked() && ! renderingOffline && masterBuffer.getNumSamples() >= n)
        {
            renderBlock (masterBuffer, n, inChunk, numIn, false);
            const bool silent = tunerActive && tunerMutesOutput;
            for (int ch = 0; ch < numOut; ++ch)
                if (out[ch] != nullptr)
                {
                    if (silent) juce::FloatVectorOperations::clear (out[ch] + done, n);
                    else juce::FloatVectorOperations::copy (out[ch] + done, masterBuffer.getReadPointer (juce::jmin (ch, 1)), n);
                }
        }
        else
        {
            for (int ch = 0; ch < numOut; ++ch)
                if (out[ch] != nullptr)
                    juce::FloatVectorOperations::clear (out[ch] + done, n);
            if (playing && ! renderingOffline)
                positionSamples += n; // keep time moving even if a block was skipped
        }
        done += n;
    }
}

int Engine::readTunerInput (float* dest, int maxSamples)
{
    int s1, z1, s2, z2;
    tunerFifo.prepareToRead (juce::jmin (maxSamples, tunerFifo.getNumReady()), s1, z1, s2, z2);
    if (z1 > 0) std::copy (tunerData.begin() + s1, tunerData.begin() + s1 + z1, dest);
    if (z2 > 0) std::copy (tunerData.begin() + s2, tunerData.begin() + s2 + z2, dest + z1);
    tunerFifo.finishedRead (z1 + z2);
    return z1 + z2;
}

void Engine::collectMidiForTrack (Track& t, double b0, double b1, int n, bool)
{
    const double spb = samplesPerBeat();
    auto offsetOf = [&] (double beat) { return juce::jlimit (0, n - 1, (int) ((beat - b0) * spb)); };

    // With the arpeggiator on, clip notes are what it plays from, not played directly
    if (t.pattern.enabled && t.pattern.mode == StepPattern::Mode::arp)
        return;

    for (auto& c : t.midiClips)
    {
        const double cs = c.start, ce = c.start + c.length;
        if (ce < b0 || cs >= b1)
            continue;
        for (auto& note : c.notes)
        {
            if (note.start >= c.length) continue;
            const double s = cs + note.start;
            const double e = juce::jmin (s + note.length, ce);
            if (s >= b0 && s < b1)
                t.midiBuffer.addEvent (juce::MidiMessage::noteOn (1, note.pitch, juce::jlimit (0.01f, 1.0f, note.velocity)), offsetOf (s));
            if (e >= b0 && e < b1)
                t.midiBuffer.addEvent (juce::MidiMessage::noteOff (1, note.pitch), offsetOf (e));
        }
    }

}

void Engine::addAudioClips (Track& t, juce::int64 startSample, int n)
{
    const double spb = samplesPerBeat();
    for (auto& c : t.audioClips)
    {
        auto* buf = c.buffer.get();
        if (buf == nullptr) continue;
        const juce::int64 clipStart = (juce::int64) std::llround (c.start * spb);
        const juce::int64 offset = (juce::int64) (c.playOffsetSeconds() * sampleRate);
        const juce::int64 len = buf->getNumSamples() - offset;
        const juce::int64 i0 = std::max<juce::int64> (0, clipStart - startSample);
        const juce::int64 i1 = std::min<juce::int64> (n, clipStart + len - startSample);
        if (i1 <= i0) continue;
        const int srcPos = (int) (startSample + i0 - clipStart + offset);
        for (int ch = 0; ch < 2 && ch < t.workBuffer.getNumChannels(); ++ch)
            t.workBuffer.addFrom (ch, (int) i0, *buf, juce::jmin (ch, buf->getNumChannels() - 1), srcPos, (int) (i1 - i0));
    }
}

void Engine::renderBlock (juce::AudioBuffer<float>& master, int n, const float* const* in, int numIn, bool offline)
{
    for (int ch = 0; ch < master.getNumChannels(); ++ch)
        master.clear (ch, 0, n);

    const bool rolling = playing || offline;
    const juce::int64 pos = positionSamples.load();
    const double spb = samplesPerBeat();
    const double b0 = (double) pos / spb, b1 = (double) (pos + n) / spb;
    const int selected = selectedTrackId.load();

    bool anySolo = false;
    for (auto& t : tracks)
        anySolo = anySolo || t->solo;

    if (! offline)
    {
        liveMidi.clear();
        midiCollector.removeNextBlockOfMessages (liveMidi, n);
        keyboardState.processNextMidiBuffer (liveMidi, 0, n, true);
    }

    // Rendering a single track (stem export / freeze)?
    auto* only = (offline && renderOnlyTrack != 0) ? findTrack (renderOnlyTrack) : nullptr;
    auto needed = [only] (const Track& t) { return only == nullptr || t.id == only->id || t.id == only->duckSourceId; };

    // ---- 1. Make each track's sound (clips / instrument / frozen audio, then effects) ----
    juce::MidiBuffer noMidi;
    for (auto& tp : tracks)
    {
        auto& t = *tp;
        t.processedThisBlock = false;
        if (t.workBuffer.getNumSamples() < n || ! needed (t))
            continue;
        auto& buf = t.workBuffer;
        buf.clear();
        t.midiBuffer.clear();
        t.processedThisBlock = true;
        juce::AudioBuffer<float> view (buf.getArrayOfWritePointers(), buf.getNumChannels(), n);

        if (t.frozen)
        {
            // Frozen: play the rendered audio, don't run any plugins (saves CPU and battery)
            if (rolling && t.frozenAudio.buffer != nullptr)
            {
                auto& fb = *t.frozenAudio.buffer;
                const juce::int64 len = fb.getNumSamples();
                const juce::int64 i0 = std::max<juce::int64> (0, -pos), i1 = std::min<juce::int64> (n, len - pos);
                for (int ch = 0; ch < 2 && ch < view.getNumChannels() && i1 > i0; ++ch)
                    view.addFrom (ch, (int) i0, fb, juce::jmin (ch, fb.getNumChannels() - 1), (int) (pos + i0), (int) (i1 - i0));
            }
            continue;
        }

        if (t.needsAllNotesOff)
        {
            t.midiBuffer.addEvent (juce::MidiMessage::allNotesOff (1), 0);
            t.midiBuffer.addEvent (juce::MidiMessage::allSoundOff (1), 0);
            t.needsAllNotesOff = false;
            t.numPendingOffs = 0;
        }

        if (t.type == TrackType::instrument)
        {
            const bool arp = t.pattern.enabled && t.pattern.mode == StepPattern::Mode::arp;
            if (rolling)
                collectMidiForTrack (t, b0, b1, n, ! offline);
            if (t.id != selected || offline)
                t.liveHeld.fill (false);
            if (! offline && t.id == selected && ! liveMidi.isEmpty())
            {
                if (arp)
                {
                    // Keys you hold feed the arpeggiator instead of playing directly
                    bool wasEmpty = true;
                    for (auto h : t.liveHeld) if (h) { wasEmpty = false; break; }
                    for (const auto meta : liveMidi)
                    {
                        auto m = meta.getMessage();
                        if (m.isNoteOn()) t.liveHeld[(size_t) m.getNoteNumber()] = true;
                        else if (m.isNoteOff()) t.liveHeld[(size_t) m.getNoteNumber()] = false;
                        else t.midiBuffer.addEvent (m, meta.samplePosition);
                    }
                    if (wasEmpty) t.freeRunBeat = 0.0;   // start the pattern from the top when you press a chord
                }
                else
                    t.midiBuffer.addEvents (liveMidi, 0, n, 0);
                if (recording && t.armed)
                    for (const auto meta : liveMidi)
                    {
                        auto m = meta.getMessage();
                        if (! (m.isNoteOn() || m.isNoteOff())) continue;
                        int s1, z1, s2, z2;
                        midiFifo.prepareToWrite (1, s1, z1, s2, z2);
                        if (z1 > 0)
                            midiFifoData[(size_t) s1] = { t.id, b0 + meta.samplePosition / spb, m };
                        midiFifo.finishedWrite (z1);
                    }
            }
            // Step sequencer / arpeggiator
            if (rolling)
                runSequencer (t, { songKey, b0, b1, spb, n, true }, t.midiBuffer);
            else if (arp && ! offline)
            {
                const double f0 = t.freeRunBeat, f1 = f0 + n / spb;
                runSequencer (t, { songKey, f0, f1, spb, n, false }, t.midiBuffer);
                t.freeRunBeat = f1;
            }
            else if (t.numPendingOffs > 0)
                releaseSequencerNotes (t, t.midiBuffer);

            if (t.instrument.instance != nullptr && ! t.instrument.bypassed)
                t.instrument.instance->processBlock (view, t.midiBuffer);
        }
        else
        {
            if (rolling)
                addAudioClips (t, pos, n);
            if (! offline && t.monitor && in != nullptr)
            {
                if (t.inputChannel < numIn && in[t.inputChannel] != nullptr)
                {
                    view.addFrom (0, 0, in[t.inputChannel], n);
                    const int right = (t.stereoInput && t.inputChannel + 1 < numIn && in[t.inputChannel + 1] != nullptr) ? t.inputChannel + 1 : t.inputChannel;
                    if (view.getNumChannels() > 1)
                        view.addFrom (1, 0, in[right], n);
                }
            }
        }

        for (auto& fx : t.effects)
            if (fx.instance != nullptr && ! fx.bypassed)
            {
                noMidi.clear();
                fx.instance->processBlock (view, noMidi);
            }
    }

    // ---- 2. Sidechain ducking: a track dips in volume whenever its source plays ----
    // Uses the source's sound before its fader, so a muted "ghost kick" still pumps the bass.
    for (auto& tp : tracks)
    {
        auto& t = *tp;
        if (! t.processedThisBlock || t.frozen || t.duckSourceId == 0 || t.duckDepth <= 0.0f)
            continue;
        auto* src = findTrack (t.duckSourceId);
        if (src == nullptr || src == &t || ! src->processedThisBlock)
            continue;
        const float* sl = src->workBuffer.getReadPointer (0);
        const float* sr = src->workBuffer.getReadPointer (src->workBuffer.getNumChannels() > 1 ? 1 : 0);
        float* tl = t.workBuffer.getWritePointer (0);
        float* tr = t.workBuffer.getNumChannels() > 1 ? t.workBuffer.getWritePointer (1) : nullptr;
        const float attack = 1.0f - std::exp (-1.0f / (float) (sampleRate * 0.002));
        const float release = std::exp (-1.0f / (float) (sampleRate * juce::jmax (10.0f, t.duckReleaseMs) / 1000.0));
        const float peakFall = std::exp (-1.0f / (float) (sampleRate * 3.0));   // remembers the source's recent loudest hit
        float env = t.duckEnv, peak = t.duckPeak;
        for (int i = 0; i < n; ++i)
        {
            const float x = juce::jmax (std::abs (sl[i]), std::abs (sr[i]));
            env = x > env ? env + (x - env) * attack : env * release;
            peak = juce::jmax (env, peak * peakFall, 1.0e-4f);
            // Works at any source level: a hit as loud as the recent loudest gives the full dip,
            // the tail of the hit (e.g. a long 808 body) lets go quickly.
            const float ratio = juce::jmin (1.0f, env / peak);
            const float g = 1.0f - t.duckDepth * ratio * ratio;
            tl[i] *= g;
            if (tr != nullptr) tr[i] *= g;
        }
        t.duckEnv = env;
        t.duckPeak = peak;
    }

    // ---- 3. Faders, pan, mute/solo, meters, into the master ----
    for (auto& tp : tracks)
    {
        auto& t = *tp;
        if (! t.processedThisBlock || (only != nullptr && only != &t))
            continue;
        juce::AudioBuffer<float> view (t.workBuffer.getArrayOfWritePointers(), t.workBuffer.getNumChannels(), n);

        float gain = juce::Decibels::decibelsToGain (t.volumeDb, -80.0f);
        if (only == nullptr && (t.mute || (anySolo && ! t.solo)))
            gain = 0.0f;
        float gl = gain * juce::jmin (1.0f, 1.0f - t.pan);
        float gr = gain * juce::jmin (1.0f, 1.0f + t.pan);
        if (only != nullptr && renderPreFader)
            gl = gr = 1.0f;   // freezing: keep the fader & pan live
        view.applyGainRamp (0, 0, n, t.lastGainL, gl);
        if (view.getNumChannels() > 1)
            view.applyGainRamp (1, 0, n, t.lastGainR, gr);
        t.lastGainL = gl;
        t.lastGainR = gr;

        const float mL = view.getMagnitude (0, 0, n);
        const float mR = view.getNumChannels() > 1 ? view.getMagnitude (1, 0, n) : mL;
        t.meterL = juce::jmax (mL, t.meterL.load() * 0.85f);
        t.meterR = juce::jmax (mR, t.meterR.load() * 0.85f);

        master.addFrom (0, 0, view, 0, 0, n);
        master.addFrom (1, 0, view, view.getNumChannels() > 1 ? 1 : 0, 0, n);
    }

    // Metronome
    if (! offline && playing && metronome)
    {
        for (int i = 0; i < n; ++i)
        {
            const auto s = pos + i;
            const auto beatIndex = (juce::int64) std::floor ((double) s / spb);
            const auto prevIndex = (juce::int64) std::floor ((double) (s - 1) / spb);
            if (s == 0 || beatIndex != prevIndex)
            {
                metronomeClickRemaining = (juce::int64) (0.03 * sampleRate);
                metronomeAccent = (beatIndex % 4) == 0;
                metronomePhase = 0;
            }
            if (metronomeClickRemaining > 0)
            {
                const double f = metronomeAccent ? 1760.0 : 1320.0;
                const float env = (float) metronomeClickRemaining / (float) (0.03 * sampleRate);
                const float v = 0.25f * env * (float) std::sin (metronomePhase);
                metronomePhase += juce::MathConstants<double>::twoPi * f / sampleRate;
                master.addSample (0, i, v);
                master.addSample (1, i, v);
                --metronomeClickRemaining;
            }
        }
    }

    const float mg = (offline && renderPreFader) ? 1.0f : juce::Decibels::decibelsToGain (masterVolumeDb.load(), -80.0f);
    master.applyGainRamp (0, n, lastMasterGain, mg);
    lastMasterGain = mg;

    const float peakL = master.getMagnitude (0, 0, n), peakR = master.getMagnitude (1, 0, n);
    if (peakL > 1.0f || peakR > 1.0f)
        masterClipped = true;
    masterMeterL = juce::jmax (peakL, masterMeterL.load() * 0.85f);
    masterMeterR = juce::jmax (peakR, masterMeterR.load() * 0.85f);

    if (! offline)
    {
        juce::dsp::AudioBlock<float> block (master.getArrayOfWritePointers(), 2, (size_t) n);
        safetyLimiter.process (juce::dsp::ProcessContextReplacing<float> (block));
    }

    if (rolling)
    {
        juce::int64 next = pos + n;
        if (! offline && looping && loopEnd > loopStart + 0.01 && (double) next / spb >= loopEnd)
        {
            next = (juce::int64) (loopStart.load() * spb);
            for (auto& t : tracks)
                t->needsAllNotesOff = true;
        }
        positionSamples = next;
    }
}

// ============================================================================
//  Offline render for export
// ============================================================================
bool Engine::renderOffline (double startBeat, double endBeat, double tailSeconds,
                            juce::AudioBuffer<float>& out, std::function<bool (double)> progress,
                            int onlyTrackId, bool preFader)
{
    stop();
    const auto savedPos = positionSamples.load();
    renderingOffline = true;
    bool cancelled = false;
    {
        juce::ScopedLock sl (lock);
        auto forEachPlugin = [this] (auto fn)
        {
            for (auto& t : tracks)
            {
                if (t->instrument.instance) fn (*t->instrument.instance);
                for (auto& s : t->effects)
                    if (s.instance) fn (*s.instance);
            }
        };
        forEachPlugin ([] (juce::AudioPluginInstance& p) { p.setNonRealtime (true); p.reset(); });
        renderOnlyTrack = onlyTrackId;
        renderPreFader = preFader;
        for (auto& t : tracks)
        {
            t->needsAllNotesOff = true;
            t->duckEnv = t->duckPeak = 0.0f;
            t->lastGainL = t->lastGainR = juce::Decibels::decibelsToGain (t->volumeDb, -80.0f);
            if (preFader && t->id == onlyTrackId)
                t->lastGainL = t->lastGainR = 1.0f;
        }
        const float savedMasterGain = lastMasterGain;
        lastMasterGain = preFader ? 1.0f : juce::Decibels::decibelsToGain (masterVolumeDb.load(), -80.0f);

        const double spb = samplesPerBeat();
        const auto startS = (juce::int64) (startBeat * spb);
        const auto endS = (juce::int64) (endBeat * spb + tailSeconds * sampleRate);
        const auto total = std::max<juce::int64> (1, endS - startS);
        out.setSize (2, (int) total);
        out.clear();
        positionSamples = startS;

        juce::AudioBuffer<float> block (2, blockSize);
        for (juce::int64 done = 0; done < total; done += blockSize)
        {
            const int n = (int) std::min<juce::int64> (blockSize, total - done);
            renderBlock (block, n, nullptr, 0, true);
            for (int ch = 0; ch < 2; ++ch)
                out.copyFrom (ch, (int) done, block, ch, 0, n);
            if (progress && ! progress ((double) done / (double) total))
            {
                cancelled = true;
                break;
            }
        }
        forEachPlugin ([] (juce::AudioPluginInstance& p) { p.setNonRealtime (false); p.reset(); });
        for (auto& t : tracks)
            t->needsAllNotesOff = true;
        renderOnlyTrack = 0;
        renderPreFader = false;
        lastMasterGain = savedMasterGain;
    }
    positionSamples = savedPos;
    renderingOffline = false;
    return ! cancelled;
}

// ============================================================================
//  AudioPlayHead: tells plugins the tempo and position
// ============================================================================
juce::Optional<juce::AudioPlayHead::PositionInfo> Engine::getPosition() const
{
    PositionInfo info;
    const auto pos = positionSamples.load();
    const double ppq = (double) pos / samplesPerBeat();
    info.setBpm (bpm.load());
    info.setTimeSignature (TimeSignature { 4, 4 });
    info.setTimeInSamples (pos);
    info.setTimeInSeconds ((double) pos / sampleRate);
    info.setPpqPosition (ppq);
    info.setPpqPositionOfLastBarStart (std::floor (ppq / 4.0) * 4.0);
    info.setIsPlaying (playing.load() || renderingOffline.load());
    info.setIsRecording (recording.load());
    info.setIsLooping (looping.load());
    info.setLoopPoints (LoopPoints { loopStart.load(), loopEnd.load() });
    return info;
}


// ============================================================================
//  Freeze
// ============================================================================
bool Engine::hasContentToRender (const Track& t) const
{
    return ! t.audioClips.empty() || ! t.midiClips.empty() || (t.type == TrackType::instrument && t.pattern.enabled) || t.frozen;
}

static bool writeFloatWav (const juce::File& file, const juce::AudioBuffer<float>& audio, double rate)
{
    file.deleteFile();
    std::unique_ptr<juce::OutputStream> os (file.createOutputStream().release());
    if (os == nullptr)
        return false;
    juce::WavAudioFormat wav;
    auto writer = wav.createWriterFor (os, juce::AudioFormatWriterOptions{}.withSampleRate (rate).withNumChannels (audio.getNumChannels())
                                               .withBitsPerSample (32)
                                               .withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
    return writer != nullptr && writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples());
}

bool Engine::renderFreezeFile (int trackId, juce::File& fileOut, juce::String& error, std::function<bool (double)> progress)
{
    double end = 0.0;
    juce::String name;
    {
        juce::ScopedLock sl (lock);
        auto* t = findTrack (trackId);
        if (t == nullptr) { error = "That track no longer exists."; return false; }
        if (t->frozen) { error = t->name + " is already frozen."; return false; }
        if (! hasContentToRender (*t)) { error = t->name + " has nothing to freeze yet - add a clip or a step pattern first."; return false; }
        end = songEndBeats();
        name = t->name;
    }
    juce::AudioBuffer<float> audio;
    if (! renderOffline (0.0, juce::jmax (end, 4.0), 4.0, audio, progress, trackId, true))
    {
        error = "Freeze cancelled.";
        return false;
    }
    auto folder = audioFolder().getChildFile ("Frozen");
    folder.createDirectory();
    fileOut = folder.getNonexistentChildFile (juce::File::createLegalFileName (name) + " frozen", ".wav", false);
    if (! writeFloatWav (fileOut, audio, sampleRate))
    {
        error = "Couldn't write " + fileOut.getFullPathName();
        return false;
    }
    return true;
}

bool Engine::applyFreeze (int trackId, const juce::File& file, juce::String& error)
{
    AudioClip c;
    c.file = file;
    c.name = "Frozen";
    loadClipAudio (c);
    if (c.buffer == nullptr)
    {
        error = "Couldn't read the frozen audio.";
        return false;
    }
    ScopedEdit e (*this, "Freeze track");
    auto* t = findTrack (trackId);
    if (t == nullptr)
        return false;
    t->frozen = true;
    t->frozenAudio = std::move (c);
    t->needsAllNotesOff = true;
    return true;
}

void Engine::unfreeze (int trackId)
{
    ScopedEdit e (*this, "Unfreeze track");
    if (auto* t = findTrack (trackId))
    {
        t->frozen = false;
        t->needsAllNotesOff = true;
    }
}

// ============================================================================
//  Undo / redo
//  Each step is a snapshot of the song (tracks, clips, notes, patterns, mixer,
//  plugin slots, tempo). Plugin instances are shared, not copied, so undoing
//  "remove effect" brings back the very same plugin with all its settings.
// ============================================================================
Engine::Snapshot Engine::makeSnapshot (const juce::String& name)
{
    Snapshot s;
    s.name = name;
    s.bpm = bpm.load();
    s.key = songKey;
    s.looping = looping.load();
    s.loopStart = loopStart.load();
    s.loopEnd = loopEnd.load();
    s.masterVolumeDb = masterVolumeDb.load();
    s.selectedTrack = selectedTrackId.load();
    juce::ScopedLock sl (lock);
    for (auto& t : tracks)
    {
        TrackState ts;
        ts.id = t->id; ts.name = t->name; ts.type = t->type; ts.colour = t->colour;
        ts.volumeDb = t->volumeDb; ts.pan = t->pan; ts.mute = t->mute; ts.solo = t->solo;
        ts.monitor = t->monitor; ts.stereoInput = t->stereoInput; ts.inputChannel = t->inputChannel;
        ts.audioClips = t->audioClips; ts.midiClips = t->midiClips; ts.pattern = t->pattern;
        ts.instrument = t->instrument; ts.effects = t->effects;
        ts.duckSourceId = t->duckSourceId; ts.duckDepth = t->duckDepth; ts.duckReleaseMs = t->duckReleaseMs;
        ts.frozen = t->frozen; ts.frozenAudio = t->frozenAudio;
        s.tracks.push_back (std::move (ts));
    }
    return s;
}

void Engine::checkpoint (const juce::String& name)
{
    if (suppressUndo > 0)
        return;
    undoStack.push_back (makeSnapshot (name));
    if (undoStack.size() > maxUndoSteps)
        undoStack.erase (undoStack.begin());
    redoStack.clear();
    lastCoalesceKey.clear();
}

void Engine::checkpointCoalesced (const juce::String& key, const juce::String& name)
{
    const auto now = juce::Time::currentTimeMillis();
    if (key == lastCoalesceKey && now - lastCoalesceMs < 1500)
    {
        lastCoalesceMs = now;
        return;
    }
    checkpoint (name);
    lastCoalesceKey = key;
    lastCoalesceMs = now;
}

void Engine::clearHistory()
{
    undoStack.clear();
    redoStack.clear();
    lastCoalesceKey.clear();
}

bool Engine::undo()
{
    if (undoStack.empty() || recording)
        return false;
    auto target = std::move (undoStack.back());
    undoStack.pop_back();
    redoStack.push_back (makeSnapshot (target.name));
    restoreSnapshot (target);
    lastCoalesceKey.clear();
    return true;
}

bool Engine::redo()
{
    if (redoStack.empty() || recording)
        return false;
    auto target = std::move (redoStack.back());
    redoStack.pop_back();
    undoStack.push_back (makeSnapshot (target.name));
    restoreSnapshot (target);
    lastCoalesceKey.clear();
    return true;
}

void Engine::restoreSnapshot (const Snapshot& s)
{
    std::set<juce::AudioProcessor*> before, after;
    auto collect = [] (std::set<juce::AudioProcessor*>& set, const Track& t)
    {
        if (t.instrument.instance) set.insert (t.instrument.instance.get());
        for (auto& e : t.effects) if (e.instance) set.insert (e.instance.get());
    };

    std::vector<std::unique_ptr<Track>> removed;
    {
        juce::ScopedLock sl (lock);
        for (auto& t : tracks) collect (before, *t);

        std::vector<std::unique_ptr<Track>> rebuilt;
        for (auto& ts : s.tracks)
        {
            std::unique_ptr<Track> t;
            for (auto& cur : tracks)
                if (cur != nullptr && cur->id == ts.id) { t = std::move (cur); break; }
            if (t == nullptr)
            {
                t = std::make_unique<Track>();
                t->id = ts.id;
            }
            t->name = ts.name; t->type = ts.type; t->colour = ts.colour;
            t->volumeDb = ts.volumeDb; t->pan = ts.pan; t->mute = ts.mute; t->solo = ts.solo;
            t->monitor = ts.monitor; t->stereoInput = ts.stereoInput; t->inputChannel = ts.inputChannel;
            t->audioClips = ts.audioClips; t->midiClips = ts.midiClips; t->pattern = ts.pattern;
            t->instrument = ts.instrument; t->effects = ts.effects;
            t->duckSourceId = ts.duckSourceId; t->duckDepth = ts.duckDepth; t->duckReleaseMs = ts.duckReleaseMs;
            t->frozen = ts.frozen; t->frozenAudio = ts.frozenAudio;

            // Plugins coming back from the history may need preparing for the current sound card.
            auto prepareIfNew = [&] (PluginSlot& slot)
            {
                if (slot.instance != nullptr && before.count (slot.instance.get()) == 0)
                    preparePlugin (*slot.instance);
            };
            prepareIfNew (t->instrument);
            for (auto& e : t->effects) prepareIfNew (e);

            prepareTrack (*t);
            t->needsAllNotesOff = true;
            nextTrackId = juce::jmax (nextTrackId, ts.id + 1);
            collect (after, *t);
            rebuilt.push_back (std::move (t));
        }
        for (auto& cur : tracks)
            if (cur != nullptr)
                removed.push_back (std::move (cur));
        tracks = std::move (rebuilt);
    }

    bpm = s.bpm;
    songKey = s.key;
    looping = s.looping;
    loopStart = s.loopStart;
    loopEnd = s.loopEnd;
    masterVolumeDb = s.masterVolumeDb;
    selectedTrackId = findTrack (s.selectedTrack) != nullptr ? s.selectedTrack : (tracks.empty() ? 0 : tracks.front()->id);

    // Close windows of plugins that are no longer in the song (they stay alive in the history).
    for (auto* p : before)
        if (after.count (p) == 0 && onPluginWillBeDeleted)
            onPluginWillBeDeleted (p);
    removed.clear();
    dirty = true;
    sendChangeMessage();
}

// ============================================================================
//  Keys and pitch
// ============================================================================
keys::Guess Engine::guessKeyFromSong() const
{
    std::vector<std::array<double, 3>> notes;
    juce::ScopedLock sl (lock);
    for (auto& t : tracks)
    {
        if (t->type != TrackType::instrument) continue;
        const bool drumTrack = (t->pattern.enabled && t->pattern.mode == StepPattern::Mode::drums)
                            || t->instrument.description.name.containsIgnoreCase ("drum");
        if (drumTrack) continue;
        for (auto& c : t->midiClips)
            for (auto& n : c.notes)
                notes.push_back ({ (double) n.pitch, c.start + n.start, n.length });
        if (t->pattern.enabled && t->pattern.mode == StepPattern::Mode::notes)
            for (auto& slot : t->pattern.slots)
                for (int i = 0; i < t->pattern.laneLength; ++i)
                    if (slot.lane[i].on)
                        notes.push_back ({ (double) slot.lane[i].note, 0.0, 0.25 * juce::jmax (0.2f, slot.lane[i].gate) });
    }
    return keys::guessFromChroma (keys::chromaFromNotes (notes));
}

keys::Guess Engine::analyseClip (const AudioClip& c)
{
    auto src = c.original != nullptr ? c.original : c.buffer;
    if (src == nullptr || c.bufferRate <= 0) return {};
    return keys::analyseAudio (*src, c.bufferRate);
}

std::shared_ptr<juce::AudioBuffer<float>> Engine::makeShiftedAudio (const AudioClip& c, double rate, float semitones, float cents,
                                                                    std::function<bool (double)> progress, double timeRatio)
{
    auto src = c.original != nullptr ? c.original : c.buffer;
    if (src == nullptr) return {};
    if (timeRatio <= 0) timeRatio = c.timeRatio;
    if (std::abs (semitones) < 0.001f && std::abs (cents) < 0.05f && std::abs (timeRatio - 1.0) < 1.0e-6)
        return src;   // back to the original
    auto out = std::make_shared<juce::AudioBuffer<float>>();
    if (! pitchShiftBuffer (*src, *out, rate, semitones + cents / 100.0, std::move (progress), timeRatio))
        return {};
    return out;
}

TempoGuess Engine::analyseClipTempo (const AudioClip& c)
{
    auto src = c.original != nullptr ? c.original : c.buffer;
    if (src == nullptr || c.bufferRate <= 0) return {};
    return analyseTempo (*src, c.bufferRate);
}

double Engine::downbeatBeatPosition (const AudioClip& c) const
{
    // where the clip's first detected "1" lands on the timeline, in beats
    const double secondsIntoClip = c.downbeatSeconds * c.timeRatio - c.playOffsetSeconds();
    return c.start + secondsIntoClip * bpm.load() / 60.0;
}

bool Engine::alignClipToBar (int trackId, int clipIndex)
{
    auto* t = findTrack (trackId);
    if (t == nullptr || clipIndex < 0 || clipIndex >= (int) t->audioClips.size()) return false;
    auto& c = t->audioClips[(size_t) clipIndex];
    if (! c.tempoAnalysed || c.detectedBpm <= 0) return false;
    const double now = downbeatBeatPosition (c);
    const double target = std::round (now / 4.0) * 4.0;   // nearest bar line (4/4)
    double newStart = c.start + (target - now);
    if (newStart < 0) newStart += 4.0 * std::ceil (-newStart / 4.0);   // keep it on the timeline
    ScopedEdit edit (*this, "Line up clip with the bars");
    c.start = newStart;
    return true;
}

bool Engine::applyClipPitch (int trackId, int clipIndex, float semitones, float cents, std::shared_ptr<juce::AudioBuffer<float>> shifted,
                             double timeRatio)
{
    auto* t = findTrack (trackId);
    if (t == nullptr || clipIndex < 0 || clipIndex >= (int) t->audioClips.size() || shifted == nullptr)
        return false;
    ScopedEdit edit (*this, "Clip pitch");
    auto& c = t->audioClips[(size_t) clipIndex];
    if (c.original == nullptr) c.original = c.buffer;
    c.pitchSemitones = semitones;
    c.pitchCents = cents;
    if (timeRatio > 0)
    {
        // keep the clip's start where it is; the audio just plays faster or slower
        c.timeRatio = timeRatio;
    }
    c.buffer = shifted;
    if (c.buffer == c.original) c.original.reset();
    return true;
}

} // namespace carrageenan
