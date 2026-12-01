#include "BuiltinPlugins.h"

namespace carrageenan
{

// ============================================================================
//  Base class
// ============================================================================
juce::AudioProcessor::BusesProperties BuiltinProcessor::busesFor (bool isInstrument)
{
    BusesProperties b;
    if (! isInstrument)
        b = b.withInput ("Input", juce::AudioChannelSet::stereo(), true);
    return b.withOutput ("Output", juce::AudioChannelSet::stereo(), true);
}

BuiltinProcessor::BuiltinProcessor (const juce::String& id, const juce::String& name, bool isInstrument)
    : juce::AudioPluginInstance (busesFor (isInstrument)), pluginId (id), displayName (name), instrument (isInstrument)
{
}

void BuiltinProcessor::fillInPluginDescription (juce::PluginDescription& d) const
{
    d.name = displayName;
    d.descriptiveName = displayName;
    d.pluginFormatName = formatName();
    d.category = instrument ? "Instrument" : "Effect";
    d.manufacturerName = "Carrageenan";
    d.version = "1.0";
    d.fileOrIdentifier = "builtin:" + pluginId;
    d.uniqueId = d.deprecatedUid = pluginId.hashCode();
    d.isInstrument = instrument;
    d.numInputChannels = instrument ? 0 : 2;
    d.numOutputChannels = 2;
}

juce::AudioParameterFloat* BuiltinProcessor::addFloat (const juce::String& id, const juce::String& name,
                                                       float min, float max, float def, float skewCentre)
{
    juce::NormalisableRange<float> range (min, max);
    if (skewCentre > min && skewCentre < max)
        range.setSkewForCentre (skewCentre);
    auto* p = new juce::AudioParameterFloat (juce::ParameterID { id, 1 }, name, range, def);
    addHostedParameter (std::unique_ptr<HostedParameter> (p));
    return p;
}

juce::AudioParameterChoice* BuiltinProcessor::addChoice (const juce::String& id, const juce::String& name,
                                                         const juce::StringArray& choices, int def)
{
    auto* p = new juce::AudioParameterChoice (juce::ParameterID { id, 1 }, name, choices, def);
    addHostedParameter (std::unique_ptr<HostedParameter> (p));
    return p;
}

void BuiltinProcessor::getStateInformation (juce::MemoryBlock& mb)
{
    juce::XmlElement xml ("CarrageenanBuiltin");
    xml.setAttribute ("id", pluginId);
    for (auto* p : getParameters())
        if (auto* wp = dynamic_cast<juce::AudioProcessorParameterWithID*> (p))
            xml.setAttribute (wp->paramID, (double) p->getValue());
    copyXmlToBinary (xml, mb);
}

void BuiltinProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
        for (auto* p : getParameters())
            if (auto* wp = dynamic_cast<juce::AudioProcessorParameterWithID*> (p))
                if (xml->hasAttribute (wp->paramID))
                    p->setValueNotifyingHost ((float) xml->getDoubleAttribute (wp->paramID));
}

double BuiltinProcessor::currentBpm() const
{
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
            if (auto bpm = pos->getBpm())
                return *bpm;
    return 120.0;
}

// ============================================================================
//  Simple Synth (also used for "Simple Keys" and "Pad" with other defaults)
// ============================================================================
namespace
{
struct SynthParams
{
    juce::AudioParameterChoice* wave = nullptr;
    juce::AudioParameterFloat *detune = nullptr, *attack = nullptr, *decay = nullptr, *sustain = nullptr, *release = nullptr;
};

struct AnySound : juce::SynthesiserSound
{
    bool appliesToNote (int) override { return true; }
    bool appliesToChannel (int) override { return true; }
};

static inline float polyBlep (double t, double dt)
{
    if (t < dt) { t /= dt; return (float) (t + t - t * t - 1.0); }
    if (t > 1.0 - dt) { t = (t - 1.0) / dt; return (float) (t * t + t + t + 1.0); }
    return 0.0f;
}

class SynthVoice : public juce::SynthesiserVoice
{
public:
    explicit SynthVoice (SynthParams& p) : params (p) {}
    bool canPlaySound (juce::SynthesiserSound*) override { return true; }

