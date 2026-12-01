#include "Sequencer.h"
#include <cstring>

namespace carrageenan
{

namespace
{
    // Repeatable "random": the same step in the same bar always gives the same answer
    juce::uint32 hash (juce::uint32 a, juce::uint32 b, juce::uint32 c)
    {
        juce::uint32 h = a * 0x9E3779B1u ^ (b + 0x7F4A7C15u) * 0x85EBCA77u ^ (c + 0x165667B1u) * 0xC2B2AE3Du;
        h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12; h *= 0x297A2D39u; h ^= h >> 15;
        return h;
    }

    bool passesChance (const StepPattern& p, int chance, juce::int64 index, int row)
    {
        if (chance >= 100) return true;
        if (chance <= 0) return false;
        return (int) (hash ((juce::uint32) p.seed, (juce::uint32) index, (juce::uint32) row) % 100u) < chance;
    }

    struct Writer
    {
        Track& t;
        const SequencerContext& c;
        juce::MidiBuffer& out;

        int offsetOf (double beat) const
        {
            return juce::jlimit (0, c.numSamples - 1, (int) ((beat - c.startBeat) * c.samplesPerBeat));
        }

        // Starts a note if `on` falls in this block, and remembers when to stop it.
        void note (int pitch, float velocity, double on, double off)
        {
            if (on < c.startBeat || on >= c.endBeat || pitch < 0 || pitch > 127)
                return;
            const int pos = offsetOf (on);
            // Same note still sounding (e.g. a slide onto the same pitch): end it first
            for (int i = 0; i < t.numPendingOffs; ++i)
                if (t.pendingOffs[(size_t) i].note == pitch)
                {
                    out.addEvent (juce::MidiMessage::noteOff (1, pitch), pos);
                    t.pendingOffs[(size_t) i] = t.pendingOffs[(size_t) --t.numPendingOffs];
                    break;
                }
            out.addEvent (juce::MidiMessage::noteOn (1, pitch, juce::jlimit (0.05f, 1.0f, velocity)), pos);
            if (t.numPendingOffs < (int) t.pendingOffs.size())
                t.pendingOffs[(size_t) t.numPendingOffs++] = { pitch, juce::jmax (off, on + 0.005) };
            else
                out.addEvent (juce::MidiMessage::noteOff (1, pitch), juce::jmin (c.numSamples - 1, pos + 1));
        }

        void flushDue()
        {
            for (int i = 0; i < t.numPendingOffs;)
            {
                auto& p = t.pendingOffs[(size_t) i];
                if (p.beat < c.endBeat)
                {
                    out.addEvent (juce::MidiMessage::noteOff (1, p.note), offsetOf (juce::jmax (p.beat, c.startBeat)));
                    p = t.pendingOffs[(size_t) --t.numPendingOffs];
                }
                else ++i;
            }
        }
    };

    float velocityFor (const Step& s, int hit) { return (s.accent ? 1.0f : 0.72f) * (hit == 0 ? 1.0f : 0.85f); }

    void runDrums (Track& t, const SequencerContext& c, Writer& w)
    {
        const auto& p = t.pattern;
        const juce::int64 k0 = std::max<juce::int64> (0, (juce::int64) std::floor (c.startBeat * 4.0) - 1);
        const juce::int64 k1 = (juce::int64) std::ceil (c.endBeat * 4.0);
        for (juce::int64 k = k0; k <= k1; ++k)
        {
            const auto& slot = p.slotForBar (k / StepPattern::numSteps);
            const double base = (double) k * 0.25 + ((k & 1) ? p.swing * 0.25 : 0.0);
            for (int r = 0; r < StepPattern::numRows; ++r)
            {
                const int len = juce::jlimit (1, StepPattern::numSteps, p.rowLength[r]);
                const auto& st = slot.drums[r][(int) (k % len)];
                if (! st.on || ! passesChance (p, st.chance, k, r)) continue;
                const int hits = juce::jlimit (1, 4, st.ratchet);
                const double sub = 0.25 / hits;
                for (int h = 0; h < hits; ++h)
                {
                    const double on = base + h * sub;
                    w.note (p.rowNotes[r], velocityFor (st, h), on, on + juce::jmin (0.2, sub * 0.8));
                }
            }
        }
    }

