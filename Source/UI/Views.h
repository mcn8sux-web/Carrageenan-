#pragma once
#include "Shared.h"

namespace carrageenan
{

// Base for the four main views.
class View : public juce::Component
{
public:
    explicit View (AppContext& c) : ctx (c) {}
    virtual void refresh() = 0;            // tracks/clips changed: rebuild
    virtual void deleteSelection() {}      // Delete key
    AppContext& ctx;
};

// ---------------------------------------------------------------------------
class ArrangeView : public View, public juce::FileDragAndDropTarget, private juce::Timer, private juce::ScrollBar::Listener
{
public:
    explicit ArrangeView (AppContext&);
    ~ArrangeView() override;
    void refresh() override;
    void deleteSelection() override;
    void resized() override;
    void paint (juce::Graphics&) override;

    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int x, int y) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    // shared with child components
    double pixelsPerBeat = 24.0;
    double scrollBeats = 0.0;
    static constexpr int headerWidth = 230, rowHeight = 84, rulerHeight = 30;
    int xForBeat (double beat) const { return (int) std::round ((beat - scrollBeats) * pixelsPerBeat); }
    double beatForX (int x) const { return scrollBeats + x / pixelsPerBeat; }
    double snap (double beat, bool fine) const;
    void updateScrollRange();

    struct Selection { int trackId = 0; bool midi = false; int index = -1; } selection;
    void repaintLanes();

private:
    void timerCallback() override;
    void scrollBarMoved (juce::ScrollBar*, double) override;

    class Ruler; class Lane; class Header; class Row; class Playhead;
    std::unique_ptr<Ruler> ruler;
    std::unique_ptr<Playhead> playhead;
    juce::Viewport viewport;
    juce::Component rowsHolder;
    juce::OwnedArray<Row> rows;
    juce::TextButton addAudio { "+ Audio track" }, addInstrument { "+ Instrument track" };
    juce::Label dropHint;
    juce::ScrollBar hbar { false };
    juce::TextButton zoomIn { "+" }, zoomOut { "-" }, tunerButton { "Tuner" };
    juce::Label welcome;
    juce::OwnedArray<juce::TextButton> templateButtons;
};

// ---------------------------------------------------------------------------
class MixerView : public View, private juce::Timer
{
public:
    explicit MixerView (AppContext&);
    ~MixerView() override;
    void refresh() override;
    void resized() override;
    void paint (juce::Graphics&) override;
private:
    void timerCallback() override;
    class Strip; class MasterStrip;
    juce::Viewport viewport;
    juce::Component holder;
    juce::OwnedArray<Strip> strips;
    std::unique_ptr<MasterStrip> master;
};

// ---------------------------------------------------------------------------
class PianoRollView : public View, private juce::Timer
{
public:
    explicit PianoRollView (AppContext&);
    ~PianoRollView() override;
    void refresh() override;
    void deleteSelection() override;
    void resized() override;
    void paint (juce::Graphics&) override;

    MidiClip* clip() const;
    Track* track() const;
    double gridBeats() const;
    double pixelsPerBeat = 80.0;
    static constexpr int noteHeight = 14, keysWidth = 56;
    int selectedNote = -1;
    float velocity = 0.8f;
    void previewNote (int pitch);

private:
    void timerCallback() override;
    class Grid; class Keys; class SyncViewport;
    std::unique_ptr<Grid> grid;
    std::unique_ptr<Keys> keys;
    std::unique_ptr<SyncViewport> viewport;
    juce::Label title, hint;
    juce::ComboBox snapBox;
    juce::Slider velocitySlider;
    juce::TextButton quantize { "Quantize" }, zoomIn { "+" }, zoomOut { "-" }, lengthDown { "Clip -1 bar" }, lengthUp { "Clip +1 bar" };
    bool scrolledToNotes = false;
};

// ---------------------------------------------------------------------------
class StepView : public View, private juce::Timer
{
public:
    explicit StepView (AppContext&);
    ~StepView() override;
    void refresh() override;
    void resized() override;
    void paint (juce::Graphics&) override;
private:
    void timerCallback() override;
    Track* track() const;
    class StepButton;
    juce::Label title, hint, swingLabel;
    juce::ToggleButton enabled { "Pattern plays while the song plays" };
    juce::Slider swing;
    juce::TextButton clear { "Clear" }, makeDrums { "Make a Drum Machine track" }, chooseInstrument { "Choose instrument..." };
    juce::OwnedArray<juce::Label> rowNames;
    juce::OwnedArray<juce::Slider> rowNotes;
    juce::OwnedArray<StepButton> steps;
    int lastStep = -1;
};

} // namespace carrageenan
