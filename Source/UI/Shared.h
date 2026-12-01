#pragma once
#include "Engine/Engine.h"
#include "Engine/BuiltinPlugins.h"
#include "Engine/Sequencer.h"

namespace carrageenan
{

// ---------------------------------------------------------------------------
//  Colours (same palette as the design mockup)
// ---------------------------------------------------------------------------
namespace theme
{
    const juce::Colour bg        { 0xff121418 };
    const juce::Colour panel     { 0xff1a1d23 };
    const juce::Colour panel2    { 0xff22262e };
    const juce::Colour sidebar   { 0xff16191e };
    const juce::Colour border    { 0xff2c313a };
    const juce::Colour border2   { 0xff3a404b };
    const juce::Colour deep      { 0xff0e1013 };
    const juce::Colour text      { 0xffe8eaed };
    const juce::Colour muted     { 0xff9aa3ae };
    const juce::Colour amber     { 0xfff5a524 };
    const juce::Colour amberDark { 0xff2a2416 };
    const juce::Colour green     { 0xff3dd68c };
    const juce::Colour red       { 0xffe5484d };
    const juce::Colour blue      { 0xff4c9aff };
    const juce::Colour purple    { 0xffa78bfa };
}

class CarrageenanLook : public juce::LookAndFeel_V4
{
public:
    CarrageenanLook();
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool over, bool down) override;
    juce::Font getTextButtonFont (juce::TextButton&, int h) override { return juce::FontOptions ((float) juce::jmin (14, h - 10)); }
    void drawLinearSlider (juce::Graphics&, int x, int y, int w, int h, float pos, float minPos, float maxPos,
                           juce::Slider::SliderStyle, juce::Slider&) override;
};

// ---------------------------------------------------------------------------
//  Plugin windows (one per plugin instance)
// ---------------------------------------------------------------------------
class PluginWindows
{
public:
    PluginWindows();
    ~PluginWindows();
    void show (juce::AudioPluginInstance&, const juce::String& title);
    void closeFor (juce::AudioProcessor*);
    void closeAll();
private:
    struct Window;
    juce::OwnedArray<Window> windows;
};

// ---------------------------------------------------------------------------
//  Shared app context handed to every view
// ---------------------------------------------------------------------------
struct AppContext
{
    Engine& engine;
    PluginWindows& windows;
    std::function<void()> refreshAll;                    // rebuild views after tracks change
    std::function<void (int trackId, int clipIndex)> openPianoRoll;
    std::function<void (int trackId)> openSteps;
    int pianoRollTrack = 0, pianoRollClip = -1;
};

// Pop-up menu listing built-in + scanned plugins. Calls back with the chosen description.
void choosePlugin (Engine&, bool instruments, juce::Component* target,
                   std::function<void (const juce::PluginDescription&)> onChosen);

// Loads a plugin and reports errors to the user.
bool loadInstrumentWithFeedback (AppContext&, int trackId, const juce::PluginDescription&);
bool loadEffectWithFeedback (AppContext&, int trackId, int slot, const juce::PluginDescription&);

// Makes buttons/sliders stop stealing keyboard focus, so laptop keys keep playing notes.
void stopStealingFocus (juce::Component&);

juce::String beatsToText (double beats);   // "005.2.1"

// Drum parts don't follow the song key (their notes pick drum sounds, not pitches)
inline bool trackUsesKey (const Track& t)
{
    return t.type == TrackType::instrument
        && ! (t.pattern.enabled && t.pattern.mode == StepPattern::Mode::drums)
        && ! t.instrument.description.name.containsIgnoreCase ("drum");
}

// The song-key menu (top bar): pick a key, or detect it from the song's notes
void showSongKeyMenu (AppContext&, juce::Component* target, std::function<void()> changed);

} // namespace carrageenan