    void startNote (int note, float vel, juce::SynthesiserSound*, int) override
    {
        freq = juce::MidiMessage::getMidiNoteInHertz (note);
        velocity = vel;
        phase1 = phase2 = phaseSub = modPhase = modTime = 0.0;
        juce::ADSR::Parameters a { params.attack->get(), params.decay->get(), params.sustain->get(), params.release->get() };
        adsr.setSampleRate (getSampleRate());
        adsr.setParameters (a);
        adsr.noteOn();
    }

    void stopNote (float, bool allowTailOff) override
    {
        if (allowTailOff) adsr.noteOff();
        else { adsr.reset(); clearCurrentNote(); }
    }

    void pitchWheelMoved (int) override {}
    void controllerMoved (int, int) override {}

    void renderNextBlock (juce::AudioBuffer<float>& out, int start, int num) override
    {
        if (! isVoiceActive())
            return;
        const double sr = getSampleRate();
        const double cents = params.detune->get();
        const double f1 = freq * std::pow (2.0, cents / 1200.0), f2 = freq * std::pow (2.0, -cents / 1200.0);
        const double dt1 = f1 / sr, dt2 = f2 / sr, dtSub = freq * 0.5 / sr, dtMod = freq * 2.0 / sr;
        const int wave = params.wave->getIndex();

        for (int i = 0; i < num; ++i)
        {
            float s = 0.0f;
            switch (wave)
            {
                case 0: // Saw (2 detuned)
                    s = (float) (2.0 * phase1 - 1.0) - polyBlep (phase1, dt1)
                      + (float) (2.0 * phase2 - 1.0) - polyBlep (phase2, dt2);
                    s *= 0.5f; break;
                case 1: // Square
                {
                    auto sq = [] (double ph, double dt) { float v = ph < 0.5 ? 1.0f : -1.0f;
                        v += polyBlep (ph, dt); v -= polyBlep (std::fmod (ph + 0.5, 1.0), dt); return v; };
                    s = 0.5f * (sq (phase1, dt1) + sq (phase2, dt2)); break;
                }
                case 2: // Saw + sub (EBM bass)
                    s = 0.6f * ((float) (2.0 * phase1 - 1.0) - polyBlep (phase1, dt1))
                      + 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * phaseSub); break;
                case 3: // FM keys
                {
                    const double env = std::exp (-modTime * 6.0);
                    s = (float) std::sin (juce::MathConstants<double>::twoPi * phase1
                                          + 2.5 * env * std::sin (juce::MathConstants<double>::twoPi * modPhase));
                    break;
                }
                default: // Sine
                    s = (float) std::sin (juce::MathConstants<double>::twoPi * phase1); break;
            }

            phase1 += dt1; if (phase1 >= 1.0) phase1 -= 1.0;
            phase2 += dt2; if (phase2 >= 1.0) phase2 -= 1.0;
            phaseSub += dtSub; if (phaseSub >= 1.0) phaseSub -= 1.0;
            modPhase += dtMod; if (modPhase >= 1.0) modPhase -= 1.0;
            modTime += 1.0 / sr;

            const float v = s * adsr.getNextSample() * velocity * 0.3f;
            for (int ch = 0; ch < out.getNumChannels(); ++ch)
                out.addSample (ch, start + i, v);
        }
        if (! adsr.isActive())
            clearCurrentNote();
    }

private:
    SynthParams& params;
    juce::ADSR adsr;
    double freq = 440.0, phase1 = 0, phase2 = 0, phaseSub = 0, modPhase = 0, modTime = 0;
    float velocity = 1.0f;
};

