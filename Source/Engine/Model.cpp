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

    auto* po = new juce::DynamicObject();
    po->setProperty ("enabled", t.pattern.enabled);
    po->setProperty ("swing", t.pattern.swing);
    juce::Array<juce::var> rows;
    for (int r = 0; r < StepPattern::numRows; ++r)
    {
        juce::String bits;
        for (int s = 0; s < StepPattern::numSteps; ++s)
            bits << (t.pattern.steps[r][s] ? "x" : ".");
        auto* ro = new juce::DynamicObject();
        ro->setProperty ("name", t.pattern.rowNames[r]);
        ro->setProperty ("note", t.pattern.rowNotes[r]);
        ro->setProperty ("steps", bits);
        rows.add (juce::var (ro));
    }
    po->setProperty ("rows", rows);
    o->setProperty ("pattern", juce::var (po));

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

    auto pv = v["pattern"];
    t->pattern.enabled = (bool) pv["enabled"];
    t->pattern.swing = (float) pv["swing"];
    if (auto* rows = pv["rows"].getArray())
        for (int r = 0; r < juce::jmin (rows->size(), StepPattern::numRows); ++r)
        {
            auto rv = rows->getReference (r);
            t->pattern.rowNames[r] = rv["name"].toString();
            t->pattern.rowNotes[r] = (int) rv["note"];
            auto bits = rv["steps"].toString();
            for (int s = 0; s < StepPattern::numSteps; ++s)
                t->pattern.steps[r][s] = bits[s] == 'x';
        }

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
