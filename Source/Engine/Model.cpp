#include "Model.h"

namespace carrageenan
{

juce::Colour colourForIndex (int index)
{
    static const juce::uint32 colours[] = { 0xfff5a524, 0xffe8935a, 0xff4c9aff, 0xffa78bfa,
                                            0xff2dd4bf, 0xffe5484d, 0xff7dd3fc, 0xff86efac };
    return juce::Colour (colours[(size_t) index % std::size (colours)]);
}

juce::String pluginStateToBase64 (juce::AudioPluginInstance& p)
{
    juce::MemoryBlock mb;
    p.getStateInformation (mb);
    return mb.toBase64Encoding();
}

void restorePluginState (juce::AudioPluginInstance& p, const juce::String& base64)
{
    if (base64.isEmpty())
        return;
    juce::MemoryBlock mb;
    if (mb.fromBase64Encoding (base64) && mb.getSize() > 0)
        p.setStateInformation (mb.getData(), (int) mb.getSize());
}

static juce::var slotToVar (const PluginSlot& slot)
{
    auto* o = new juce::DynamicObject();
    if (auto xml = slot.description.createXml())
        o->setProperty ("description", xml->toString (juce::XmlElement::TextFormat().singleLine()));
    o->setProperty ("bypassed", slot.bypassed);
    if (slot.instance != nullptr)
        o->setProperty ("state", pluginStateToBase64 (*slot.instance));
    else
        o->setProperty ("state", slot.pendingState);
    return juce::var (o);
}

static PluginSlot slotFromVar (const juce::var& v)
{
    PluginSlot slot;
    if (auto xml = juce::parseXML (v["description"].toString()))
        slot.description.loadFromXml (*xml);
    slot.bypassed = (bool) v["bypassed"];
    slot.pendingState = v["state"].toString();
    return slot;
}

namespace
{
// Step text: one token per step, e.g. "x", "X" (accent), "x3" (roll of 3), "x?60" (60% chance)
juce::String stepsToText (const Step* steps, int count)
{
    juce::StringArray out;
    for (int i = 0; i < count; ++i)
    {
        const auto& st = steps[i];
        juce::String tk = st.on ? (st.accent ? "X" : "x") : ".";
        if (st.ratchet > 1) tk << st.ratchet;
        if (st.chance < 100) tk << "?" << st.chance;
        out.add (tk);
    }
    return out.joinIntoString (" ");
}

void stepsFromText (const juce::String& text, Step* steps, int count)
{
    auto tokens = juce::StringArray::fromTokens (text, " ", "");
    if (tokens.size() == 1 && ! text.containsChar (' '))   // old format: "x...x..."
    {
        tokens.clear();
        for (auto ch : text) tokens.add (juce::String::charToString (ch));
    }
    for (int i = 0; i < count; ++i)
    {
        auto& st = steps[i];
        const auto tk = i < tokens.size() ? tokens[i] : juce::String (".");
        st.on = tk.isNotEmpty() && tk[0] != '.';
        st.accent = tk.startsWithChar ('X');
        const auto rest = tk.substring (1);
        st.ratchet = juce::jlimit (1, 4, rest.upToFirstOccurrenceOf ("?", false, false).getIntValue() > 0
                                         ? rest.upToFirstOccurrenceOf ("?", false, false).getIntValue() : 1);
        st.chance = rest.containsChar ('?') ? juce::jlimit (0, 100, rest.fromFirstOccurrenceOf ("?", false, false).getIntValue()) : 100;
    }
}

juce::var laneToVar (const Step* lane)
{
    juce::Array<juce::var> arr;
    for (int i = 0; i < StepPattern::numSteps; ++i)
    {
        const auto& st = lane[i];
        arr.add (juce::Array<juce::var> { st.on, st.note, st.gate, st.slide, st.accent, st.ratchet, st.chance });
    }
    return arr;
}

void laneFromVar (const juce::var& v, Step* lane)
{
    if (auto* arr = v.getArray())
        for (int i = 0; i < juce::jmin (arr->size(), StepPattern::numSteps); ++i)
        {
            auto e = arr->getReference (i);
            if (e.size() < 7) continue;
            auto& st = lane[i];
            st.on = (bool) e[0]; st.note = juce::jlimit (0, 127, (int) e[1]); st.gate = (float) e[2];
            st.slide = (bool) e[3]; st.accent = (bool) e[4]; st.ratchet = juce::jlimit (1, 4, (int) e[5]); st.chance = juce::jlimit (0, 100, (int) e[6]);
        }
}

juce::var patternToVar (const StepPattern& p)
{
    auto* po = new juce::DynamicObject();
    po->setProperty ("enabled", p.enabled);
    po->setProperty ("mode", (int) p.mode);
    po->setProperty ("swing", p.swing);
    po->setProperty ("laneLength", p.laneLength);
    po->setProperty ("keyLock", p.keyLock);
    po->setProperty ("seed", p.seed);
    po->setProperty ("arpOrder", (int) p.arpOrder);
    po->setProperty ("arpRate", p.arpRate);
    po->setProperty ("arpOctaves", p.arpOctaves);
    po->setProperty ("chain", p.chain);
    juce::Array<juce::var> rows;
    for (int r = 0; r < StepPattern::numRows; ++r)
    {
        auto* ro = new juce::DynamicObject();
        ro->setProperty ("name", p.rowNames[r]);
        ro->setProperty ("note", p.rowNotes[r]);
        ro->setProperty ("length", p.rowLength[r]);
        rows.add (juce::var (ro));
    }
    po->setProperty ("rows", rows);
    juce::Array<juce::var> slots;
    for (auto& slot : p.slots)
    {
        auto* so = new juce::DynamicObject();
        juce::Array<juce::var> drumRows;
        for (int r = 0; r < StepPattern::numRows; ++r)
            drumRows.add (stepsToText (slot.drums[r], StepPattern::numSteps));
        so->setProperty ("drums", drumRows);
        so->setProperty ("lane", laneToVar (slot.lane));
        slots.add (juce::var (so));
    }
    po->setProperty ("slots", slots);
    return juce::var (po);
}

void patternFromVar (const juce::var& pv, StepPattern& p)
{
    p.enabled = (bool) pv["enabled"];
    p.mode = (StepPattern::Mode) juce::jlimit (0, 2, (int) pv["mode"]);
    p.swing = (float) pv["swing"];
    if (pv.hasProperty ("laneLength")) p.laneLength = juce::jlimit (1, 16, (int) pv["laneLength"]);
    if (pv.hasProperty ("keyLock"))    p.keyLock = (bool) pv["keyLock"];
    if (pv.hasProperty ("seed"))       p.seed = (int) pv["seed"];
    p.arpOrder = (StepPattern::ArpOrder) juce::jlimit (0, 5, (int) pv["arpOrder"]);
    if (pv.hasProperty ("arpRate"))    p.arpRate = juce::jlimit (0, 3, (int) pv["arpRate"]);
    if (pv.hasProperty ("arpOctaves")) p.arpOctaves = juce::jlimit (1, 4, (int) pv["arpOctaves"]);
    if (pv.hasProperty ("chain"))      p.chain = pv["chain"].toString();
    if (auto* rows = pv["rows"].getArray())
        for (int r = 0; r < juce::jmin (rows->size(), StepPattern::numRows); ++r)
        {
            auto rv = rows->getReference (r);
            p.rowNames[r] = rv["name"].toString();
            p.rowNotes[r] = (int) rv["note"];
            if (rv.hasProperty ("length")) p.rowLength[r] = juce::jlimit (1, 16, (int) rv["length"]);
            if (rv.hasProperty ("steps"))   // songs from before version 0.6
                stepsFromText (rv["steps"].toString(), p.slots[0].drums[r], StepPattern::numSteps);
        }
    if (auto* slots = pv["slots"].getArray())
        for (int i = 0; i < juce::jmin (slots->size(), StepPattern::numSlots); ++i)
        {
            auto sv = slots->getReference (i);
            if (auto* dr = sv["drums"].getArray())
                for (int r = 0; r < juce::jmin (dr->size(), StepPattern::numRows); ++r)
                    stepsFromText (dr->getReference (r).toString(), p.slots[i].drums[r], StepPattern::numSteps);
            laneFromVar (sv["lane"], p.slots[i].lane);
        }
}
} // namespace

juce::var trackToVar (const Track& t)
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("name", t.name);
    o->setProperty ("type", t.type == TrackType::audio ? "audio" : "instrument");
    o->setProperty ("colour", t.colour.toString());
    o->setProperty ("volumeDb", t.volumeDb);
    o->setProperty ("pan", t.pan);
    o->setProperty ("mute", t.mute);
    o->setProperty ("solo", t.solo);
    o->setProperty ("inputChannel", t.inputChannel);
    o->setProperty ("stereoInput", t.stereoInput);
    o->setProperty ("monitor", t.monitor);
    o->setProperty ("savedId", t.id);
    o->setProperty ("duckSource", t.duckSourceId);
    o->setProperty ("duckDepth", t.duckDepth);
    o->setProperty ("duckReleaseMs", t.duckReleaseMs);
    o->setProperty ("frozen", t.frozen);
    o->setProperty ("frozenFile", t.frozen ? t.frozenAudio.file.getFileName() : juce::String());

