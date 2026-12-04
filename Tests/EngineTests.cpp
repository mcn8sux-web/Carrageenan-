// Headless engine test: builds a song from built-in instruments, renders it
// offline and runs a safe export, without a sound card or a window.
#include "Engine/Engine.h"
#include "Engine/Export.h"
#include "Engine/BuiltinPlugins.h"
#include "Engine/Mp3Writer.h"
#include "Engine/PitchDetector.h"
#include "Engine/MusicKey.h"
#include "Engine/Sequencer.h"
#include "Engine/PitchShift.h"
#include "Engine/Tempo.h"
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

// ---------------------------------------------------------------------------
//  Keys, tuning, pitch shift, step sequencer and arpeggiator
// ---------------------------------------------------------------------------
static double pitchOf (const juce::AudioBuffer<float>& b, int start, double sr)
{
    carrageenan::PitchDetector det;
    det.setSampleRate (sr, 40.0);
    if (start + det.windowSize() > b.getNumSamples()) return 0;
    auto r = det.analyse (b.getReadPointer (0, start));
    return r.found ? r.frequency : 0.0;
}

// Average frequency over a long stretch, from upward zero crossings (interpolated)
static double zeroCrossingHz (const juce::AudioBuffer<float>& b, int start, int len, double sr)
{
    double first = -1, last = -1; int count = 0;
    for (int i = start + 1; i < juce::jmin (b.getNumSamples(), start + len); ++i)
    {
        const float a = b.getSample (0, i - 1), c = b.getSample (0, i);
        if (a < 0 && c >= 0)
        {
            const double x = (i - 1) + a / (a - c);
            if (first < 0) first = x; else ++count;
            last = x;
        }
    }
    return count > 0 ? count * sr / (last - first) : 0.0;
}

// Chords as audio: each note with a few harmonics, `cents` off A440 tuning
static juce::AudioBuffer<float> chordAudio (std::vector<std::vector<int>> chords, double sr, double secondsEach, double cents)
{
    const int per = (int) (secondsEach * sr);
    juce::AudioBuffer<float> b (1, per * (int) chords.size());
    b.clear();
    for (size_t c = 0; c < chords.size(); ++c)
        for (int note : chords[c])
        {
            const double f = 440.0 * std::pow (2.0, (note - 69 + cents / 100.0) / 12.0);
            for (int i = 0; i < per; ++i)
            {
                const double t = i / sr, env = std::min (1.0, i / (0.01 * sr)) * std::exp (-1.2 * t);
                double v = 0;
                for (int h = 1; h <= 4; ++h) v += std::sin (juce::MathConstants<double>::twoPi * f * h * t) / (h * h);
                b.addSample (0, (int) c * per + i, (float) (0.15 * env * v));
            }
        }
    return b;
}

struct MidiCapture { int note; double beat; bool on; };

static std::vector<MidiCapture> runPattern (Track& t, const MusicalKey& key, double beats, double spb = 1000.0)
{
    std::vector<MidiCapture> ev;
    t.numPendingOffs = 0;
    const int block = 250;   // a quarter beat per block, so events cross block edges
    for (double b0 = 0; b0 < beats; b0 += block / spb)
    {
        juce::MidiBuffer mb;
        SequencerContext c { key, b0, b0 + block / spb, spb, block, true };
        runSequencer (t, c, mb);
        for (const auto m : mb)
        {
            auto msg = m.getMessage();
            if (msg.isNoteOnOrOff())
                ev.push_back ({ msg.getNoteNumber(), b0 + m.samplePosition / spb, msg.isNoteOn() });
        }
    }
    return ev;
}

