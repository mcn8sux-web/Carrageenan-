#include "Views.h"
#include "Dialogs.h"

namespace carrageenan
{

namespace
{
class Meter : public juce::Component
{
public:
    Meter (std::atomic<float>& l, std::atomic<float>& r) : left (l), right (r) {}
    void paint (juce::Graphics& g) override
    {
        auto b = getLocalBounds();
        const int w = (b.getWidth() - 3) / 2;
        drawBar (g, b.removeFromLeft (w), left.load());
        b.removeFromLeft (3);
        drawBar (g, b.removeFromLeft (w), right.load());
    }
    void drawBar (juce::Graphics& g, juce::Rectangle<int> r, float level)
    {
        g.setColour (theme::deep);
        g.fillRoundedRectangle (r.toFloat(), 3.0f);
        const float db = juce::Decibels::gainToDecibels (level, -60.0f);
        const float frac = juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 66.0f);
        auto filled = r.removeFromBottom ((int) (r.getHeight() * frac));
        juce::ColourGradient grad (theme::green, 0, (float) r.getBottom() + filled.getHeight(), theme::red, 0, (float) r.getY(), false);
        grad.addColour (0.75, theme::green);
        grad.addColour (0.9, theme::amber);
        g.setGradientFill (grad);
        g.fillRoundedRectangle (filled.toFloat(), 3.0f);
    }
private:
    std::atomic<float>& left;
    std::atomic<float>& right;
};

juce::String slotName (const PluginSlot& s)
{
    if (s.instance != nullptr) return s.instance->getName();
    return s.description.name.isNotEmpty() ? s.description.name + " (missing)" : juce::String ("Empty");
}
} // namespace

