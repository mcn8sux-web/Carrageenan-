#pragma once
#include "Common.h"

// ============================================================================
//  Built-in instruments and effects, so Carrageenan makes sound on a laptop with
//  no VST3s installed. They behave like any other plugin (same slots, same
//  windows, same saving) and use JUCE's generic editor for their controls.
// ============================================================================

namespace carrageenan
{

class BuiltinProcessor : public juce::AudioPluginInstance
{
public:
    BuiltinProcessor (const juce::String& id, const juce::String& name, bool isInstrument);

    // --- AudioPluginInstance ------------------------------------------------
    void fillInPluginDescription (juce::PluginDescription&) const override;
    const juce::String getName() const override { return displayName; }
    double getTailLengthSeconds() const override { return 2.0; }
    bool acceptsMidi() const override { return instrument; }
    bool producesMidi() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return new juce::GenericAudioProcessorEditor (*this); }
    bool hasEditor() const override { return true; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;
    bool isBusesLayoutSupported (const BusesLayout& l) const override
    {
        return l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
    }

    static juce::String formatName() { return "Built-in"; }
    // Clear echoes, voices and filter memory (called before every export / freeze render)
    void reset() override { if (getSampleRate() > 0) prepareToPlay (getSampleRate(), juce::jmax (32, getBlockSize())); }
    using juce::AudioPluginInstance::processBlock;

protected:
    static BusesProperties busesFor (bool isInstrument);
    juce::AudioParameterFloat* addFloat (const juce::String& id, const juce::String& name,
                                         float min, float max, float def, float skewCentre = 0.0f);
    juce::AudioParameterChoice* addChoice (const juce::String& id, const juce::String& name,
                                           const juce::StringArray& choices, int def);
    double currentBpm() const;

    juce::String pluginId, displayName;
    bool instrument;
};

// Factory ---------------------------------------------------------------------
struct BuiltinInfo { juce::String id, name; bool isInstrument; juce::String blurb; };
const std::vector<BuiltinInfo>& builtinList();
juce::PluginDescription describeBuiltin (const BuiltinInfo&);
std::unique_ptr<juce::AudioPluginInstance> createBuiltin (const juce::String& idOrIdentifier);
bool isBuiltinDescription (const juce::PluginDescription&);

} // namespace carrageenan