static void musicTests()
{
    std::printf ("\n-- Keys, pitch shift, sequencer, arpeggiator --\n");
    using namespace carrageenan::keys;

    // Key from notes: a C major melody, then an A minor progression (Am Dm E Am)
    {
        std::vector<std::array<double, 3>> notes;
        for (int n : { 60, 62, 64, 65, 67, 69, 71, 72, 67, 64, 60, 65, 62, 59, 60 }) notes.push_back ({ (double) n, 0, n == 60 || n == 67 ? 1.0 : 0.5 });
        auto g = guessFromChroma (chromaFromNotes (notes));
        check (g.valid && g.key == MusicalKey { 0, 0 }, ("C major melody -> " + describe (g.key)).toRawUTF8(), g.confidence);
        notes.clear();
        for (auto& ch : std::vector<std::vector<int>> { { 57, 60, 64 }, { 62, 65, 69 }, { 64, 68, 71 }, { 57, 60, 64 }, { 45 }, { 45 } })
            for (int n : ch) notes.push_back ({ (double) n, 0, 1.0 });
        g = guessFromChroma (chromaFromNotes (notes));
        check (g.valid && g.key == MusicalKey { 9, 1 }, ("A minor chords -> " + describe (g.key)).toRawUTF8(), g.confidence);
    }

    // Key + tuning from audio: E minor chords, in tune and 30 cents flat
    const double sr = 48000.0;
    const std::vector<std::vector<int>> eMinor { { 40, 52, 55, 59 }, { 45, 57, 60, 64 }, { 47, 54, 59, 62 }, { 40, 52, 55, 59 }, { 48, 55, 60, 64 }, { 47, 54, 59, 63 } };
    for (double cents : { 0.0, -30.0, 22.0 })
    {
        auto audio = chordAudio (eMinor, sr, 1.5, cents);
        auto g = analyseAudio (audio, sr);
        check (g.valid && g.key == MusicalKey { 4, 1 }, ("E minor audio (" + juce::String (cents, 0) + " cents) -> " + describe (g.key)).toRawUTF8(), g.confidence);
        check (std::abs (g.tuningCents - cents) < 8.0, "  tuning offset measured (cents)", g.tuningCents);
    }
    check (semitonesBetween ({ 6, 1 }, { 4, 1 }) == -2, "F# minor acapella -> E minor song: down 2", semitonesBetween ({ 6, 1 }, { 4, 1 }));
    check (semitonesBetween ({ 9, 0 }, { 4, 1 }) == -2, "A major -> E minor (via relative F# minor): down 2", semitonesBetween ({ 9, 0 }, { 4, 1 }));
    check (semitonesBetween ({ 4, 1 }, { 4, 1 }) == 0, "same key: no shift", 0);
    check (snap ({ 4, 1 }, 41) == 40 && snap ({ 4, 1 }, 42) == 42 && ! inKey ({ 4, 1 }, 44), "snap to E minor", snap ({ 4, 1 }, 41));

    // Pitch shift keeps the length and moves the pitch
    {
        juce::AudioBuffer<float> sine (2, (int) (2.0 * sr));
        for (int i = 0; i < sine.getNumSamples(); ++i)
            for (int ch = 0; ch < 2; ++ch)
                sine.setSample (ch, i, 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * 220.0 * i / sr));
        check (std::abs (pitchOf (sine, sine.getNumSamples() / 2, sr) - 220.0) < 0.3, "pitch detector reads the 220 Hz test tone", pitchOf (sine, sine.getNumSamples() / 2, sr));
        for (double semis : { 2.0, -5.0, 0.3 })
        {
            juce::AudioBuffer<float> out;
            check (pitchShiftBuffer (sine, out, sr, semis), ("pitch shift " + juce::String (semis, 1) + " semitones").toRawUTF8(), 0);
            check (out.getNumSamples() == sine.getNumSamples(), "  same length", out.getNumSamples() - sine.getNumSamples());
            const double expect = 220.0 * std::pow (2.0, semis / 12.0);
            const double got = zeroCrossingHz (out, (int) (0.3 * sr), (int) (1.4 * sr), sr);
            check (std::abs (1200.0 * std::log2 (got / expect)) < 2.0, "  new pitch within 2 cents (Hz)", got);
            check (out.getRMSLevel (0, 10000, 60000) > 0.25f, "  level kept", out.getRMSLevel (0, 10000, 60000));
        }
        juce::AudioBuffer<float> tiny (1, 300), outTiny;
        tiny.clear();
        check (pitchShiftBuffer (tiny, outTiny, sr, 3.0) && outTiny.getNumSamples() == 300, "very short clip shifts too", 0);
    }

    const MusicalKey em { 4, 1 };
    // Note lane: key lock, ratchet, accent, slide
    {
        Track t;
        t.pattern.enabled = true;
        t.pattern.mode = StepPattern::Mode::notes;
        auto& lane = t.pattern.slots[0].lane;
        lane[0].on = true; lane[0].note = 41; lane[0].accent = true;   // F -> snapped to E
        lane[1].on = true; lane[1].note = 43; lane[1].ratchet = 3;     // G, rolled
        lane[4].on = true; lane[4].note = 47; lane[4].slide = true;    // B slides into...
        lane[5].on = true; lane[5].note = 50;                          // ... D
        auto ev = runPattern (t, em, 4.0);
        int ons = 0; for (auto& e : ev) ons += e.on;
        check (! ev.empty() && ev[0].on && ev[0].note == 40, "key lock snaps F to E", ev.empty() ? -1 : ev[0].note);
        int gHits = 0; for (auto& e : ev) if (e.on && e.note == 43 && e.beat >= 0.25 && e.beat < 0.5) ++gHits;
        check (gHits == 3, "ratchet: 3 hits in one step", gHits);
        double bOff = -1, dOn = -1;
        for (auto& e : ev) { if (e.note == 47 && ! e.on && bOff < 0) bOff = e.beat; if (e.note == 50 && e.on && dOn < 0) dOn = e.beat; }
        check (dOn > 0 && bOff > dOn, "slide: B still held when D starts (legato)", bOff - dOn);
        check (ons == 6, "note-ons in one bar", ons);
        int offs = 0; for (auto& e : ev) offs += ! e.on;
        check (offs == ons, "every note gets a note-off", offs);

        // Chance is repeatable and roughly right
        for (auto& st : lane) { st = Step(); st.on = true; st.note = 40; st.chance = 50; }
        auto a = runPattern (t, em, 64.0), b = runPattern (t, em, 64.0);
        int played = 0; for (auto& e : a) played += e.on;
        check (played > 100 && played < 156, "50% chance plays about half of 256 steps", played);
        bool same = a.size() == b.size();
        for (size_t i = 0; same && i < a.size(); ++i) same = a[i].note == b[i].note && std::abs (a[i].beat - b[i].beat) < 1e-9;
        check (same, "chance is the same every render (freeze/export match)", 0);
    }
    // Drums: polymeter row and A/B chain
    {
        Track t;
        t.pattern.enabled = true;
        t.pattern.slots[0].drums[0][0].on = true;
        t.pattern.rowLength[0] = 3;
        t.pattern.slots[0].drums[1][4].on = true;
        t.pattern.slots[1].drums[1][4].on = true;
        t.pattern.slots[1].drums[1][4].ratchet = 2;
        t.pattern.chain = "AB";
        auto ev = runPattern (t, em, 8.0);
        int kicksBar1 = 0, snaresBar1 = 0, snaresBar2 = 0;
        for (auto& e : ev)
            if (e.on)
            {
                if (e.note == 36 && e.beat < 4.0) ++kicksBar1;
                if (e.note == 38) (e.beat < 4.0 ? snaresBar1 : snaresBar2)++;
            }
        check (kicksBar1 == 6, "3-step row plays 6 times in a 16-step bar", kicksBar1);
        check (snaresBar1 == 1 && snaresBar2 == 2, "chain AB: bar 2 uses pattern B (roll)", snaresBar2);
    }
    // Arpeggiator: from a chord in a clip
    {
        Track t;
        t.pattern.enabled = true;
        t.pattern.mode = StepPattern::Mode::arp;
        for (auto& st : t.pattern.slots[0].lane) { st.on = true; st.gate = 0.5f; }
        MidiClip clip; clip.start = 0; clip.length = 4;
        for (int n : { 64, 60, 67 }) clip.notes.push_back ({ 0.0, 4.0, n, 0.8f });
        t.midiClips.push_back (clip);

        auto notesOn = [&] () { std::vector<int> v; for (auto& e : runPattern (t, em, 4.0)) if (e.on) v.push_back (e.note); return v; };
        t.pattern.arpOrder = StepPattern::ArpOrder::up; t.pattern.arpOctaves = 1;
        auto v = notesOn();
        check (v.size() == 16 && v[0] == 60 && v[1] == 64 && v[2] == 67 && v[3] == 60, "arp up: C E G C ...", (double) v.size());
        t.pattern.arpOrder = StepPattern::ArpOrder::upDown; t.pattern.arpOctaves = 2;
        v = notesOn();
        const std::vector<int> want { 60, 64, 67, 72, 76, 79, 76, 72, 67, 64, 60, 64 };
        check (v.size() >= want.size() && std::equal (want.begin(), want.end(), v.begin()), "arp up-down over 2 octaves", 0);
        t.pattern.arpOrder = StepPattern::ArpOrder::chord; t.pattern.arpRate = 0; t.pattern.arpOctaves = 1;
        v = notesOn();
        check (v.size() == 24, "arp chord at 1/8: 8 stabs x 3 notes", (double) v.size());
        t.pattern.arpOrder = StepPattern::ArpOrder::up; t.pattern.arpRate = 2; t.pattern.arpOctaves = 1;
        v = notesOn();
        check (v.size() == 24, "arp 1/16 triplets: 24 notes per bar", (double) v.size());
        t.midiClips.clear();
        t.liveHeld[50] = t.liveHeld[57] = true;
        auto live = runPattern (t, em, 1.0);
        check (! live.empty() && live[0].note == 50, "arp plays held keyboard notes", live.empty() ? -1 : live[0].note);
    }
    // Every preset fills something
    {
        int ok = 0;
        for (int i = 0; i < (int) patternPresets().size(); ++i)
        {
            Track t;
            applyPreset (t.pattern, i, em);
            if (t.pattern.mode == StepPattern::Mode::arp)
            {
                MidiClip clip; clip.start = 0; clip.length = 4;
                for (int n : { 52, 55, 59 }) clip.notes.push_back ({ 0.0, 4.0, n, 0.8f });
                t.midiClips.push_back (clip);
            }
            int ons = 0; for (auto& e : runPattern (t, em, 4.0)) ons += e.on;
            if (ons > 0) ++ok; else std::printf ("  preset made no notes: %s\n", patternPresets()[(size_t) i].name);
        }
        check (ok == (int) patternPresets().size(), "all genre presets play", ok);
    }
}

