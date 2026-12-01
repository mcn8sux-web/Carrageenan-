// A tiny VST2 instrument used only by the tests, so they can prove that Carrageenan
// really loads, plays and saves a VST2 plugin. It is a sine-wave synth with one
// parameter ("Level") and saves its state as a small chunk.
// Built with the same FST header as the host (see CMakeLists.txt).

#include <pluginterfaces/vst2.x/aeffect.h>
#include <pluginterfaces/vst2.x/aeffectx.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <new>

#if defined(_WIN32)
 #define TESTVST_EXPORT extern "C" __declspec(dllexport)
#else
 #define TESTVST_EXPORT extern "C" __attribute__((visibility("default")))
#endif

namespace
{
struct TestSynth
{
    AEffect effect {};
    float sampleRate = 44100.0f;
    float level = 0.5f;
    int note = -1;
    double phase = 0.0;
    float chunk[2] {};
};

TestSynth* self (AEffect* e) { return static_cast<TestSynth*> (e->object); }

void copyString (void* dest, const char* src, size_t maxLen)
{
    std::strncpy (static_cast<char*> (dest), src, maxLen - 1);
    static_cast<char*> (dest)[maxLen - 1] = 0;
}

t_fstPtrInt dispatcher (AEffect* e, int opcode, int index, t_fstPtrInt value, void* ptr, float opt)
{
    auto* s = self (e);
    switch (opcode)
    {
        case effClose:            delete s; return 0;
        case effSetSampleRate:    s->sampleRate = opt; return 0;
        case effGetEffectName:    copyString (ptr, "Carrageenan Test VST2", 64); return 1;
        case effGetProductString: copyString (ptr, "Carrageenan Test VST2", 64); return 1;
        case effGetVendorString:  copyString (ptr, "Carrageenan Tests", 64); return 1;
        case effGetVendorVersion: return 100;
        case effGetVstVersion:    return 2400;
        case effGetPlugCategory:  return kPlugCategSynth;
        case effGetParamName:     copyString (ptr, "Level", 8); return 0;
        case effGetParamLabel:    copyString (ptr, "", 8); return 0;
        case effGetParamDisplay:  { char buf[16]; std::snprintf (buf, sizeof (buf), "%.2f", s->level); copyString (ptr, buf, 8); return 0; }
        case effGetProgramName:   copyString (ptr, "Default", 24); return 0;
        case effCanDo:
        {
            const char* what = static_cast<const char*> (ptr);
            if (what != nullptr && (std::strcmp (what, "receiveVstEvents") == 0 || std::strcmp (what, "receiveVstMidiEvent") == 0))
                return 1;
            return 0;
        }
        case effProcessEvents:
        {
            auto* events = static_cast<VstEvents*> (ptr);
            for (int i = 0; i < events->numEvents; ++i)
            {
                if (events->events[i]->type != kVstMidiType)
                    continue;
                auto* m = reinterpret_cast<VstMidiEvent*> (events->events[i]);
                const int status = m->midiData[0] & 0xf0;
                if (status == 0x90 && m->midiData[2] > 0)
                    s->note = m->midiData[1];
                else if (status == 0x80 || (status == 0x90 && m->midiData[2] == 0))
                    if (m->midiData[1] == s->note)
                        s->note = -1;
            }
            return 1;
        }
        case effGetChunk:
            s->chunk[0] = 1234.0f;   // marker so the test can tell a real chunk came back
            s->chunk[1] = s->level;
            *static_cast<void**> (ptr) = s->chunk;
            return (t_fstPtrInt) sizeof (s->chunk);
        case effSetChunk:
            if (value >= (t_fstPtrInt) sizeof (s->chunk))
            {
                const float* data = static_cast<const float*> (ptr);
                if (data[0] == 1234.0f)
                    s->level = data[1];
            }
            return 0;
        default:
            return 0;
    }
}

void setParameter (AEffect* e, int index, float v) { if (index == 0) self (e)->level = v; }
float getParameter (AEffect* e, int index)         { return index == 0 ? self (e)->level : 0.0f; }

void processReplacing (AEffect* e, float** /*inputs*/, float** outputs, int frames)
{
    auto* s = self (e);
    const double freq = s->note >= 0 ? 440.0 * std::pow (2.0, (s->note - 69) / 12.0) : 0.0;
    for (int i = 0; i < frames; ++i)
    {
        float v = 0.0f;
        if (s->note >= 0)
        {
            v = s->level * (float) std::sin (s->phase);
            s->phase += 2.0 * 3.14159265358979 * freq / s->sampleRate;
            if (s->phase > 6.28318530717959) s->phase -= 6.28318530717959;
        }
        outputs[0][i] = v;
        outputs[1][i] = v;
    }
}

void process (AEffect* e, float** in, float** out, int frames) { processReplacing (e, in, out, frames); }
} // namespace

TESTVST_EXPORT AEffect* VSTPluginMain (audioMasterCallback /*host*/)
{
    auto* s = new (std::nothrow) TestSynth();
    if (s == nullptr)
        return nullptr;
    auto& e = s->effect;
    e.magic = 0x56737450;   // 'VstP'
    e.dispatcher = dispatcher;
    e.process = process;
    e.setParameter = setParameter;
    e.getParameter = getParameter;
    e.processReplacing = processReplacing;
    e.numPrograms = 1;
    e.numParams = 1;
    e.numInputs = 0;
    e.numOutputs = 2;
    e.flags = effFlagsCanReplacing | effFlagsIsSynth | effFlagsProgramChunks;
    e.object = s;
    e.uniqueID = 0x43617254;   // 'CarT'
    e.version = 100;
    return &e;
}
