#include "Views.h"
#include "Dialogs.h"

namespace carrageenan
{

class StepView::StepButton : public juce::Component
{
public:
    StepButton (StepView& o, int r, int s) : owner (o), row (r), step (s) {}
    bool playing = false;
    void paint (juce::Graphics& g) override
    {
        auto* t = owner.track();
        const bool on = t != nullptr && t->pattern.steps[row][step];
        auto r = getLocalBounds().toFloat().reduced (1.0f);
        const auto colour = t ? t->colour : theme::purple;
        g.setColour (on ? colour : ((step / 4) % 2 ? theme::panel : theme::panel2));
        g.fillRoundedRectangle (r, 6.0f);
        g.setColour (playing ? theme::green : on ? colour.brighter (0.4f) : (step % 4 == 0 ? theme::border2 : theme::border));
        g.drawRoundedRectangle (r, 6.0f, playing ? 2.0f : 1.0f);
    }
    void mouseDown (const juce::MouseEvent&) override
    {
        auto* t = owner.track();
        if (t == nullptr) return;
        {
            Engine::ScopedEdit e (owner.ctx.engine, "Steps");
            t->pattern.steps[row][step] = ! t->pattern.steps[row][step];
            paintValue = t->pattern.steps[row][step];
            if (paintValue && ! t->pattern.enabled)
            {
                t->pattern.enabled = true;
                owner.enabled.setToggleState (true, juce::dontSendNotification);
            }
        }
        if (paintValue && ! owner.ctx.engine.playing)
        {
            owner.ctx.engine.selectedTrackId = t->id;
            const int note = t->pattern.rowNotes[row];
            owner.ctx.engine.keyboardState.noteOn (1, note, 0.85f);
            juce::Timer::callAfterDelay (150, [this, note] { owner.ctx.engine.keyboardState.noteOff (1, note, 0.0f); });
        }
        repaint();
    }
    // Drag across steps to paint them on/off
    void mouseDrag (const juce::MouseEvent& m) override
    {
        auto pos = m.getEventRelativeTo (getParentComponent()).getPosition();
        for (auto* b : owner.steps)
            if (b != this && b->row == row && b->getBounds().contains (pos))
            {
                auto* t = owner.track();
                if (t != nullptr && t->pattern.steps[row][b->step] != paintValue)
                {
                    Engine::ScopedEdit e (owner.ctx.engine, {}, false);
                    t->pattern.steps[row][b->step] = paintValue;
                    b->repaint();
                }
            }
    }
    StepView& owner;
    int row, step;
    bool paintValue = true;
};

StepView::StepView (AppContext& c) : View (c)
{
    addAndMakeVisible (title);
    title.setFont (juce::FontOptions (16.0f, juce::Font::bold));
    addAndMakeVisible (hint);
    hint.setColour (juce::Label::textColourId, theme::muted);
    hint.setText ("Click squares to add hits (drag to paint). The pattern repeats every bar while the song plays. "
                  "Row notes are General MIDI drums, so most VST3 drum plugins work too.", juce::dontSendNotification);

    addAndMakeVisible (enabled);
    enabled.onClick = [this]
    {
        if (auto* t = track()) { Engine::ScopedEdit e (ctx.engine, "Pattern on/off"); t->pattern.enabled = enabled.getToggleState(); }
    };
    addAndMakeVisible (swingLabel);
    swingLabel.setText ("Swing", juce::dontSendNotification);
    swingLabel.setColour (juce::Label::textColourId, theme::muted);
    addAndMakeVisible (swing);
    swing.setSliderStyle (juce::Slider::LinearBar);
    swing.setRange (0.0, 50.0, 1.0);
    swing.setTextValueSuffix ("% swing");
    swing.onValueChange = [this] { if (auto* t = track()) { ctx.engine.checkpointCoalesced ("swing", "Swing"); t->pattern.swing = (float) swing.getValue() / 100.0f; ctx.engine.markDirty(); } };

    addAndMakeVisible (clear);
    clear.onClick = [this]
    {
        if (auto* t = track())
        {
            Engine::ScopedEdit e (ctx.engine, "Clear pattern");
            for (auto& row : t->pattern.steps) for (auto& s : row) s = false;
            repaint();
            for (auto* b : steps) b->repaint();
        }
    };
    addAndMakeVisible (makeDrums);
    makeDrums.onClick = [this]
    {
        ctx.engine.checkpoint ("Add drum track");
        Engine::ScopedNoUndo noUndo (ctx.engine);
        auto* t = ctx.engine.addTrack (TrackType::instrument, "Drums");
        juce::String err;
        for (auto& b : builtinList())
            if (b.id == "drums")
                ctx.engine.setInstrument (t->id, describeBuiltin (b), err);
        ctx.refreshAll();
    };
    addAndMakeVisible (chooseInstrument);
    chooseInstrument.onClick = [this]
    {
        if (auto* t = track())
        {
            const int id = t->id;
            choosePlugin (ctx.engine, true, &chooseInstrument, [this, id] (const juce::PluginDescription& d) { loadInstrumentWithFeedback (ctx, id, d); });
        }
    };

    for (int r = 0; r < StepPattern::numRows; ++r)
    {
        auto* l = rowNames.add (new juce::Label());
        addAndMakeVisible (l);
        l->setEditable (false, true, false);
        l->setFont (juce::FontOptions (13.0f, juce::Font::bold));
        l->onTextChange = [this, r, l] { if (auto* t = track()) { Engine::ScopedEdit e (ctx.engine, "Rename row"); t->pattern.rowNames[r] = l->getText(); } };

        auto* n = rowNotes.add (new juce::Slider());
        addAndMakeVisible (n);
        n->setSliderStyle (juce::Slider::IncDecButtons);
        n->setTextBoxStyle (juce::Slider::TextBoxLeft, false, 40, 24);
        n->setRange (0, 127, 1);
        n->setTooltip ("MIDI note this row plays");
        n->onValueChange = [this, r, n] { if (auto* t = track()) { ctx.engine.checkpointCoalesced ("rownote" + juce::String (r), "Row note"); t->pattern.rowNotes[r] = (int) n->getValue(); ctx.engine.markDirty(); } };

        for (int s = 0; s < StepPattern::numSteps; ++s)
            addAndMakeVisible (steps.add (new StepButton (*this, r, s)));
    }
    startTimerHz (30);
}

StepView::~StepView() = default;

Track* StepView::track() const
{
    auto* t = ctx.engine.selectedTrack();
    return (t != nullptr && t->type == TrackType::instrument) ? t : nullptr;
}

void StepView::refresh()
{
    auto* t = track();
    const bool has = t != nullptr;
    title.setText (has ? t->name + "  -  " + (t->instrument.instance ? t->instrument.instance->getName() : juce::String ("no instrument yet"))
                       : juce::String ("Select an instrument track (or make a drum track) to use the step sequencer"),
                   juce::dontSendNotification);
    for (auto* c : { (juce::Component*) &enabled, (juce::Component*) &swing, (juce::Component*) &swingLabel, (juce::Component*) &clear, (juce::Component*) &chooseInstrument })
        c->setVisible (has);
    makeDrums.setVisible (true);
    for (int r = 0; r < StepPattern::numRows; ++r)
    {
        rowNames[r]->setVisible (has);
        rowNotes[r]->setVisible (has);
        if (has)
        {
            rowNames[r]->setText (t->pattern.rowNames[r], juce::dontSendNotification);
            rowNotes[r]->setValue (t->pattern.rowNotes[r], juce::dontSendNotification);
        }
    }
    for (auto* b : steps) { b->setVisible (has); b->repaint(); }
    if (has)
    {
        enabled.setToggleState (t->pattern.enabled, juce::dontSendNotification);
        swing.setValue (t->pattern.swing * 100.0, juce::dontSendNotification);
    }
    stopStealingFocus (*this);
    resized();
}

void StepView::resized()
{
    auto r = getLocalBounds().reduced (20, 14);
    auto top = r.removeFromTop (30);
    makeDrums.setBounds (top.removeFromRight (200));
    top.removeFromRight (8);
    chooseInstrument.setBounds (top.removeFromRight (160));
    title.setBounds (top);
    r.removeFromTop (8);
    auto controls = r.removeFromTop (32);
    enabled.setBounds (controls.removeFromLeft (290));
    controls.removeFromLeft (10);
    swingLabel.setBounds (controls.removeFromLeft (50));
    swing.setBounds (controls.removeFromLeft (180));
    controls.removeFromLeft (10);
    clear.setBounds (controls.removeFromLeft (80));
    r.removeFromTop (16);

    hint.setBounds (r.removeFromBottom (40));
    const int labelW = 130, noteW = 100;
    const int cell = juce::jlimit (28, 64, (r.getWidth() - labelW - noteW - 3 * 10) / StepPattern::numSteps);
    const int rowH = juce::jmin (cell, juce::jmax (28, r.getHeight() / StepPattern::numRows));
    for (int row = 0; row < StepPattern::numRows; ++row)
    {
        auto line = r.removeFromTop (rowH + 6).withHeight (rowH);
        rowNames[row]->setBounds (line.removeFromLeft (labelW));
        rowNotes[row]->setBounds (line.removeFromLeft (noteW).withSizeKeepingCentre (noteW, 28));
        line.removeFromLeft (8);
        for (int s = 0; s < StepPattern::numSteps; ++s)
        {
            if (s > 0 && s % 4 == 0) line.removeFromLeft (10);
            steps[row * StepPattern::numSteps + s]->setBounds (line.removeFromLeft (cell).reduced (2));
        }
    }
}

void StepView::paint (juce::Graphics& g) { g.fillAll (theme::bg); }

void StepView::timerCallback()
{
    if (! isShowing()) return;
    auto* t = track();
    int step = -1;
    if (t != nullptr && t->pattern.enabled && ctx.engine.playing)
        step = (int) (std::floor (ctx.engine.getPositionBeats() * 4.0)) % StepPattern::numSteps;
    if (step != lastStep)
    {
        for (auto* b : steps)
        {
            const bool p = b->step == step;
            if (p != b->playing) { b->playing = p; b->repaint(); }
        }
        lastStep = step;
    }
}

} // namespace carrageenan