// ============================================================================
//  Channel strip
// ============================================================================
class MixerView::Strip : public juce::Component
{
public:
    Strip (MixerView& o, Track& t) : owner (o), track (t), meter (t.meterL, t.meterR)
    {
        addAndMakeVisible (name);
        name.setText (t.name, juce::dontSendNotification);
        name.setFont (juce::FontOptions (14.0f, juce::Font::bold));
        name.setJustificationType (juce::Justification::centred);

        addAndMakeVisible (slotTitle);
        slotTitle.setText (t.type == TrackType::instrument ? "INSTRUMENT" : "INPUT", juce::dontSendNotification);
        styleSmall (slotTitle);
        addAndMakeVisible (instrument);
        if (t.type == TrackType::instrument)
        {
            instrument.setButtonText (t.instrument.instance ? t.instrument.instance->getName() : juce::String ("Choose instrument..."));
            instrument.setColour (juce::TextButton::textColourOffId, theme::blue);
            instrument.onClick = [this] { clickInstrument (false); };
        }
        else
        {
            instrument.setButtonText ("Input " + juce::String (t.inputChannel + 1) + (t.stereoInput ? "+" + juce::String (t.inputChannel + 2) : juce::String()));
            instrument.setEnabled (false);
        }

        addAndMakeVisible (fxTitle);
        fxTitle.setText ("EFFECTS", juce::dontSendNotification);
        styleSmall (fxTitle);
        for (int i = 0; i < (int) t.effects.size(); ++i)
        {
            auto* b = fx.add (new juce::TextButton (slotName (t.effects[(size_t) i])));
            addAndMakeVisible (b);
            b->setClickingTogglesState (false);
            b->setColour (juce::TextButton::textColourOffId, t.effects[(size_t) i].bypassed ? theme::muted : theme::text);
            b->onClick = [this, i] { clickEffect (i); };
        }
        addAndMakeVisible (addFx);
        addFx.setButtonText ("+ Add effect");
        addFx.setColour (juce::TextButton::textColourOffId, theme::muted);
        addFx.onClick = [this]
        {
            const int id = track.id;
            auto& ctx = owner.ctx;
            choosePlugin (ctx.engine, false, &addFx, [&ctx, id] (const juce::PluginDescription& d) { loadEffectWithFeedback (ctx, id, -1, d); });
        };

        addAndMakeVisible (duck);
        duck.setButtonText (duckText());
        duck.setTooltip ("Sidechain: dip this track whenever another track (e.g. the kick) plays");
        duck.setColour (juce::TextButton::textColourOffId, t.duckSourceId != 0 ? theme::amber : theme::muted);
        duck.onClick = [this] { showDuckMenu (owner.ctx, track.id, &duck); };

        if (t.frozen)
        {
            instrument.setButtonText ("Frozen (plugins off)");
            instrument.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff7dd3fc));
            instrument.onClick = [this] { owner.ctx.engine.unfreeze (track.id); owner.ctx.refreshAll(); };
            instrument.setTooltip ("Click to unfreeze");
            instrument.setEnabled (true);
            for (auto* b : fx) b->setEnabled (false);
            addFx.setEnabled (false);
        }

        addAndMakeVisible (pan);
        pan.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        pan.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        pan.setRange (-1.0, 1.0, 0.01);
        pan.setValue (t.pan, juce::dontSendNotification);
        pan.setDoubleClickReturnValue (true, 0.0);
        pan.onValueChange = [this] { owner.ctx.engine.checkpointCoalesced ("pan" + juce::String (track.id), "Pan"); track.pan = (float) pan.getValue(); panLabel.setText (panText(), juce::dontSendNotification); owner.ctx.engine.markDirty(); };
        addAndMakeVisible (panLabel);
        panLabel.setText (panText(), juce::dontSendNotification);
        styleSmall (panLabel);

        addAndMakeVisible (fader);
        fader.setSliderStyle (juce::Slider::LinearVertical);
        fader.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        fader.setRange (-60.0, 6.0, 0.1);
        fader.setSkewFactorFromMidPoint (-12.0);
        fader.setValue (t.volumeDb, juce::dontSendNotification);
        fader.setDoubleClickReturnValue (true, 0.0);
        fader.onValueChange = [this] { owner.ctx.engine.checkpointCoalesced ("vol" + juce::String (track.id), "Volume"); track.volumeDb = (float) fader.getValue(); db.setText (dbText(), juce::dontSendNotification); owner.ctx.engine.markDirty(); };
        addAndMakeVisible (meter);
        addAndMakeVisible (db);
        db.setText (dbText(), juce::dontSendNotification);
        db.setJustificationType (juce::Justification::centred);
        db.setFont (juce::FontOptions (12.0f));

        auto toggle = [this] (juce::TextButton& b, const juce::String& text, bool state, juce::Colour on)
        {
            addAndMakeVisible (b);
            b.setButtonText (text);
            b.setClickingTogglesState (true);
            b.setToggleState (state, juce::dontSendNotification);
            b.setColour (juce::TextButton::buttonOnColourId, on);
            b.setColour (juce::TextButton::textColourOnId, theme::deep);
        };
        toggle (mute, "M", t.mute, theme::amber);
        toggle (solo, "S", t.solo, theme::green);
        mute.onClick = [this] { Engine::ScopedEdit e (owner.ctx.engine, "Mute"); track.mute = mute.getToggleState(); };
        solo.onClick = [this] { Engine::ScopedEdit e (owner.ctx.engine, "Solo"); track.solo = solo.getToggleState(); };
    }

    static void styleSmall (juce::Label& l)
    {
        l.setFont (juce::FontOptions (10.0f, juce::Font::bold));
        l.setColour (juce::Label::textColourId, theme::muted);
    }
    juce::String panText() const
    {
        const int p = (int) std::round (track.pan * 50);
        return p == 0 ? "Pan C" : (p < 0 ? "Pan L" + juce::String (-p) : "Pan R" + juce::String (p));
    }
    juce::String dbText() const { return juce::String (track.volumeDb, 1) + " dB"; }
    juce::String duckText() const
    {
        if (track.duckSourceId == 0) return "Duck: off";
        auto* src = owner.ctx.engine.findTrack (track.duckSourceId);
        return "Duck: " + (src ? src->name.substring (0, 10) : juce::String ("?")) + " " + juce::String ((int) std::round (track.duckDepth * 100)) + "%";
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (1.0f);
        const bool sel = owner.ctx.engine.selectedTrackId == track.id;
        g.setColour (theme::panel);
        g.fillRoundedRectangle (r, 10.0f);
        g.setColour (sel ? theme::amber : theme::border);
        g.drawRoundedRectangle (r, 10.0f, 1.0f);
        g.setColour (track.colour);
        g.fillRoundedRectangle (10.0f, 8.0f, r.getWidth() - 18.0f, 4.0f, 2.0f);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (10);
        r.removeFromTop (8);
        name.setBounds (r.removeFromTop (22));
        slotTitle.setBounds (r.removeFromTop (16));
        instrument.setBounds (r.removeFromTop (28));
        r.removeFromTop (6);
        fxTitle.setBounds (r.removeFromTop (16));
        for (auto* b : fx) { b->setBounds (r.removeFromTop (26)); r.removeFromTop (3); }
        addFx.setBounds (r.removeFromTop (26));
        r.removeFromTop (6);
        duck.setBounds (r.removeFromTop (26));

        auto bottom = r.removeFromBottom (28);
        mute.setBounds (bottom.removeFromLeft (bottom.getWidth() / 2 - 2));
        bottom.removeFromLeft (4);
        solo.setBounds (bottom);
        r.removeFromBottom (4);
        db.setBounds (r.removeFromBottom (18));
        auto panRow = r.removeFromBottom (40);
        pan.setBounds (panRow.removeFromLeft (40));
        panLabel.setBounds (panRow);
        r.removeFromBottom (6);
        r.removeFromTop (6);
        auto faderArea = r.withSizeKeepingCentre (juce::jmin (r.getWidth(), 90), r.getHeight());
        meter.setBounds (faderArea.removeFromLeft (22));
        faderArea.removeFromLeft (6);
        fader.setBounds (faderArea);
    }

    void mouseDown (const juce::MouseEvent&) override { owner.ctx.engine.selectedTrackId = track.id; owner.repaint(); }

    void clickInstrument (bool)
    {
        auto& ctx = owner.ctx;
        const int id = track.id;
        if (track.instrument.instance == nullptr)
        {
            choosePlugin (ctx.engine, true, &instrument, [&ctx, id] (const juce::PluginDescription& d) { loadInstrumentWithFeedback (ctx, id, d); });
            return;
        }
        juce::PopupMenu m;
        m.addItem (1, "Show window");
        m.addItem (2, "Replace...");
        m.addItem (3, track.instrument.bypassed ? "Turn on" : "Bypass");
        m.addItem (4, "Remove");
        juce::Component::SafePointer<Strip> safe (this);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&instrument), [safe, &ctx, id] (int r)
        {
            if (safe == nullptr) return;
            auto& t = safe->track;
            if (r == 1 && t.instrument.instance) ctx.windows.show (*t.instrument.instance, t.name + " - " + t.instrument.instance->getName());
            else if (r == 2) choosePlugin (ctx.engine, true, &safe->instrument, [&ctx, id] (const juce::PluginDescription& d) { loadInstrumentWithFeedback (ctx, id, d); });
            else if (r == 3) { Engine::ScopedEdit e (ctx.engine, "Bypass"); t.instrument.bypassed = ! t.instrument.bypassed; }
            else if (r == 4) { ctx.engine.removeInstrument (id); ctx.refreshAll(); }
        });
    }

    void clickEffect (int index)
    {
        auto& ctx = owner.ctx;
        const int id = track.id;
        juce::PopupMenu m;
        auto& slot = track.effects[(size_t) index];
        m.addItem (1, "Show window", slot.instance != nullptr);
        m.addItem (2, slot.bypassed ? "Turn on" : "Bypass");
        m.addItem (3, "Replace...");
        m.addItem (4, "Move up", index > 0);
        m.addItem (5, "Move down", index + 1 < (int) track.effects.size());
        m.addSeparator();
        m.addItem (6, "Remove");
        juce::Component::SafePointer<Strip> safe (this);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (fx[index]), [safe, &ctx, id, index] (int r)
        {
            if (safe == nullptr || r == 0) return;
            auto& t = safe->track;
            if (index >= (int) t.effects.size()) return;
            auto& s = t.effects[(size_t) index];
            if (r == 1 && s.instance) ctx.windows.show (*s.instance, t.name + " - " + s.instance->getName());
            else if (r == 2) { { Engine::ScopedEdit e (ctx.engine, "Bypass"); s.bypassed = ! s.bypassed; } ctx.refreshAll(); }
            else if (r == 3) choosePlugin (ctx.engine, false, safe->fx[index], [&ctx, id, index] (const juce::PluginDescription& d) { loadEffectWithFeedback (ctx, id, index, d); });
            else if (r == 4 || r == 5)
            {
                Engine::ScopedEdit e (ctx.engine, "Move effect");
                std::swap (t.effects[(size_t) index], t.effects[(size_t) (r == 4 ? index - 1 : index + 1)]);
                juce::MessageManager::callAsync ([&ctx] { ctx.refreshAll(); });
            }
            else if (r == 6) { ctx.engine.removeEffect (id, index); ctx.refreshAll(); }
        });
    }

    MixerView& owner;
    Track& track;
    juce::Label name, slotTitle, fxTitle, panLabel, db;
    juce::TextButton instrument, addFx, mute, solo, duck;
    juce::OwnedArray<juce::TextButton> fx;
    juce::Slider pan, fader;
    Meter meter;
};