class SimpleSynth : public BuiltinProcessor
{
public:
    SimpleSynth (const juce::String& id, const juce::String& name, int defWave, float defAttack, float defRelease, float defCutoff)
        : BuiltinProcessor (id, name, true)
    {
        p.wave = addChoice ("wave", "Wave", { "Saw", "Square", "Saw + Sub", "FM Keys", "Sine" }, defWave);
        p.detune = addFloat ("detune", "Detune (cents)", 0.0f, 50.0f, defWave == 3 ? 0.0f : 8.0f);
        p.attack = addFloat ("attack", "Attack (s)", 0.001f, 4.0f, defAttack, 0.2f);
        p.decay = addFloat ("decay", "Decay (s)", 0.01f, 4.0f, 0.4f, 0.5f);
        p.sustain = addFloat ("sustain", "Sustain", 0.0f, 1.0f, defWave == 3 ? 0.3f : 0.7f);
        p.release = addFloat ("release", "Release (s)", 0.01f, 6.0f, defRelease, 0.5f);
        cutoff = addFloat ("cutoff", "Filter cutoff (Hz)", 40.0f, 18000.0f, defCutoff, 1000.0f);
        resonance = addFloat ("resonance", "Filter resonance", 0.0f, 0.9f, 0.2f);
        volume = addFloat ("volume", "Volume (dB)", -36.0f, 6.0f, 0.0f);
        for (int i = 0; i < 12; ++i)
            synth.addVoice (new SynthVoice (p));
        synth.addSound (new AnySound());
    }

    void prepareToPlay (double sr, int block) override
    {
        synth.allNotesOff (0, false);
        synth.setCurrentPlaybackSampleRate (sr);
        filter.prepare ({ sr, (juce::uint32) block, 2 });
        filter.setMode (juce::dsp::LadderFilterMode::LPF24);
        // Set the current knob values before resetting, so the filter doesn't glide in from its
        // default on the first block (that made the first render differ from later ones)
        filter.setCutoffFrequencyHz (cutoff->get());
        filter.setResonance (resonance->get());
        filter.reset();
    }
    void releaseResources() override {}

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override
    {
        buffer.clear();
        synth.renderNextBlock (buffer, midi, 0, buffer.getNumSamples());
        filter.setCutoffFrequencyHz (cutoff->get());
        filter.setResonance (resonance->get());
        juce::dsp::AudioBlock<float> block (buffer);
        auto stereo = block.getSubsetChannelBlock (0, juce::jmin<size_t> (2, block.getNumChannels()));
        filter.process (juce::dsp::ProcessContextReplacing<float> (stereo));
        buffer.applyGain (juce::Decibels::decibelsToGain (volume->get()));
    }

private:
    SynthParams p;
    juce::AudioParameterFloat *cutoff, *resonance, *volume;
    juce::Synthesiser synth;
    juce::dsp::LadderFilter<float> filter;
};

// ============================================================================
//  Drum Machine: synthesised kit mapped to General MIDI drum notes
// ============================================================================
class DrumMachine : public BuiltinProcessor
{
public:
    DrumMachine() : BuiltinProcessor ("drums", "Drum Machine", true)
    {
        kit = addChoice ("kit", "Kit", { "808-ish", "Industrial", "80s Machine" }, 0);
        kickDecay = addFloat ("kickDecay", "Kick length", 0.05f, 1.5f, 0.45f);
        snareTone = addFloat ("snareTone", "Snare noise", 0.0f, 1.0f, 0.6f);
        hatDecay = addFloat ("hatDecay", "Hat length", 0.01f, 0.5f, 0.05f);
        drive = addFloat ("drive", "Drive", 1.0f, 20.0f, 1.0f, 4.0f);
        volume = addFloat ("volume", "Volume (dB)", -36.0f, 6.0f, 0.0f);
    }

    void prepareToPlay (double sr, int) override { sampleRate = sr; reset(); }
    void releaseResources() override {}
    // Same noise every render, so a frozen/exported drum track sounds exactly like playback
    void reset() override { for (auto& v : voices) v.active = false; rng.setSeed (0x5eed); }

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override
    {
        buffer.clear();
        int pos = 0;
        for (const auto meta : midi)
        {
            render (buffer, pos, meta.samplePosition - pos);
            pos = meta.samplePosition;
            auto m = meta.getMessage();
            if (m.isNoteOn())
                trigger (m.getNoteNumber(), m.getFloatVelocity());
        }
        render (buffer, pos, buffer.getNumSamples() - pos);
        buffer.applyGain (juce::Decibels::decibelsToGain (volume->get()));
    }

private:
    enum Kind { kick, snare, clap, closedHat, openHat, tom, numKinds };
    struct Voice { bool active = false; double t = 0; float vel = 1; float lp = 0, bp = 0; float tomFreq = 110; };
    Voice voices[numKinds];
    juce::Random rng;
    double sampleRate = 44100;
    juce::AudioParameterChoice* kit;
    juce::AudioParameterFloat *kickDecay, *snareTone, *hatDecay, *drive, *volume;

