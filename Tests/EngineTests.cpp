// Headless engine test: builds a song from built-in instruments, renders it
// offline and runs a safe export, without a sound card or a window.
#include "Engine/Engine.h"
#include "Engine/Export.h"
#include "Engine/BuiltinPlugins.h"
#include "Engine/Mp3Writer.h"
#include "Engine/PitchDetector.h"
#include <cstdio>

using namespace carrageenan;

static int failures = 0;
static void check (bool ok, const char* what, double v)
{
    std::printf ("%s  %-60s %10.3f\n", ok ? "PASS" : "FAIL", what, v);
    if (! ok) ++failures;
}

static juce::PluginDescription builtin (const char* id)
{
    for (auto& b : builtinList()) if (b.id == id) return describeBuiltin (b);
    return {};
}

int main()
{
    juce::ScopedJuceInitialiser_GUI init;
    Engine e;
    e.newProject();
    e.bpm = 125.0;

    // Every built-in plugin can be created and processes audio
    for (auto& b : builtinList())
    {
        juce::String err;
        auto p = e.createPlugin (describeBuiltin (b), err);
        check (p != nullptr, ("create built-in: " + b.name).toRawUTF8(), 0);
    }

    // Drum track with an EBM pattern
    auto* drums = e.addTrack (TrackType::instrument, "Drums");
    juce::String err;
    check (e.setInstrument (drums->id, builtin ("drums"), err), "load Drum Machine", 0);
    for (int s = 0; s < 16; s += 4) drums->pattern.steps[0][s] = true;   // four on the floor
    drums->pattern.steps[1][4] = drums->pattern.steps[1][12] = true;      // snare 2 & 4
    drums->pattern.enabled = true;

    // Bass track with a MIDI clip + effects
    auto* bass = e.addTrack (TrackType::instrument, "Seq Bass");
    check (e.setInstrument (bass->id, builtin ("bass"), err), "load Seq Bass", 0);
    check (e.insertEffect (bass->id, -1, builtin ("distortion"), err), "insert Distortion", 0);
    check (e.insertEffect (bass->id, -1, builtin ("delay"), err), "insert Delay", 0);
    MidiClip clip; clip.start = 0; clip.length = 16;
    for (int i = 0; i < 64; ++i) clip.notes.push_back ({ i * 0.25, 0.2, (i % 8 == 6) ? 45 : 33, 0.9f });
    bass->midiClips.push_back (clip);
    bass->volumeDb = 6.0f; // deliberately too loud -> the export must still not clip
    const int bassId = bass->id, drumId = drums->id;   // undo rebuilds tracks, so later code uses ids, not pointers

    // Audio track with a generated WAV clip (tests import + resampling from 44.1k)
    auto wavFile = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("carrageenan-test-tone.wav");
    {
        juce::AudioBuffer<float> tone (2, 44100 * 2);
        for (int i = 0; i < tone.getNumSamples(); ++i)
            for (int ch = 0; ch < 2; ++ch) tone.setSample (ch, i, 0.9f * (float) std::sin (juce::MathConstants<double>::twoPi * 440.0 * i / 44100.0));
        std::unique_ptr<juce::OutputStream> os (wavFile.createOutputStream().release());
        juce::WavAudioFormat wav;
        auto w = wav.createWriterFor (os, juce::AudioFormatWriterOptions{}.withSampleRate (44100).withNumChannels (2).withBitsPerSample (24));
        w->writeFromAudioSampleBuffer (tone, 0, tone.getNumSamples());
    }
    auto* vox = e.addTrack (TrackType::audio, "Vocal");
    check (e.addAudioClipFromFile (*vox, wavFile, 4.0, true, err), "import 44.1 kHz WAV into a 48 kHz project", 0);
    check (std::abs (vox->audioClips[0].lengthSeconds() - 2.0) < 0.01, "imported clip is 2 s long", vox->audioClips[0].lengthSeconds());

    double end;
    { juce::ScopedLock sl (e.lock); end = e.songEndBeats(); }
    check (std::abs (end - 16.0) < 0.01, "song end = 4 bars", end);

    // Offline render
    juce::AudioBuffer<float> out;
    check (e.renderOffline (0, 16, 1.0, out, {}), "offline render", 0);
    check (out.getNumSamples() > (int) (48000 * 7.5), "render length ~8.7 s", out.getNumSamples() / 48000.0);
    const float peak = out.getMagnitude (0, out.getNumSamples());
    check (peak > 0.05f, "render is not silent", peak);
    // the tone starts at beat 4 = 1.92 s: energy between 2.0 and 3.8 s should be higher
    const float rmsBefore = out.getRMSLevel (0, 0, 48000);
    check (rmsBefore > 0.001f, "drums + bass playing in bar 1", rmsBefore);

    // Safe export to WAV
    ExportSettings s;
    s.format = ExportSettings::Format::wav24;
    s.file = e.projectFolder.getChildFile ("test-export.wav");
    auto report = exportSong (e, s, {});
    check (report.ok, "export WAV", 0);
    std::printf ("%s\n", report.message.toRawUTF8());
    {
        juce::AudioFormatManager fm; fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (s.file));
        check (r != nullptr, "exported file readable", 0);
        if (r)
        {
            juce::AudioBuffer<float> b ((int) r->numChannels, (int) r->lengthInSamples);
            r->read (&b, 0, (int) r->lengthInSamples, 0, true, true);
            const float pk = juce::Decibels::gainToDecibels (b.getMagnitude (0, b.getNumSamples()));
            check (pk <= -0.99f, "exported sample peak <= -1 dBFS", pk);
        }
    }

    // 8-bar beat version
    s.bars = 2; s.file = e.projectFolder.getChildFile ("test-2bar.wav");
    report = exportSong (e, s, {});
    {
        juce::AudioFormatManager fm; fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (s.file));
        const double secs = r ? r->lengthInSamples / r->sampleRate : 0;
        check (std::abs (secs - 2 * 4 * 60.0 / 125.0) < 0.01, "2-bar export is exactly 2 bars long", secs);
    }

    // MP3 (Windows only: uses the encoder built into Windows)
    if (mp3EncoderAvailable())
    {
        s.bars = 0; s.format = ExportSettings::Format::mp3_320; s.file = e.projectFolder.getChildFile ("test-export.mp3");
        report = exportSong (e, s, {});
        check (report.ok, "export MP3 320 kbps", 0);
        if (! report.ok) std::printf ("  %s\n", report.message.toRawUTF8());
        check (s.file.getSize() > 50000, "MP3 file has data (bytes)", (double) s.file.getSize());
        juce::AudioFormatManager fm; fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (s.file));
        check (r != nullptr && r->lengthInSamples > 44100 * 5, "MP3 decodes and is the right length", r ? r->lengthInSamples / r->sampleRate : 0.0);
    }
    else
        std::printf ("SKIP  MP3 export test (needs Windows)\n");

    // ---- Tuner input tap: feed the audio callback a low-E string on input 2 ----
    {
        e.tunerActive = true;
        e.tunerChannel = 1;
        const int block = 256;
        std::vector<float> in0 (block, 0.0f), in1 (block), out0 (block, 1.0f), out1 (block, 1.0f);
        const float* ins[2] { in0.data(), in1.data() };
        float* outs[2] { out0.data(), out1.data() };
        carrageenan::PitchDetector det;
        det.setSampleRate (48000.0);
        std::vector<float> got;
        for (int b = 0; b < 40; ++b)
        {
            for (int i = 0; i < block; ++i)
                in1[(size_t) i] = 0.3f * (float) std::sin (juce::MathConstants<double>::twoPi * 82.41 * (b * block + i) / 48000.0);
            e.audioDeviceIOCallbackWithContext (ins, 2, outs, 2, block, {});
            std::vector<float> chunk (8192);
            const int n = e.readTunerInput (chunk.data(), (int) chunk.size());
            got.insert (got.end(), chunk.begin(), chunk.begin() + n);
        }
        check ((int) got.size() == 40 * block, "tuner receives the input channel", (double) got.size());
        auto r = det.analyse (got.data() + got.size() - (size_t) det.windowSize());
        check (r.found && std::abs (1200.0 * std::log2 (r.frequency / 82.41)) < 1.0, "tuner reads low E from the input", r.frequency);
        check (out0[10] == 0.0f && out1[10] == 0.0f, "speakers muted while tuning", out0[10]);
        e.tunerActive = false;
    }

    // ---- Undo / redo -------------------------------------------------------
    {
        e.clearHistory();
        auto* bt = e.findTrack (bassId);
        { Engine::ScopedEdit ed (e, "Move clip"); bt->midiClips[0].start = 8.0; }
        { Engine::ScopedEdit ed (e, {}, false); bt->midiClips[0].start = 12.0; }   // same drag: no new step
        check (e.canUndo() && e.nextUndoName() == "Move clip", "one undo step for a whole drag", 0);
        check (e.undo(), "undo move clip", 0);
        bt = e.findTrack (bassId);
        check (bt != nullptr && std::abs (bt->midiClips[0].start) < 0.001, "clip back at bar 1", bt ? bt->midiClips[0].start : -1);
        check (e.redo(), "redo", 0);
        bt = e.findTrack (bassId);
        check (std::abs (bt->midiClips[0].start - 12.0) < 0.001, "redo puts it back where it was dragged", bt->midiClips[0].start);
        e.undo();

        // removing an effect and undoing brings back the very same plugin (settings included)
        auto* delayBefore = e.findTrack (bassId)->effects[1].instance.get();
        e.removeEffect (bassId, 1);
        check (e.findTrack (bassId)->effects.size() == 1, "effect removed", 0);
        e.undo();
        check (e.findTrack (bassId)->effects.size() == 2 && e.findTrack (bassId)->effects[1].instance.get() == delayBefore,
               "undo remove effect restores the same plugin instance", 0);

        // deleting a whole track
        const int drumsId = drumId;
        auto* drumInst = e.findTrack (drumsId)->instrument.instance.get();
        e.removeTrack (drumsId);
        check (e.findTrack (drumsId) == nullptr && e.tracks.size() == 2, "track deleted", (double) e.tracks.size());
        e.undo();
        auto* dt = e.findTrack (drumsId);
        check (dt != nullptr && e.indexOfTrack (drumsId) == 0 && dt->instrument.instance.get() == drumInst && dt->pattern.steps[1][12],
               "undo delete track restores it in place with its instrument and pattern", 0);

        // steps, notes and tempo
        { Engine::ScopedEdit ed (e, "Steps"); dt->pattern.steps[2][3] = true; }
        { Engine::ScopedEdit ed (e, "Add note"); e.findTrack (bassId)->midiClips[0].notes.push_back ({ 1.0, 0.5, 40, 0.8f }); }
        e.checkpointCoalesced ("bpm", "Tempo"); e.bpm = 130.0;
        e.checkpointCoalesced ("bpm", "Tempo"); e.bpm = 140.0;   // same slider move
        e.undo();
        check (std::abs (e.bpm.load() - 125.0) < 0.01, "undo tempo (one step for the slider move)", e.bpm.load());
        e.undo();
        check (e.findTrack (bassId)->midiClips[0].notes.size() == 64, "undo add note", (double) e.findTrack (bassId)->midiClips[0].notes.size());
        e.undo();
        check (! e.findTrack (drumsId)->pattern.steps[2][3], "undo step toggle", 0);

        // a new edit clears redo
        e.redo();
        { Engine::ScopedEdit ed (e, "Mute"); e.findTrack (drumsId)->mute = true; }
        check (! e.canRedo(), "new edit clears redo", 0);
        e.undo();

        // the song still renders after all that
        juce::AudioBuffer<float> again;
        e.renderOffline (0, 4, 0, again, {});
        check (again.getMagnitude (0, again.getNumSamples()) > 0.05f, "song still plays after undo/redo", again.getMagnitude (0, again.getNumSamples()));
        { Engine::ScopedEdit ed (e, "Unmute"); e.findTrack (drumsId)->mute = false; }
    }

    // ---- Sidechain ducking ------------------------------------------------
    {
        auto* d = e.findTrack (drumId);
        auto* b = e.findTrack (bassId);
        auto rmsOfOnly = [&] (int id, double fromBeat, double toBeat)
        {
            juce::AudioBuffer<float> buf;
            e.renderOffline (fromBeat, toBeat, 0.0, buf, {}, id, false);
            return buf;
        };
        // bass level right on a kick vs. halfway between kicks
        auto levelAround = [&] (const juce::AudioBuffer<float>& buf, double beatOffset)
        {
            const int start = (int) (beatOffset * 60.0 / e.bpm.load() * 48000.0);
            return buf.getRMSLevel (0, start, 1200);   // 25 ms
        };
        b->duckSourceId = 0;
        auto plain = rmsOfOnly (bassId, 4.0, 8.0);
        { Engine::ScopedEdit ed (e, "Sidechain"); b->duckSourceId = d->id; b->duckDepth = 0.75f; b->duckReleaseMs = 150.0f; }
        auto ducked = rmsOfOnly (bassId, 4.0, 8.0);
        const double onKickPlain = levelAround (plain, 1.0 + 0.01), onKickDucked = levelAround (ducked, 1.0 + 0.01);
        const double betweenPlain = levelAround (plain, 1.45), betweenDucked = levelAround (ducked, 1.45);
        check (onKickDucked < onKickPlain * 0.5, "bass dips on each kick (ratio)", onKickDucked / juce::jmax (1.0e-9, onKickPlain));
        check (betweenDucked > betweenPlain * 0.6, "and swells back between kicks (ratio)", betweenDucked / juce::jmax (1.0e-9, betweenPlain));
        { Engine::ScopedEdit ed (e, "Mute"); d->mute = true; }
        auto ghost = rmsOfOnly (0, 4.0, 8.0);   // full mix with the drums muted
        juce::ignoreUnused (ghost);
        auto ghostBass = rmsOfOnly (bassId, 4.0, 8.0);
        check (levelAround (ghostBass, 1.01) < onKickPlain * 0.5, "muted 'ghost kick' still pumps the bass", 0);
        { Engine::ScopedEdit ed (e, "Unmute"); d->mute = false; }
        e.undo(); e.undo(); e.undo();
        check (e.findTrack (bassId)->duckSourceId == 0, "sidechain is undoable", 0);
        { Engine::ScopedEdit ed (e, "Sidechain"); e.findTrack (bassId)->duckSourceId = drumId; }   // keep it for the save test
    }

    // ---- Freeze ------------------------------------------------------------
    {
        juce::AudioBuffer<float> live, frozenMix;
        e.renderOffline (0, 16, 1.0, live, {});
        juce::File f;
        juce::String ferr;
        check (e.renderFreezeFile (bassId, f, ferr, {}), "render freeze file", 0);
        if (ferr.isNotEmpty()) std::printf ("  %s\n", ferr.toRawUTF8());
        check (e.applyFreeze (bassId, f, ferr), "freeze bass track", 0);
        auto* b = e.findTrack (bassId);
        check (b->frozen && b->frozenAudio.buffer != nullptr, "bass is frozen", 0);
        e.renderOffline (0, 16, 1.0, frozenMix, {});
        double maxDiff = 0;
        const int len = juce::jmin (live.getNumSamples(), frozenMix.getNumSamples());
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < len; ++i)
                maxDiff = juce::jmax (maxDiff, (double) std::abs (live.getSample (ch, i) - frozenMix.getSample (ch, i)));
        check (maxDiff < 1.0e-3, "frozen song sounds the same as live (max sample difference)", maxDiff);
        // plugins really are skipped: break the instrument and it must not matter
        b->instrument.bypassed = true;
        juce::AudioBuffer<float> again;
        e.renderOffline (0, 4, 0.0, again, {});
        check (again.getRMSLevel (0, 0, again.getNumSamples()) > 0.01f, "frozen track plays without running its plugins", 0);
        b->instrument.bypassed = false;
        e.undo();
        check (! e.findTrack (bassId)->frozen, "freeze is undoable", 0);
        e.redo();
        check (e.findTrack (bassId)->frozen, "and redoable", 0);
    }

    // ---- Stems ------------------------------------------------------------
    {
        ExportSettings st;
        st.file = e.projectFolder.getChildFile ("Stems");
        st.tailSeconds = 1.0;
        auto rep = exportStems (e, st, {});
        check (rep.ok, "export stems", 0);
        auto files = st.file.findChildFiles (juce::File::findFiles, false, "*.wav");
        check (files.size() == 3, "one stem per track", (double) files.size());
        // the stems add back up to the mix
        juce::AudioFormatManager fm; fm.registerBasicFormats();
        juce::AudioBuffer<float> sum;
        for (auto& f : files)
        {
            std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (f));
            juce::AudioBuffer<float> b ((int) r->numChannels, (int) r->lengthInSamples);
            r->read (&b, 0, (int) r->lengthInSamples, 0, true, true);
            if (sum.getNumSamples() == 0) { sum.setSize (2, b.getNumSamples()); sum.clear(); }
            check (b.getNumSamples() == sum.getNumSamples(), ("stem is the same length: " + f.getFileName()).toRawUTF8(), b.getNumSamples());
            for (int ch = 0; ch < 2; ++ch) sum.addFrom (ch, 0, b, ch, 0, juce::jmin (b.getNumSamples(), sum.getNumSamples()));
        }
        juce::AudioBuffer<float> mix;
        e.renderOffline (0, 16, 1.0, mix, {});
        double maxDiff = 0;
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < juce::jmin (mix.getNumSamples(), sum.getNumSamples()); ++i)
                maxDiff = juce::jmax (maxDiff, (double) std::abs (mix.getSample (ch, i) - sum.getSample (ch, i)));
        check (maxDiff < 1.0e-3, "stems sum back to the mix (max difference)", maxDiff);
        std::printf ("%s\n", rep.message.toRawUTF8());
    }

    // Save, then load back
    auto songFile = e.projectFolder.getChildFile ("roundtrip.carrageenan");
    check (e.saveProject (songFile), "save project", 0);
    check (e.saveNewVersion(), "save new version", 0);
    check (e.projectFile.getFileName() == "roundtrip v2.carrageenan", "version file name", 0);
    Engine e2;
    check (e2.loadProject (songFile, err), "load project", 0);
    if (err.isNotEmpty()) std::printf ("  load message: %s\n", err.toRawUTF8());
    check (e2.tracks.size() == 3, "3 tracks restored", (double) e2.tracks.size());
    if (e2.tracks.size() == 3)
    {
        check (e2.tracks[0]->pattern.steps[1][12], "step pattern restored", 0);
        check (e2.tracks[1]->midiClips.size() == 1 && e2.tracks[1]->midiClips[0].notes.size() == 64, "MIDI notes restored", 0);
        check (e2.tracks[1]->effects.size() == 2 && e2.tracks[1]->effects[1].instance != nullptr, "effects re-created", 0);
        check (e2.tracks[2]->audioClips.size() == 1 && e2.tracks[2]->audioClips[0].buffer != nullptr, "audio clip reloaded", 0);
        check (std::abs (e2.bpm.load() - 125.0) < 0.01, "tempo restored", e2.bpm.load());
        check (e2.tracks[1]->duckSourceId == e2.tracks[0]->id, "sidechain restored (points at the drums)", 0);
        check (e2.tracks[1]->frozen && e2.tracks[1]->frozenAudio.buffer != nullptr, "frozen track restored with its audio", 0);
    }

   #if JUCE_PLUGINHOST_VST && defined (CARRAGEENAN_TEST_VST2_DIR)
    // VST2: scan a folder, load a real VST2 instrument, play it, save and reload its settings
    {
        Engine ev;
        ev.newProject();
        check (ev.vst2Available(), "VST2 hosting is built in", 0);
        auto* fmt = ev.findFormat ("VST");
        juce::KnownPluginList found;
        if (fmt != nullptr)
        {
            juce::PluginDirectoryScanner scanner (found, *fmt, juce::FileSearchPath (CARRAGEENAN_TEST_VST2_DIR), true, {}, false);
            juce::String name;
            while (scanner.scanNextFile (true, name)) {}
            for (auto& f : scanner.getFailedFiles()) std::printf ("  scan failed: %s\n", f.toRawUTF8());
        }
        const auto types = found.getTypes();
        check (types.size() == 1, "scan finds the test VST2 plugin", (double) types.size());
        if (types.size() == 1)
        {
            const auto desc = types[0];
            std::printf ("  found: %s by %s (%s)\n", desc.name.toRawUTF8(), desc.manufacturerName.toRawUTF8(), desc.pluginFormatName.toRawUTF8());
            check (desc.isInstrument && desc.pluginFormatName == "VST", "it is listed as a VST2 instrument", 0);
            auto* t = ev.addTrack (TrackType::instrument, "VST2 synth");
            juce::String verr;
            check (ev.setInstrument (t->id, desc, verr), "load the VST2 instrument on a track", 0);
            if (verr.isNotEmpty()) std::printf ("  load message: %s\n", verr.toRawUTF8());
            MidiClip mc; mc.start = 0; mc.length = 4;
            mc.notes.push_back ({ 0.0, 3.0, 57, 1.0f });
            t->midiClips.push_back (mc);
            juce::AudioBuffer<float> vout;
            check (ev.renderOffline (0, 4, 0.5, vout, {}), "render a song using the VST2", 0);
            const float rms = vout.getNumSamples() > 0 ? vout.getRMSLevel (0, 0, vout.getNumSamples() / 2) : 0.0f;
            check (rms > 0.05f, "the VST2 plays notes (level)", rms);

            if (t->instrument.instance != nullptr && ! t->instrument.instance->getParameters().isEmpty())
                t->instrument.instance->getParameters()[0]->setValueNotifyingHost (0.25f);
            auto vsong = ev.projectFolder.getChildFile ("vst2.carrageenan");
            check (ev.saveProject (vsong), "save a song with a VST2", 0);
            Engine ev2;
            check (ev2.loadProject (vsong, verr), "load it back", 0);
            float restored = -1.0f;
            if (ev2.tracks.size() == 1 && ev2.tracks[0]->instrument.instance != nullptr
                && ! ev2.tracks[0]->instrument.instance->getParameters().isEmpty())
                restored = ev2.tracks[0]->instrument.instance->getParameters()[0]->getValue();
            check (std::abs (restored - 0.25f) < 0.01f, "VST2 settings restored (Level)", restored);
            ev2.projectFolder.deleteRecursively();
        }
        ev.projectFolder.deleteRecursively();
    }
   #endif

    e.projectFolder.deleteRecursively();
    wavFile.deleteFile();
    std::printf ("\n%s (%d failure%s)\n", failures == 0 ? "ALL PASSED" : "SOME FAILED", failures, failures == 1 ? "" : "s");
    return failures == 0 ? 0 : 1;
}