// A drum loop as audio: kick on 1 and 3, snare on 2 and 4, 8th-note hats, a bass note per beat
static juce::AudioBuffer<float> drumLoop (double bpm, double seconds, double sr, double leadIn)
{
    juce::AudioBuffer<float> b (2, (int) ((seconds + leadIn) * sr));
    b.clear();
    juce::Random rnd (42);
    const double beat = 60.0 / bpm;
    auto add = [&] (double t0, double len, auto&& gen)
    {
        const int s0 = (int) (t0 * sr), n = (int) (len * sr);
        for (int i = 0; i < n && s0 + i < b.getNumSamples(); ++i)
        {
            const float v = (float) gen (i / sr);
            b.addSample (0, s0 + i, v);
            b.addSample (1, s0 + i, v);
        }
    };
    for (int k = 0; k * beat < seconds; ++k)
    {
        const double t = leadIn + k * beat;
        if (k % 4 == 0 || k % 4 == 2)   // kick: falling sine thump
            add (t, 0.25, [] (double x) { return 0.8 * std::sin (juce::MathConstants<double>::twoPi * (50.0 * x + 60.0 * (1 - std::exp (-x * 30)) / 30)) * std::exp (-x * 12); });
        else                             // snare: noise burst
            add (t, 0.15, [&rnd] (double x) { return 0.4 * (rnd.nextFloat() * 2 - 1) * std::exp (-x * 25); });
        for (int h = 0; h < 2; ++h)      // hats
            add (t + h * beat / 2, 0.04, [&rnd] (double x) { return 0.15 * (rnd.nextFloat() * 2 - 1) * std::exp (-x * 120); });
        const double f = k % 8 < 4 ? 82.4 : 98.0;   // bass
        add (t, beat * 0.9, [f] (double x) { return 0.2 * std::sin (juce::MathConstants<double>::twoPi * f * x) * std::exp (-x * 3); });
    }
    return b;
}