    void runNotes (Track& t, const SequencerContext& c, Writer& w)
    {
        const auto& p = t.pattern;
        const int len = juce::jlimit (1, StepPattern::numSteps, p.laneLength);
        const juce::int64 k0 = std::max<juce::int64> (0, (juce::int64) std::floor (c.startBeat * 4.0) - 1);
        const juce::int64 k1 = (juce::int64) std::ceil (c.endBeat * 4.0);
        for (juce::int64 k = k0; k <= k1; ++k)
        {
            const auto& st = p.slotForBar (k / StepPattern::numSteps).lane[(int) (k % len)];
            if (! st.on || ! passesChance (p, st.chance, k, 99)) continue;
            const int pitch = p.keyLock ? keys::snap (c.key, st.note) : st.note;
            const double base = (double) k * 0.25 + ((k & 1) ? p.swing * 0.25 : 0.0);
            const int hits = juce::jlimit (1, 4, st.ratchet);
            const double sub = 0.25 / hits;
            for (int h = 0; h < hits; ++h)
            {
                const double on = base + h * sub;
                const bool last = h == hits - 1;
                // Slide: hold until just after the next step starts, so mono synths glide
                const double off = (st.slide && last) ? (double) (k + 1) * 0.25 + 0.04 + (((k + 1) & 1) ? p.swing * 0.25 : 0.0)
                                                      : on + juce::jmax (0.02, (double) st.gate * sub);
                w.note (pitch, velocityFor (st, h), on, off);
            }
        }
    }

    void runArp (Track& t, const SequencerContext& c, Writer& w)
    {
        const auto& p = t.pattern;
        const double L = StepPattern::arpStepBeats (p.arpRate);
        const bool straight = p.arpRate != 2;
        const int len = juce::jlimit (1, StepPattern::numSteps, p.laneLength);
        const juce::int64 j0 = std::max<juce::int64> (0, (juce::int64) std::floor (c.startBeat / L) - 1);
        const juce::int64 j1 = (juce::int64) std::ceil (c.endBeat / L);

        int held[64];
        for (juce::int64 j = j0; j <= j1; ++j)
        {
            const double nominal = (double) j * L;
            const auto& st = p.slotForBar ((juce::int64) std::floor (nominal / 4.0 + 1.0e-9)).lane[(int) (j % len)];
            if (! st.on || ! passesChance (p, st.chance, j, 98)) continue;
            const int numHeld = heldNotesAt (t, nominal, c.songRolling, held, 64);
            if (numHeld == 0) continue;

            // Notes to step through: the held notes, repeated up the octaves
            int seq[64 * 4];
            int S = 0;
            const int octaves = juce::jlimit (1, 4, p.arpOctaves);
            for (int o = 0; o < octaves; ++o)
                for (int i = 0; i < numHeld && S < (int) std::size (seq); ++i)
                    if (held[i] + 12 * o <= 127)
                        seq[S++] = held[i] + 12 * o;
            if (S == 0) continue;
            if (p.arpOrder != StepPattern::ArpOrder::asPlayed)
                std::sort (seq, seq + S);

            const double base = nominal + ((straight && (j & 1)) ? p.swing * L : 0.0);
            const int hits = juce::jlimit (1, 4, st.ratchet);
            const double sub = L / hits;
            for (int h = 0; h < hits; ++h)
            {
                const juce::int64 idx = j * hits + h;
                const double on = base + h * sub;
                const double off = (st.slide && h == hits - 1) ? base + L + 0.03 : on + juce::jmax (0.02, (double) st.gate * sub);
                const float vel = velocityFor (st, h);
                switch (p.arpOrder)
                {
                    case StepPattern::ArpOrder::chord:
                        for (int i = 0; i < S; ++i) w.note (seq[i], vel, on, off);
                        break;
                    case StepPattern::ArpOrder::down:
                        w.note (seq[S - 1 - (int) (idx % S)], vel, on, off);
                        break;
                    case StepPattern::ArpOrder::upDown:
                    {
                        if (S == 1) { w.note (seq[0], vel, on, off); break; }
                        const int period = 2 * S - 2;
                        const int q = (int) (idx % period);
                        w.note (seq[q < S ? q : period - q], vel, on, off);
                        break;
                    }
                    case StepPattern::ArpOrder::random:
                        w.note (seq[hash ((juce::uint32) p.seed, (juce::uint32) idx, 7u) % (juce::uint32) S], vel, on, off);
                        break;
                    case StepPattern::ArpOrder::up:
                    case StepPattern::ArpOrder::asPlayed:
                    default:
                        w.note (seq[(int) (idx % S)], vel, on, off);
                        break;
                }
            }
        }
    }
}

int heldNotesAt (const Track& t, double beat, bool includeClips, int* out, int maxNotes)
{
    // (pitch, start) pairs, so "as played" can keep the order the notes began
    std::pair<double, int> found[128];
    int n = 0;
    auto add = [&] (int pitch, double start)
    {
        for (int i = 0; i < n; ++i)
            if (found[i].second == pitch) return;
        if (n < 128) found[n++] = { start, pitch };
    };
    const double probe = beat + 0.01;   // a chord drawn exactly on the beat counts
    if (includeClips)
        for (auto& clip : t.midiClips)
        {
            if (probe < clip.start || probe >= clip.start + clip.length) continue;
            for (auto& note : clip.notes)
            {
                const double s = clip.start + note.start, e = juce::jmin (s + note.length, clip.start + clip.length);
                if (s <= probe && e > beat + 0.001)
                    add (note.pitch, s);
            }
        }
    for (int i = 0; i < 128; ++i)
        if (t.liveHeld[(size_t) i])
            add (i, 1.0e9 + i);
    std::sort (found, found + n);
    const int count = juce::jmin (n, maxNotes);
    for (int i = 0; i < count; ++i)
        out[i] = found[i].second;
    return count;
}

void runSequencer (Track& t, const SequencerContext& c, juce::MidiBuffer& out)
{
    Writer w { t, c, out };
    if (t.pattern.enabled)
    {
        switch (t.pattern.mode)
        {
            case StepPattern::Mode::drums: if (c.songRolling) runDrums (t, c, w); break;
            case StepPattern::Mode::notes: if (c.songRolling) runNotes (t, c, w); break;
            case StepPattern::Mode::arp:   runArp (t, c, w); break;
        }
    }
    w.flushDue();
}

void releaseSequencerNotes (Track& t, juce::MidiBuffer& out, int sample)
{
    for (int i = 0; i < t.numPendingOffs; ++i)
        out.addEvent (juce::MidiMessage::noteOff (1, t.pendingOffs[(size_t) i].note), sample);
    t.numPendingOffs = 0;
}

// ============================================================================
//  Presets
// ============================================================================
const std::vector<PatternPreset>& patternPresets()
{
    using M = StepPattern::Mode;
    static const std::vector<PatternPreset> p {
        { "EBM / body music beat",          "EBM",        M::drums },
        { "Industrial broken beat",         "Industrial", M::drums },
        { "Synthpop beat",                  "Synthpop",   M::drums },
        { "Darkwave / post-punk beat",      "Darkwave",   M::drums },
        { "Metal double kick",              "Metal",      M::drums },
        { "Hip-hop boom bap",               "Hip-hop",    M::drums },
        { "Trap hats with rolls",           "Hip-hop",    M::drums },
        { "EBM rolling 16th bass",          "EBM",        M::notes },
        { "Offbeat bass",                   "Synthpop",   M::notes },
        { "Octave bass",                    "Synthpop",   M::notes },
        { "Industrial acid line (slides)",  "Industrial", M::notes },
        { "Darkwave sequence",              "Darkwave",   M::notes },
        { "Metal gallop",                   "Metal",      M::notes },
        { "Synthpop arp (up, 1/16)",        "Synthpop",   M::arp },
        { "Darkwave arp (up-down, 1/8)",    "Darkwave",   M::arp },
        { "Chord stabs (gated)",            "EBM",        M::arp },
        { "Random sparkle (1/32)",          "Synthpop",   M::arp },
    };
    return p;
}

namespace
{
    // Drum row text: '.' rest, 'x' hit, 'X' accent, '2'-'4' roll, '?' 50% chance
    void drumRow (StepPattern::Slot& s, int row, const char* text)
    {
        for (int i = 0; i < StepPattern::numSteps; ++i)
        {
            Step st;
            const char ch = (text != nullptr && (int) std::strlen (text) > i) ? text[i] : '.';
            st.on = ch != '.';
            st.accent = ch == 'X';
            st.ratchet = (ch >= '2' && ch <= '4') ? ch - '0' : 1;
            st.chance = ch == '?' ? 50 : 100;
            s.drums[row][i] = st;
        }
    }