    void trigger (int note, float vel)
    {
        int k = tom;
        switch (note)
        {
            case 35: case 36: k = kick; break;
            case 37: case 38: case 40: k = snare; break;
            case 39: k = clap; break;
            case 42: case 44: k = closedHat; break;
            case 46: k = openHat; break;
            default: k = tom; break;
        }
        if (k == closedHat) voices[openHat].active = false; // choke
        auto& v = voices[k];
        v.active = true; v.t = 0; v.vel = vel; v.lp = v.bp = 0;
        v.tomFreq = (float) juce::jlimit (60.0, 220.0, 80.0 + (note - 41) * 12.0);
    }

    void render (juce::AudioBuffer<float>& buf, int start, int num)
    {
        if (num <= 0) return;
        const int kitIndex = kit->getIndex();
        const float drv = drive->get() * (kitIndex == 1 ? 3.0f : 1.0f);
        const float dt = (float) (1.0 / sampleRate);
        for (int i = 0; i < num; ++i)
        {
            float out = 0.0f;
            for (int k = 0; k < numKinds; ++k)
            {
                auto& v = voices[k];
                if (! v.active) continue;
                const float t = (float) v.t;
                float s = 0.0f;
                const float noise = rng.nextFloat() * 2.0f - 1.0f;
                switch (k)
                {
                    case kick:
                    {
                        const float f = 45.0f + 140.0f * std::exp (-t * (kitIndex == 2 ? 20.0f : 35.0f));
                        v.lp += f * dt; if (v.lp > 1.0f) v.lp -= 1.0f;
                        s = std::sin (juce::MathConstants<float>::twoPi * v.lp) * std::exp (-t / kickDecay->get())
                          + 0.3f * noise * std::exp (-t * 400.0f);
                        if (t > kickDecay->get() * 6) v.active = false;
                        break;
                    }
                    case snare:
                    {
                        v.bp += 0.35f * (noise - v.bp);
                        const float hp = noise - v.bp;
                        s = 0.5f * std::sin (juce::MathConstants<float>::twoPi * 185.0f * t) * std::exp (-t * 25.0f)
                          + snareTone->get() * hp * std::exp (-t * (kitIndex == 2 ? 7.0f : 14.0f));
                        if (t > 0.8f) v.active = false;
                        break;
                    }
                    case clap:
                    {
                        const float burst = (t < 0.03f) ? std::exp (-std::fmod (t, 0.01f) * 300.0f) : std::exp (-(t - 0.03f) * 14.0f);
                        v.bp += 0.5f * (noise - v.bp);
                        s = (noise - v.bp) * burst;
                        if (t > 0.6f) v.active = false;
                        break;
                    }
                    case closedHat:
                    case openHat:
                    {
                        v.lp += 0.7f * (noise - v.lp);
                        const float hp = noise - v.lp;
                        const float len = k == closedHat ? hatDecay->get() : hatDecay->get() * 8.0f;
                        s = 0.6f * hp * std::exp (-t / len);
                        if (t > len * 8) v.active = false;
                        break;
                    }
                    default:
                    {
                        const float f = v.tomFreq * (1.0f + 0.5f * std::exp (-t * 20.0f));
                        v.lp += f * dt; if (v.lp > 1.0f) v.lp -= 1.0f;
                        s = std::sin (juce::MathConstants<float>::twoPi * v.lp) * std::exp (-t * 7.0f);
                        if (t > 1.0f) v.active = false;
                        break;
                    }
                }
                out += s * v.vel;
                v.t += dt;
            }
            if (drv > 1.01f) out = std::tanh (out * drv) / std::tanh (drv);
            out *= 0.7f;
            for (int ch = 0; ch < buf.getNumChannels(); ++ch)
                buf.addSample (ch, start + i, out);
        }
    }
};