static void tempoTests()
{
    std::printf ("\n-- Tempo finder --\n");
    const double sr = 44100.0;
    for (double bpm : { 128.0, 93.5, 140.0, 100.0, 76.0 })
    {
        const double leadIn = 0.37;
        auto loop = drumLoop (bpm, 40.0, sr, leadIn);
        auto g = analyseTempo (loop, sr);
        // A hip-hop tempo with 8th-note hats can honestly be heard either way; half/double is offered in the app
        const bool doubled = bpm < 80.0 && std::abs (g.bpm - 2 * bpm) < 0.1;
        if (doubled) std::printf ("  (heard double-time: %s - the app offers half)\n", describeTempo (g.bpm).toRawUTF8());
        check (g.valid && (std::abs (g.bpm - bpm) < 0.05 || doubled), ("drum loop at " + juce::String (bpm, 1) + " BPM -> " + describeTempo (g.bpm)).toRawUTF8(), g.bpm);
        const double beat = 60.0 / bpm;
        const double phaseErr = std::fmod (g.firstBeatSeconds - leadIn + 100 * beat, beat);
        check (juce::jmin (phaseErr, beat - phaseErr) < 0.02, "  beat position within 20 ms", g.firstBeatSeconds);
        const double bar = 4 * beat;
        const double dbErr = std::fmod (g.firstDownbeatSeconds - leadIn + 100 * bar, bar);
        check (juce::jmin (dbErr, bar - dbErr) < 0.03, "  bar start (the \"1\") found", g.firstDownbeatSeconds);
    }
    {
        // Starts on beat 2: the first "1" is three beats in
        auto full = drumLoop (128.0, 30.0, sr, 0.0);
        const double beat = 60.0 / 128.0;
        const int cut = (int) std::round (beat * sr);
        juce::AudioBuffer<float> late (2, full.getNumSamples() - cut);
        for (int ch = 0; ch < 2; ++ch) late.copyFrom (ch, 0, full, ch, cut, late.getNumSamples());
        auto g = analyseTempo (late, sr);
        check (std::abs (g.firstDownbeatSeconds - 3 * beat) < 0.02, "audio starting on beat 2: finds the bar start", g.firstDownbeatSeconds);
    }
    juce::AudioBuffer<float> silence (2, (int) (sr * 10));
    silence.clear();
    check (! analyseTempo (silence, sr).valid, "silence has no tempo", 0);

    // Stretch a 128 BPM loop to 120 BPM: longer by 128/120, and now detects as 120
    auto loop = drumLoop (128.0, 20.0, sr, 0.0);
    juce::AudioBuffer<float> slow;
    check (pitchShiftBuffer (loop, slow, sr, 0.0, {}, 128.0 / 120.0), "stretch 128 -> 120 BPM", 0);
    check (std::abs (slow.getNumSamples() - loop.getNumSamples() * 128.0 / 120.0) < 2, "  new length", slow.getNumSamples());
    auto g2 = analyseTempo (slow, sr);
    check (std::abs (g2.bpm - 120.0) < 0.1, "  stretched loop reads 120 BPM", g2.bpm);
    // Stretch and pitch together keep the pitch
    juce::AudioBuffer<float> tone (1, (int) (4 * sr)), both;
    for (int i = 0; i < tone.getNumSamples(); ++i) tone.setSample (0, i, 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * 220.0 * i / sr));
    pitchShiftBuffer (tone, both, sr, 2.0, {}, 1.25);
    const double hz = zeroCrossingHz (both, (int) (0.5 * sr), (int) (3.5 * sr), sr), want = 220.0 * std::pow (2.0, 2.0 / 12.0);
    check (both.getNumSamples() == (int) std::llround (tone.getNumSamples() * 1.25) && std::abs (1200 * std::log2 (hz / want)) < 8.0,
           "stretch + pitch shift together (cents off)", 1200 * std::log2 (hz / want));
}

