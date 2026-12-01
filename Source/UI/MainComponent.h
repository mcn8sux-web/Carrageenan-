#pragma once
#include "Views.h"

namespace carrageenan
{

class MainComponent : public juce::Component,
                      private juce::Timer,
                      private juce::ChangeListener
{
public:
    explicit MainComponent (Engine&);
    ~MainComponent() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    bool keyStateChanged (bool isKeyDown) override;

    void saveAndQuit();
    std::function<void (const juce::String&)> onTitleChange;

private:
    void timerCallback() override;
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void showView (int index);
    void refreshAll();
    void showFileMenu();
    void showPluginsMenu();
    void openSong();
    void saveSong (bool saveAs);
    void updateTransportButtons();

    Engine& engine;
    PluginWindows windows;
    AppContext ctx;
    CarrageenanLook look;

    // top bar
    juce::Label logo;
    juce::TextButton fileButton { "File" }, pluginsButton { "Plugins" }, exportButton { "Export" };
    juce::TextButton undoButton { "Undo" }, redoButton { "Redo" };
    void doUndo (bool redo);
    juce::String flashMessage;
    juce::int64 flashUntil = 0;
    juce::TextButton tabs[4];
    juce::TextButton toStart, stopButton, playButton, recordButton, loopButton, clickButton { "Click" };
    juce::Label position, bpmLabel;
    juce::Slider bpm;
    juce::TextButton keyButton;
    void updateKeyButton();
    juce::TextButton deviceButton;

    // views
    std::unique_ptr<ArrangeView> arrange;
    std::unique_ptr<MixerView> mixer;
    std::unique_ptr<PianoRollView> pianoRoll;
    std::unique_ptr<StepView> stepView;
    View* current = nullptr;
    int currentIndex = 0;
    int lastSelectedTrack = -1;

    // bottom
    juce::MidiKeyboardComponent keyboard;
    juce::Label status;
    int octave = 4;              // laptop keys start at C3 (MIDI 60 = octave 5 in JUCE's numbering minus 1)
    float keyVelocity = 0.8f;
    std::set<int> heldNotes;

    std::unique_ptr<juce::FileChooser> chooser;
    juce::TooltipWindow tooltips { this, 600 };
};

} // namespace carrageenan