    // Lane text: space-separated semitones above the root ('.' rest); '!' accent, '~' slide
    void lane (StepPattern::Slot& s, const char* text, int rootNote, float gate)
    {
        auto tokens = juce::StringArray::fromTokens (text, " ", "");
        for (int i = 0; i < StepPattern::numSteps; ++i)
        {
            Step st;
            st.gate = gate;
            st.note = rootNote;
            if (i < tokens.size() && tokens[i] != ".")
            {
                auto tk = tokens[i];
                st.on = true;
                st.accent = tk.containsChar ('!');
                st.slide = tk.containsChar ('~');
                st.note = juce::jlimit (0, 127, rootNote + tk.removeCharacters ("!~").getIntValue());
            }
            s.lane[i] = st;
        }
    }
}

void applyPreset (StepPattern& p, int index, const MusicalKey& key)
{
    const auto& list = patternPresets();
    if (index < 0 || index >= (int) list.size()) return;
    auto& s = p.edit();
    p.mode = list[(size_t) index].mode;
    p.enabled = true;
    const int root = 36 + (key.isSet() ? key.root : 4);   // bass octave; E if no key set
    const int mid = root + 12;

    if (p.mode == StepPattern::Mode::drums)
    {
        const int gm[] { 36, 38, 39, 42, 46, 45 };
        const char* names[] { "Kick", "Snare", "Clap", "Closed hat", "Open hat", "Tom" };
        for (int r = 0; r < StepPattern::numRows; ++r)
        {
            p.rowNotes[r] = gm[r];
            p.rowNames[r] = names[r];
            p.rowLength[r] = 16;
            drumRow (s, r, nullptr);
        }
        p.swing = 0.0f;
    }

    switch (index)
    {
        case 0: // EBM
            drumRow (s, 0, "X...X...X...X...");
            drumRow (s, 1, "....X.......X...");
            drumRow (s, 2, "....x.......x..x");
            drumRow (s, 3, "..x...x...x...x.");
            drumRow (s, 4, "..............x.");
            break;
        case 1: // Industrial: broken kick, snare roll, 12-step hats against 16 (polymeter)
            drumRow (s, 0, "X..x..X...x.X...");
            drumRow (s, 1, "....X..3....X...");
            drumRow (s, 2, "....x.......x...");
            drumRow (s, 3, "x.x?x.x?x.x?");
            p.rowLength[3] = 12;
            drumRow (s, 4, "......x.......x.");
            drumRow (s, 5, "...........3..x.");
            break;
        case 2: // Synthpop
            drumRow (s, 0, "X.....x.X.......");
            drumRow (s, 1, "....X.......X...");
            drumRow (s, 2, "....x.......x...");
            drumRow (s, 3, "x.x.x.x.x.x.x.x.");
            drumRow (s, 4, "..............x.");
            p.swing = 0.08f;
            break;
        case 3: // Darkwave / post-punk (driving 16th hats, floor tom)
            drumRow (s, 0, "X...x.X.X...x...");
            drumRow (s, 1, "....X.......X...");
            drumRow (s, 3, "xxxxXxxxxxxxXxxx");
            drumRow (s, 5, "..........x...x.");
            break;
        case 4: // Metal double kick
            drumRow (s, 0, "XxxxXxxxXxxxXxxx");
            drumRow (s, 1, "....X.......X...");
            drumRow (s, 4, "X...X...X...X...");
            p.rowNames[4] = "Ride/crash";
            p.rowNotes[4] = 51;
            break;
        case 5: // Boom bap
            drumRow (s, 0, "X......x..X.....");
            drumRow (s, 1, "....X.......X...");
            drumRow (s, 3, "x.x.x.x.x.x.x.x.");
            p.swing = 0.18f;
            break;
        case 6: // Trap hats
            drumRow (s, 0, "X.......x.X.....");
            drumRow (s, 1, "........X.......");
            drumRow (s, 2, "........x.......");
            drumRow (s, 3, "x.x.x.x.x.3.x.x4");
            break;

        case 7:  lane (s, "0! 0 0 0 0! 0 0 0 0! 0 0 0 0! 0 0 0", root, 0.35f); break;
        case 8:  lane (s, ". . 0 . . . 0 . . . 0 . . . 0 .", root, 0.6f); break;
        case 9:  lane (s, "0 12 0 12 0 12 0 12 0 12 0 12 0 12 0 12", root, 0.5f); break;
        case 10: lane (s, "0! 0~ 12 0 3! 0 0~ 7 . 0 12~ 10 0! . 7 5", root, 0.5f); break;
        case 11: lane (s, "0 7 12 7 3 7 12 7 0 7 12 7 3 7 10 7", mid, 0.7f); break;
        case 12: lane (s, "0! . 0 0 0! . 0 0 0! . 0 0 0! . 0 0", root, 0.6f); break;

        case 13: lane (s, "0! 0 0 0 0! 0 0 0 0! 0 0 0 0! 0 0 0", mid, 0.5f);
                 p.arpOrder = StepPattern::ArpOrder::up; p.arpRate = 1; p.arpOctaves = 2; break;
        case 14: lane (s, "0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0", mid, 0.8f);
                 p.arpOrder = StepPattern::ArpOrder::upDown; p.arpRate = 0; p.arpOctaves = 1; break;
        case 15: lane (s, "0! . 0 0 . 0 . 0! 0 . 0 . 0! 0 . 0", mid, 0.4f);
                 p.arpOrder = StepPattern::ArpOrder::chord; p.arpRate = 1; p.arpOctaves = 1; break;
        case 16: lane (s, "0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0", mid, 0.5f);
                 for (auto& st : s.lane) st.chance = 70;
                 p.arpOrder = StepPattern::ArpOrder::random; p.arpRate = 3; p.arpOctaves = 3; break;
        default: break;
    }
    if (p.mode != StepPattern::Mode::drums)
        p.laneLength = 16;
}

} // namespace carrageenan