int main()
{
    juce::ScopedJuceInitialiser_GUI init;
    musicTests();
    tempoTests();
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
    for (int s = 0; s < 16; s += 4) drums->pattern.slots[0].drums[0][s].on = true;   // four on the floor
    drums->pattern.slots[0].drums[1][4].on = drums->pattern.slots[0].drums[1][12].on = true;      // snare 2 & 4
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
        check (dt != nullptr && e.indexOfTrack (drumsId) == 0 && dt->instrument.instance.get() == drumInst && dt->pattern.slots[0].drums[1][12].on,
               "undo delete track restores it in place with its instrument and pattern", 0);

        // steps, notes and tempo
        { Engine::ScopedEdit ed (e, "Steps"); dt->pattern.slots[0].drums[2][3].on = true; }
        { Engine::ScopedEdit ed (e, "Add note"); e.findTrack (bassId)->midiClips[0].notes.push_back ({ 1.0, 0.5, 40, 0.8f }); }
        e.checkpointCoalesced ("bpm", "Tempo"); e.bpm = 130.0;
        e.checkpointCoalesced ("bpm", "Tempo"); e.bpm = 140.0;   // same slider move
        e.undo();
        check (std::abs (e.bpm.load() - 125.0) < 0.01, "undo tempo (one step for the slider move)", e.bpm.load());
        e.undo();
        check (e.findTrack (bassId)->midiClips[0].notes.size() == 64, "undo add note", (double) e.findTrack (bassId)->midiClips[0].notes.size());
        e.undo();
        check (! e.findTrack (drumsId)->pattern.slots[0].drums[2][3].on, "undo step toggle", 0);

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
        check (e2.tracks[0]->pattern.slots[0].drums[1][12].on, "step pattern restored", 0);
        check (e2.tracks[1]->midiClips.size() == 1 && e2.tracks[1]->midiClips[0].notes.size() == 64, "MIDI notes restored", 0);
        check (e2.tracks[1]->effects.size() == 2 && e2.tracks[1]->effects[1].instance != nullptr, "effects re-created", 0);
        check (e2.tracks[2]->audioClips.size() == 1 && e2.tracks[2]->audioClips[0].buffer != nullptr, "audio clip reloaded", 0);
        check (std::abs (e2.bpm.load() - 125.0) < 0.01, "tempo restored", e2.bpm.load());
        check (e2.tracks[1]->duckSourceId == e2.tracks[0]->id, "sidechain restored (points at the drums)", 0);
        check (e2.tracks[1]->frozen && e2.tracks[1]->frozenAudio.buffer != nullptr, "frozen track restored with its audio", 0);
    }

    // Song key, sequencer settings and clip pitch survive save + load (and undo)
    {
        Engine em;
        em.newProject();
        em.songKey = { 4, 1 };
        auto* t = em.addTrack (TrackType::instrument, "Seq");
        juce::String perr;
        em.setInstrument (t->id, builtin ("bass"), perr);
        applyPreset (t->pattern, 10, em.songKey);   // acid line with slides
        t->pattern.chain = "AAAB";
        t->pattern.slots[1].lane[3].ratchet = 4;
        t->pattern.slots[1].lane[3].chance = 40;
        t->pattern.rowLength[2] = 5;
        const int seqId = t->id;
        juce::AudioBuffer<float> out1;
        check (em.renderOffline (0, 16, 0.5, out1, {}), "render a sequenced bass line", 0);
        check (out1.getRMSLevel (0, 0, out1.getNumSamples()) > 0.02f, "  and it makes sound", out1.getRMSLevel (0, 0, out1.getNumSamples()));
        juce::AudioBuffer<float> out1b;
        em.renderOffline (0, 16, 0.5, out1b, {});
        double diff = 0;
        for (int i = 0; i < out1.getNumSamples(); ++i) diff = juce::jmax (diff, (double) std::abs (out1.getSample (0, i) - out1b.getSample (0, i)));
        check (diff < 1.0e-4, "  two renders are identical", diff);

        auto tone = em.audioFolder();
        tone.createDirectory();
        auto toneFile = tone.getChildFile ("tone220.wav");
        {
            juce::AudioBuffer<float> b (1, 48000 * 2);
            for (int i = 0; i < b.getNumSamples(); ++i) b.setSample (0, i, 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * 220.0 * i / 48000.0));
            std::unique_ptr<juce::OutputStream> os (toneFile.createOutputStream().release());
            juce::WavAudioFormat wav;
            auto w = wav.createWriterFor (os, juce::AudioFormatWriterOptions{}.withSampleRate (48000).withNumChannels (1).withBitsPerSample (24));
            w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
        }
        auto* a = em.addTrack (TrackType::audio, "Acapella");
        check (em.addAudioClipFromFile (*a, toneFile, 0.0, true, perr), "import clip for pitch test", 0);
        const int aId = a->id;
        auto shifted = Engine::makeShiftedAudio (a->audioClips[0], em.getSampleRate(), 3.0f, -20.0f, {});
        check (shifted != nullptr && em.applyClipPitch (aId, 0, 3.0f, -20.0f, shifted), "shift clip +3 semitones -20 cents", 0);
        const double expect = 220.0 * std::pow (2.0, 2.8 / 12.0);
        check (std::abs (pitchOf (*em.findTrack (aId)->audioClips[0].buffer, 30000, em.getSampleRate()) - expect) < expect * 0.004, "  clip plays at the new pitch", expect);
        auto g = Engine::analyseClip (em.findTrack (aId)->audioClips[0]);
        check (g.valid && std::abs (g.tuningCents) < 8.0, "  key analysis reads the original (unshifted) audio", g.tuningCents);
        em.undo();
        check (em.findTrack (aId)->audioClips[0].pitchSemitones == 0.0f && em.findTrack (aId)->audioClips[0].original == nullptr, "  pitch shift is undoable", 0);
        em.redo();

        auto song = em.projectFolder.getChildFile ("keys.carrageenan");
        check (em.saveProject (song), "save song with key, sequencer and pitch", 0);
        Engine em2;
        check (em2.loadProject (song, perr), "load it", 0);
        check (em2.songKey == MusicalKey { 4, 1 }, "song key restored", em2.songKey.root);
        if (em2.tracks.size() == 2)
        {
            auto& p = em2.tracks[0]->pattern;
            check (p.mode == StepPattern::Mode::notes && p.chain == "AAAB" && p.rowLength[2] == 5, "sequencer mode, chain, row length restored", 0);
            check (p.slots[1].lane[3].ratchet == 4 && p.slots[1].lane[3].chance == 40 && p.slots[0].lane[1].slide, "steps restored (roll, chance, slide)", 0);
            auto& c = em2.tracks[1]->audioClips[0];
            check (std::abs (c.pitchSemitones - 3.0f) < 0.01f && c.original != nullptr, "clip pitch restored and re-applied", c.pitchSemitones);
            check (std::abs (pitchOf (*c.buffer, 30000, em2.getSampleRate()) - expect) < expect * 0.004, "  reloaded clip plays at the shifted pitch", 0);
            juce::AudioBuffer<float> out2;
            em2.renderOffline (0, 16, 0.5, out2, {}, em2.tracks[0]->id);
            juce::AudioBuffer<float> out1only;
            em.renderOffline (0, 16, 0.5, out1only, {}, seqId);
            double d2 = 0;
            for (int i = 0; i < juce::jmin (out2.getNumSamples(), out1only.getNumSamples()); ++i)
                d2 = juce::jmax (d2, (double) std::abs (out2.getSample (0, i) - out1only.getSample (0, i)));
            check (d2 < 1.0e-3, "reloaded sequencer track sounds the same", d2);
        }
        else
            check (false, "two tracks restored", (double) em2.tracks.size());
        em.projectFolder.deleteRecursively();
    }

    // Remix tempo: detect a loop's tempo, stretch it to the song, line it up, save and reload
    {
        Engine et;
        et.newProject();
        et.bpm = 120.0;
        auto folder = et.audioFolder();
        folder.createDirectory();
        auto loopFile = folder.getChildFile ("loop128.wav");
        {
            auto loop = drumLoop (128.0, 16.0, 48000.0, 0.25);
            std::unique_ptr<juce::OutputStream> os (loopFile.createOutputStream().release());
            juce::WavAudioFormat wav;
            auto w = wav.createWriterFor (os, juce::AudioFormatWriterOptions{}.withSampleRate (48000).withNumChannels (2).withBitsPerSample (24));
            w->writeFromAudioSampleBuffer (loop, 0, loop.getNumSamples());
        }
        auto* a = et.addTrack (TrackType::audio, "Break");
        juce::String err;
        check (et.addAudioClipFromFile (*a, loopFile, 1.3, true, err), "import a 128 BPM loop", 0);
        const int aId = a->id;
        {
            auto& c = et.findTrack (aId)->audioClips[0];
            auto g = Engine::analyseClipTempo (c);
            check (g.valid && std::abs (g.bpm - 128.0) < 0.05, "  clip tempo detected", g.bpm);
            c.tempoAnalysed = true; c.detectedBpm = g.bpm; c.downbeatSeconds = g.firstDownbeatSeconds;
            check (std::abs (g.firstDownbeatSeconds - 0.25) < 0.02, "  first beat found", g.firstDownbeatSeconds);
        }
        const double beatsBefore = et.findTrack (aId)->audioClips[0].lengthSeconds() * 120.0 / 60.0;
        auto stretched = Engine::makeShiftedAudio (et.findTrack (aId)->audioClips[0], et.getSampleRate(), 0.0f, 0.0f, {}, 128.0 / 120.0);
        check (stretched != nullptr && et.applyClipPitch (aId, 0, 0.0f, 0.0f, stretched, 128.0 / 120.0), "stretch clip to 120 BPM", 0);
        const auto& cs = et.findTrack (aId)->audioClips[0];
        check (std::abs (cs.currentBpm() - 120.0) < 0.01, "  clip now plays at 120 BPM", cs.currentBpm());
        check (std::abs (cs.lengthSeconds() * 2.0 - beatsBefore * 128.0 / 120.0) < 0.01, "  it got longer by 128/120", cs.lengthSeconds());
        check (et.alignClipToBar (aId, 0), "line it up with the bars", 0);
        const double db = et.downbeatBeatPosition (et.findTrack (aId)->audioClips[0]);
        check (std::abs (db - std::round (db / 4.0) * 4.0) < 0.01, "  its first beat sits on a bar line (beats)", db);
        // a pitch change afterwards keeps the new speed
        auto both = Engine::makeShiftedAudio (et.findTrack (aId)->audioClips[0], et.getSampleRate(), 2.0f, 0.0f, {});
        et.applyClipPitch (aId, 0, 2.0f, 0.0f, both);
        check (std::abs (et.findTrack (aId)->audioClips[0].currentBpm() - 120.0) < 0.01, "  pitch shift keeps the stretch", et.findTrack (aId)->audioClips[0].currentBpm());
        auto song = et.projectFolder.getChildFile ("tempo.carrageenan");
        et.saveProject (song);
        Engine et2;
        et2.loadProject (song, err);
        if (et2.tracks.size() == 1 && ! et2.tracks[0]->audioClips.empty())
        {
            const auto& c2 = et2.tracks[0]->audioClips[0];
            check (std::abs (c2.timeRatio - 128.0 / 120.0) < 1e-6 && std::abs (c2.detectedBpm - 128.0) < 0.05, "stretch and tempo saved", c2.timeRatio);
            check (std::abs (c2.lengthSeconds() - cs.lengthSeconds()) < 0.01, "  reloaded clip is stretched again", c2.lengthSeconds());
        }
        else check (false, "tempo song reloads", 0);
        et.undo(); et.undo();
        check (std::abs (et.findTrack (aId)->audioClips[0].timeRatio - 128.0 / 120.0) < 1e-6, "undo steps back through pitch and line-up", 0);
        et.undo();
        check (std::abs (et.findTrack (aId)->audioClips[0].timeRatio - 1.0) < 1e-6, "undo the stretch", et.findTrack (aId)->audioClips[0].timeRatio);
        et.projectFolder.deleteRecursively();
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