// ============================================================================
//  Effects
// ============================================================================
class ReverbFx : public BuiltinProcessor
{
public:
    ReverbFx() : BuiltinProcessor ("reverb", "Reverb", false)
    {
        size = addFloat ("size", "Room size", 0.0f, 1.0f, 0.6f);
        damp = addFloat ("damping", "Damping", 0.0f, 1.0f, 0.4f);
        width = addFloat ("width", "Width", 0.0f, 1.0f, 1.0f);
        mix = addFloat ("mix", "Mix", 0.0f, 1.0f, 0.25f);
    }
    void prepareToPlay (double sr, int block) override { reverb.prepare ({ sr, (juce::uint32) block, 2 }); reverb.reset(); }
    void releaseResources() override {}
    void processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer&) override
    {
        juce::dsp::Reverb::Parameters p;
        p.roomSize = size->get(); p.damping = damp->get(); p.width = width->get();
        p.wetLevel = mix->get(); p.dryLevel = 1.0f - mix->get() * 0.5f;
        reverb.setParameters (p);
        juce::dsp::AudioBlock<float> block (b);
        reverb.process (juce::dsp::ProcessContextReplacing<float> (block));
    }
private:
    juce::dsp::Reverb reverb;
    juce::AudioParameterFloat *size, *damp, *width, *mix;
};

class DelayFx : public BuiltinProcessor
{
public:
    DelayFx() : BuiltinProcessor ("delay", "Delay (tempo synced)", false)
    {
        time = addChoice ("time", "Time", { "1/4", "1/8", "1/8 dotted", "1/16", "1/4 dotted", "1/2" }, 2);
        feedback = addFloat ("feedback", "Feedback", 0.0f, 0.95f, 0.35f);
        mix = addFloat ("mix", "Mix", 0.0f, 1.0f, 0.25f);
        pingPong = addChoice ("pingpong", "Ping-pong", { "Off", "On" }, 1);
    }
    void prepareToPlay (double sr, int) override
    {
        sampleRate = sr;
        for (auto& l : lines) l.assign ((size_t) (sr * 4.0) + 1, 0.0f);
        writePos = 0;
    }
    void releaseResources() override {}
    void processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer&) override
    {
        static const double beats[] = { 1.0, 0.5, 0.75, 0.25, 1.5, 2.0 };
        const double secs = beats[time->getIndex()] * 60.0 / currentBpm();
        const int d = juce::jlimit (1, (int) lines[0].size() - 1, (int) (secs * sampleRate));
        const int len = (int) lines[0].size();
        const float fb = feedback->get(), wet = mix->get();
        const bool pp = pingPong->getIndex() == 1 && b.getNumChannels() > 1;
        auto* L = b.getWritePointer (0);
        auto* R = b.getNumChannels() > 1 ? b.getWritePointer (1) : nullptr;
        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            const int rp = (writePos - d + len) % len;
            const float dl = lines[0][(size_t) rp], dr = lines[1][(size_t) rp];
            const float inL = L[i], inR = R ? R[i] : inL;
            if (pp) { lines[0][(size_t) writePos] = 0.5f * (inL + inR) + dr * fb; lines[1][(size_t) writePos] = dl * fb; }
            else    { lines[0][(size_t) writePos] = inL + dl * fb; lines[1][(size_t) writePos] = inR + dr * fb; }
            L[i] = inL + dl * wet;
            if (R) R[i] = inR + dr * wet;
            writePos = (writePos + 1) % len;
        }
    }
private:
    std::vector<float> lines[2];
    int writePos = 0;
    double sampleRate = 44100;
    juce::AudioParameterChoice *time, *pingPong;
    juce::AudioParameterFloat *feedback, *mix;
};