// ============================================================================
//  Master strip
// ============================================================================
class MixerView::MasterStrip : public juce::Component
{
public:
    explicit MasterStrip (Engine& e) : engine (e), meter (e.masterMeterL, e.masterMeterR)
    {
        addAndMakeVisible (name);
        name.setText ("Master", juce::dontSendNotification);
        name.setFont (juce::FontOptions (14.0f, juce::Font::bold));
        name.setJustificationType (juce::Justification::centred);
        addAndMakeVisible (info);
        info.setText ("Live safety limiter protects your ears. Exports get the full safe-export treatment.", juce::dontSendNotification);
        info.setFont (juce::FontOptions (11.0f));
        info.setColour (juce::Label::textColourId, theme::muted);
        info.setJustificationType (juce::Justification::topLeft);
        addAndMakeVisible (fader);
        fader.setSliderStyle (juce::Slider::LinearVertical);
        fader.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        fader.setRange (-60.0, 6.0, 0.1);
        fader.setSkewFactorFromMidPoint (-12.0);
        fader.setValue (e.masterVolumeDb.load(), juce::dontSendNotification);
        fader.setDoubleClickReturnValue (true, 0.0);
        fader.onValueChange = [this] { engine.checkpointCoalesced ("master", "Master volume"); engine.masterVolumeDb = (float) fader.getValue(); engine.markDirty(); };
        addAndMakeVisible (meter);
        addAndMakeVisible (clip);
        clip.setButtonText ("No clipping");
        clip.onClick = [this] { engine.masterClipped = false; };
        clip.setTooltip ("Turns red if the mix went over 0 dB. Click to reset.");
    }
    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (1.0f);
        g.setColour (theme::panel2);
        g.fillRoundedRectangle (r, 10.0f);
        g.setColour (theme::border2);
        g.drawRoundedRectangle (r, 10.0f, 1.0f);
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (10);
        r.removeFromTop (8);
        name.setBounds (r.removeFromTop (22));
        info.setBounds (r.removeFromTop (60));
        clip.setBounds (r.removeFromBottom (28));
        r.removeFromBottom (8);
        auto area = r.withSizeKeepingCentre (juce::jmin (r.getWidth(), 90), r.getHeight());
        meter.setBounds (area.removeFromLeft (22));
        area.removeFromLeft (6);
        fader.setBounds (area);
    }
    void update()
    {
        meter.repaint();
        const bool clipped = engine.masterClipped;
        clip.setButtonText (clipped ? "CLIPPED - turn down" : "No clipping");
        clip.setColour (juce::TextButton::buttonColourId, clipped ? theme::red : theme::panel2);
    }
    Engine& engine;
    juce::Label name, info;
    juce::Slider fader;
    Meter meter;
    juce::TextButton clip;
};