    juce::Array<juce::var> audio;
    for (auto& c : t.audioClips)
    {
        auto* co = new juce::DynamicObject();
        co->setProperty ("name", c.name);
        co->setProperty ("file", c.file.getFileName()); // stored relative to the Audio folder
        co->setProperty ("start", c.start);
        co->setProperty ("offset", c.offsetSeconds);
        if (c.timeRatio != 1.0)
            co->setProperty ("timeRatio", c.timeRatio);
        if (c.tempoAnalysed)
        {
            co->setProperty ("detectedBpm", c.detectedBpm);
            co->setProperty ("downbeat", c.downbeatSeconds);
        }
        if (c.pitchSemitones != 0.0f || c.pitchCents != 0.0f)
        {
            co->setProperty ("pitchSemitones", c.pitchSemitones);
            co->setProperty ("pitchCents", c.pitchCents);
        }
        if (c.analysed)
        {
            co->setProperty ("keyInfo", c.keyInfo);
            co->setProperty ("detectedRoot", c.detectedKey.root);
            co->setProperty ("detectedScale", c.detectedKey.scale);
            co->setProperty ("detectedTuning", c.detectedTuningCents);
        }
        audio.add (juce::var (co));
    }
    o->setProperty ("audioClips", audio);

    juce::Array<juce::var> midi;
    for (auto& c : t.midiClips)
    {
        auto* co = new juce::DynamicObject();
        co->setProperty ("name", c.name);
        co->setProperty ("start", c.start);
        co->setProperty ("length", c.length);
        juce::Array<juce::var> notes;
        for (auto& n : c.notes)
        {
            juce::Array<juce::var> nv { n.start, n.length, n.pitch, n.velocity };
            notes.add (nv);
        }
        co->setProperty ("notes", notes);
        midi.add (juce::var (co));
    }
    o->setProperty ("midiClips", midi);