class CompressorFx : public BuiltinProcessor
{
public:
    CompressorFx() : BuiltinProcessor ("compressor", "Compressor", false)
    {
        threshold = addFloat ("threshold", "Threshold (dB)", -60.0f, 0.0f, -18.0f);
        ratio = addFloat ("ratio", "Ratio", 1.0f, 20.0f, 3.0f, 4.0f);
        attack = addFloat ("attack", "Attack (ms)", 0.1f, 100.0f, 10.0f, 10.0f);
        release = addFloat ("release", "Release (ms)", 10.0f, 1000.0f, 120.0f, 150.0f);
        makeup = addFloat ("makeup", "Make-up gain (dB)", 0.0f, 24.0f, 3.0f);
    }
    void prepareToPlay (double sr, int block) override { comp.prepare ({ sr, (juce::uint32) block, 2 }); comp.reset(); }
    void releaseResources() override {}
    void processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer&) override
    {
        comp.setThreshold (threshold->get()); comp.setRatio (ratio->get());
        comp.setAttack (attack->get()); comp.setRelease (release->get());
        juce::dsp::AudioBlock<float> block (b);
        comp.process (juce::dsp::ProcessContextReplacing<float> (block));
        b.applyGain (juce::Decibels::decibelsToGain (makeup->get()));
    }
private:
    juce::dsp::Compressor<float> comp;
    juce::AudioParameterFloat *threshold, *ratio, *attack, *release, *makeup;
};

class EqFx : public BuiltinProcessor
{
public:
    EqFx() : BuiltinProcessor ("eq", "EQ", false)
    {
        hp = addFloat ("hp", "High-pass (Hz)", 20.0f, 500.0f, 20.0f, 100.0f);
        low = addFloat ("low", "Low shelf 100 Hz (dB)", -15.0f, 15.0f, 0.0f);
        midFreq = addFloat ("midFreq", "Mid frequency (Hz)", 150.0f, 8000.0f, 1000.0f, 1000.0f);
        mid = addFloat ("mid", "Mid gain (dB)", -15.0f, 15.0f, 0.0f);
        high = addFloat ("high", "High shelf 8 kHz (dB)", -15.0f, 15.0f, 0.0f);
    }
    void prepareToPlay (double sr, int) override { sampleRate = sr; for (auto& ch : filters) for (auto& f : ch) f.reset(); lastKey = -1; }
    void releaseResources() override {}
    void processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer&) override
    {
        const float key = hp->get() + low->get() * 7 + midFreq->get() * 13 + mid->get() * 17 + high->get() * 19;
        if (key != lastKey)
        {
            lastKey = key;
            using C = juce::dsp::IIR::Coefficients<float>;
            auto c0 = C::makeHighPass (sampleRate, hp->get());
            auto c1 = C::makeLowShelf (sampleRate, 100.0, 0.7f, juce::Decibels::decibelsToGain (low->get()));
            auto c2 = C::makePeakFilter (sampleRate, midFreq->get(), 0.9f, juce::Decibels::decibelsToGain (mid->get()));
            auto c3 = C::makeHighShelf (sampleRate, 8000.0, 0.7f, juce::Decibels::decibelsToGain (high->get()));
            for (auto& ch : filters) { *ch[0].coefficients = *c0; *ch[1].coefficients = *c1; *ch[2].coefficients = *c2; *ch[3].coefficients = *c3; }
        }
        for (int ch = 0; ch < juce::jmin (2, b.getNumChannels()); ++ch)
        {
            auto* d = b.getWritePointer (ch);
            for (int i = 0; i < b.getNumSamples(); ++i)
            {
                float s = d[i];
                if (hp->get() > 21.0f) s = filters[ch][0].processSample (s);
                for (int f = 1; f < 4; ++f) s = filters[ch][f].processSample (s);
                d[i] = s;
            }
        }
    }
private:
    juce::dsp::IIR::Filter<float> filters[2][4];
    double sampleRate = 44100;
    float lastKey = -1;
    juce::AudioParameterFloat *hp, *low, *midFreq, *mid, *high;
};