// ============================================================================
MixerView::MixerView (AppContext& c) : View (c)
{
    addAndMakeVisible (viewport);
    viewport.setViewedComponent (&holder, false);
    viewport.setScrollBarsShown (false, true);
    master = std::make_unique<MasterStrip> (ctx.engine);
    addAndMakeVisible (*master);
    startTimerHz (30);
}

MixerView::~MixerView() = default;

void MixerView::refresh()
{
    strips.clear();
    for (auto& t : ctx.engine.tracks)
        holder.addAndMakeVisible (strips.add (new Strip (*this, *t)));
    stopStealingFocus (*this);
    resized();
}

void MixerView::resized()
{
    auto r = getLocalBounds().reduced (12);
    master->setBounds (r.removeFromRight (170));
    r.removeFromRight (12);
    viewport.setBounds (r);
    const int h = juce::jmax (300, viewport.getMaximumVisibleHeight());
    int x = 0;
    for (auto* s : strips)
    {
        s->setBounds (x, 0, 156, h);
        x += 164;
    }
    holder.setSize (juce::jmax (x, 10), h);
}

void MixerView::paint (juce::Graphics& g) { g.fillAll (theme::bg); }

void MixerView::timerCallback()
{
    if (! isShowing()) return;
    for (auto* s : strips)
        s->meter.repaint();
    master->update();
}

} // namespace carrageenan