    o->setProperty ("pattern", patternToVar (t.pattern));

    if (t.type == TrackType::instrument)
        o->setProperty ("instrument", slotToVar (t.instrument));

    juce::Array<juce::var> fx;
    for (auto& s : t.effects)
        fx.add (slotToVar (s));
    o->setProperty ("effects", fx);
    return juce::var (o);
}

std::unique_ptr<Track> trackFromVar (const juce::var& v, const juce::File& projectFolder)
{
    auto t = std::make_unique<Track>();
    t->name = v["name"].toString();
    t->type = v["type"].toString() == "instrument" ? TrackType::instrument : TrackType::audio;
    t->colour = juce::Colour::fromString (v["colour"].toString());
    t->volumeDb = (float) v["volumeDb"];
    t->pan = (float) v["pan"];
    t->mute = (bool) v["mute"];
    t->solo = (bool) v["solo"];
    t->inputChannel = (int) v["inputChannel"];
    t->stereoInput = (bool) v["stereoInput"];
    t->monitor = (bool) v["monitor"];
    t->duckSourceId = (int) v["duckSource"];          // a saved id; Engine::loadProject maps it to the new id
    t->duckDepth = v.hasProperty ("duckDepth") ? (float) v["duckDepth"] : 0.5f;
    t->duckReleaseMs = v.hasProperty ("duckReleaseMs") ? (float) v["duckReleaseMs"] : 150.0f;
    t->frozen = (bool) v["frozen"];
    if (t->frozen)
    {
        t->frozenAudio.file = projectFolder.getChildFile ("Audio").getChildFile ("Frozen").getChildFile (v["frozenFile"].toString());
        t->frozenAudio.name = "Frozen";
    }

    auto audioFolder = projectFolder.getChildFile ("Audio");
    if (auto* arr = v["audioClips"].getArray())
        for (auto& cv : *arr)
        {
            AudioClip c;
            c.name = cv["name"].toString();
            c.file = audioFolder.getChildFile (cv["file"].toString());
            c.start = (double) cv["start"];
            c.offsetSeconds = (double) cv["offset"];
            c.pitchSemitones = (float) cv["pitchSemitones"];
            c.pitchCents = (float) cv["pitchCents"];
            c.keyInfo = cv["keyInfo"].toString();
            c.timeRatio = cv.hasProperty ("timeRatio") ? juce::jlimit (0.25, 4.0, (double) cv["timeRatio"]) : 1.0;
            c.tempoAnalysed = cv.hasProperty ("detectedBpm");
            c.detectedBpm = (double) cv["detectedBpm"];
            c.downbeatSeconds = (double) cv["downbeat"];
            c.analysed = cv.hasProperty ("detectedRoot");
            if (c.analysed)
            {
                c.detectedKey = { (int) cv["detectedRoot"], (int) cv["detectedScale"] };
                c.detectedTuningCents = (float) cv["detectedTuning"];
            }
            t->audioClips.push_back (std::move (c));
        }

    if (auto* arr = v["midiClips"].getArray())
        for (auto& cv : *arr)
        {
            MidiClip c;
            c.name = cv["name"].toString();
            c.start = (double) cv["start"];
            c.length = (double) cv["length"];
            if (auto* notes = cv["notes"].getArray())
                for (auto& nv : *notes)
                    if (nv.size() >= 4)
                        c.notes.push_back ({ (double) nv[0], (double) nv[1], (int) nv[2], (float) nv[3] });
            t->midiClips.push_back (std::move (c));
        }

    patternFromVar (v["pattern"], t->pattern);

    if (t->type == TrackType::instrument)
        t->instrument = slotFromVar (v["instrument"]);

    if (auto* fx = v["effects"].getArray())
        for (auto& fv : *fx)
            t->effects.push_back (slotFromVar (fv));

    if (t->colour.getAlpha() == 0)
        t->colour = colourForIndex (0);
    return t;
}

} // namespace carrageenan