class DistortionFx : public BuiltinProcessor
{
public:
    DistortionFx() : BuiltinProcessor ("distortion", "Distortion", false)
    {
        drive = addFloat ("drive", "Drive (dB)", 0.0f, 40.0f, 12.0f);
        tone = addFloat ("tone", "Tone (Hz)", 500.0f, 16000.0f, 6000.0f, 3000.0f);
        mix = addFloat ("mix", "Mix", 0.0f, 1.0f, 1.0f);
        output = addFloat ("output", "Output (dB)", -24.0f, 6.0f, -6.0f);
    }
    void prepareToPlay (double sr, int) override { sampleRate = sr; lp[0] = lp[1] = 0; }
    void releaseResources() override {}
    void processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer&) override
    {
        const float g = juce::Decibels::decibelsToGain (drive->get());
        const float a = (float) (1.0 - std::exp (-juce::MathConstants<double>::twoPi * tone->get() / sampleRate));
        const float w = mix->get(), outG = juce::Decibels::decibelsToGain (output->get());
        for (int ch = 0; ch < juce::jmin (2, b.getNumChannels()); ++ch)
        {
            auto* d = b.getWritePointer (ch);
            for (int i = 0; i < b.getNumSamples(); ++i)
            {
                const float wetS = std::tanh (d[i] * g);
                lp[ch] += a * (wetS - lp[ch]);
                d[i] = (d[i] * (1.0f - w) + lp[ch] * w) * outG;
            }
        }
    }
private:
    double sampleRate = 44100;
    float lp[2] {};
    juce::AudioParameterFloat *drive, *tone, *mix, *output;
};

class ChorusFx : public BuiltinProcessor
{
public:
    ChorusFx() : BuiltinProcessor ("chorus", "Chorus", false)
    {
        rate = addFloat ("rate", "Rate (Hz)", 0.05f, 5.0f, 0.6f, 1.0f);
        depth = addFloat ("depth", "Depth", 0.0f, 1.0f, 0.35f);
        mix = addFloat ("mix", "Mix", 0.0f, 1.0f, 0.5f);
    }
    void prepareToPlay (double sr, int block) override { chorus.prepare ({ sr, (juce::uint32) block, 2 }); chorus.reset(); }
    void releaseResources() override {}
    void processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer&) override
    {
        chorus.setRate (rate->get()); chorus.setDepth (depth->get()); chorus.setMix (mix->get());
        chorus.setCentreDelay (8.0f); chorus.setFeedback (0.0f);
        juce::dsp::AudioBlock<float> block (b);
        chorus.process (juce::dsp::ProcessContextReplacing<float> (block));
    }
private:
    juce::dsp::Chorus<float> chorus;
    juce::AudioParameterFloat *rate, *depth, *mix;
};

class BitcrusherFx : public BuiltinProcessor
{
public:
    BitcrusherFx() : BuiltinProcessor ("bitcrusher", "Bitcrusher", false)
    {
        bits = addFloat ("bits", "Bits", 2.0f, 16.0f, 8.0f);
        down = addFloat ("down", "Sample-rate reduction", 1.0f, 32.0f, 4.0f, 6.0f);
        mix = addFloat ("mix", "Mix", 0.0f, 1.0f, 1.0f);
    }
    void prepareToPlay (double, int) override { counter = 0; held[0] = held[1] = 0; }
    void releaseResources() override {}
    void processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer&) override
    {
        const float steps = std::pow (2.0f, bits->get() - 1.0f);
        const int hold = juce::jmax (1, (int) down->get());
        const float w = mix->get();
        const int nch = juce::jmin (2, b.getNumChannels());
        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            if (counter++ % hold == 0)
                for (int ch = 0; ch < nch; ++ch)
                    held[ch] = std::round (b.getSample (ch, i) * steps) / steps;
            for (int ch = 0; ch < nch; ++ch)
                b.setSample (ch, i, b.getSample (ch, i) * (1 - w) + held[ch] * w);
        }
    }
private:
    juce::int64 counter = 0;
    float held[2] {};
    juce::AudioParameterFloat *bits, *down, *mix;
};

class LimiterFx : public BuiltinProcessor
{
public:
    LimiterFx() : BuiltinProcessor ("limiter", "Limiter", false)
    {
        threshold = addFloat ("threshold", "Threshold (dB)", -24.0f, 0.0f, -1.0f);
        release = addFloat ("release", "Release (ms)", 1.0f, 500.0f, 80.0f, 80.0f);
    }
    void prepareToPlay (double sr, int block) override { limiter.prepare ({ sr, (juce::uint32) block, 2 }); limiter.reset(); }
    void releaseResources() override {}
    void processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer&) override
    {
        limiter.setThreshold (threshold->get()); limiter.setRelease (release->get());
        juce::dsp::AudioBlock<float> block (b);
        limiter.process (juce::dsp::ProcessContextReplacing<float> (block));
    }
private:
    juce::dsp::Limiter<float> limiter;
    juce::AudioParameterFloat *threshold, *release;
};

} // namespace

// ============================================================================
//  Factory
// ============================================================================
const std::vector<BuiltinInfo>& builtinList()
{
    static const std::vector<BuiltinInfo> list {
        { "synth",      "Simple Synth",  true,  "Two detuned saws through a filter. Light on CPU." },
        { "bass",       "Seq Bass",      true,  "Saw + sub oscillator, short and punchy for EBM / industrial lines." },
        { "keys",       "Simple Keys",   true,  "Electric-piano style FM keys." },
        { "pad",        "Pad",           true,  "Slow, soft square pad for darkwave / synthpop." },
        { "drums",      "Drum Machine",  true,  "Synthesised kick, snare, clap, hats and toms (GM drum notes)." },
        { "eq",         "EQ",            false, "High-pass plus three bands." },
        { "compressor", "Compressor",    false, "Evens out levels." },
        { "reverb",     "Reverb",        false, "Room to hall." },
        { "delay",      "Delay (tempo synced)", false, "Echoes locked to the song tempo, optional ping-pong." },
        { "chorus",     "Chorus",        false, "80s width for bass, guitars and pads." },
        { "distortion", "Distortion",    false, "From warm saturation to industrial grit." },
        { "bitcrusher", "Bitcrusher",    false, "Lo-fi / chiptune crunch." },
        { "limiter",    "Limiter",       false, "Stops peaks going over the threshold." },
    };
    return list;
}

juce::PluginDescription describeBuiltin (const BuiltinInfo& info)
{
    if (auto p = createBuiltin (info.id))
        return p->getPluginDescription();
    return {};
}

bool isBuiltinDescription (const juce::PluginDescription& d)
{
    return d.pluginFormatName == BuiltinProcessor::formatName() || d.fileOrIdentifier.startsWith ("builtin:");
}

std::unique_ptr<juce::AudioPluginInstance> createBuiltin (const juce::String& idOrIdentifier)
{
    const auto id = idOrIdentifier.fromFirstOccurrenceOf ("builtin:", false, false).isNotEmpty()
                        ? idOrIdentifier.fromFirstOccurrenceOf ("builtin:", false, false) : idOrIdentifier;
    if (id == "synth")      return std::make_unique<SimpleSynth> ("synth", "Simple Synth", 0, 0.005f, 0.3f, 6000.0f);
    if (id == "bass")       return std::make_unique<SimpleSynth> ("bass", "Seq Bass", 2, 0.002f, 0.08f, 900.0f);
    if (id == "keys")       return std::make_unique<SimpleSynth> ("keys", "Simple Keys", 3, 0.002f, 0.6f, 12000.0f);
    if (id == "pad")        return std::make_unique<SimpleSynth> ("pad", "Pad", 1, 0.8f, 2.0f, 2500.0f);
    if (id == "drums")      return std::make_unique<DrumMachine>();
    if (id == "eq")         return std::make_unique<EqFx>();
    if (id == "compressor") return std::make_unique<CompressorFx>();
    if (id == "reverb")     return std::make_unique<ReverbFx>();
    if (id == "delay")      return std::make_unique<DelayFx>();
    if (id == "chorus")     return std::make_unique<ChorusFx>();
    if (id == "distortion") return std::make_unique<DistortionFx>();
    if (id == "bitcrusher") return std::make_unique<BitcrusherFx>();
    if (id == "limiter")    return std::make_unique<LimiterFx>();
    return nullptr;
}

} // namespace carrageenan
