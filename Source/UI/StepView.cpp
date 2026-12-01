#include "Views.h"
#include "Dialogs.h"

// ============================================================================
//  Step sequencer: drums, a bass/lead note sequencer and an arpeggiator.
//  Three pattern slots (A, B, Fill) chained bar by bar, per-step accent,
//  rolls (ratchets), chance, gate and slide, and key lock.
// ============================================================================

namespace carrageenan
{

namespace
{
    enum Param { pOn = -1, pAccent = 0, pRoll, pChance, pGate, pSlide };
    const char* paramNames[] { "Accent", "Roll", "Chance", "Length", "Slide" };
    const char* paramHelp[] {
        "Accent: louder hits. Click steps to toggle.",
        "Roll: 1-4 hits inside the step (snare rolls, industrial stutters). Drag up and down.",
        "Chance: how often the step plays, for variation that still repeats exactly in exports. Drag up and down.",
        "Length: how long each note holds (short = tight 16ths, full = legato). Drag up and down.",
        "Slide: hold into the next note so mono synths glide (acid / EBM). Click to toggle." };

    void paintCell (juce::Graphics& g, juce::Rectangle<float> r, bool on, bool accent, bool playing, juce::Colour colour, int step)
    {
        g.setColour (on ? (accent ? colour.brighter (0.35f) : colour.withMultipliedBrightness (0.8f))
                        : ((step / 4) % 2 ? theme::panel : theme::panel2));
        g.fillRoundedRectangle (r, 5.0f);
        g.setColour (playing ? theme::green : on ? colour.brighter (0.5f) : (step % 4 == 0 ? theme::border2 : theme::border));
        g.drawRoundedRectangle (r, 5.0f, playing ? 2.0f : 1.0f);
    }

    void paintStepExtras (juce::Graphics& g, juce::Rectangle<float> r, const Step& st)
    {
        if (! st.on) return;
        g.setColour (theme::deep.withAlpha (0.85f));
        g.setFont (juce::FontOptions (10.0f, juce::Font::bold));
        if (st.ratchet > 1)
            for (int i = 1; i < st.ratchet; ++i)   // tick marks = roll hits
            {
                const float x = r.getX() + r.getWidth() * (float) i / (float) st.ratchet;
                g.drawLine (x, r.getBottom() - 6.0f, x, r.getBottom() - 2.0f, 1.5f);
            }
        if (st.chance < 100)
            g.drawText (juce::String (st.chance) + "%", r.reduced (2.0f), juce::Justification::topRight);
        if (st.slide)
            g.drawText ("~", r.reduced (3.0f, 0.0f), juce::Justification::centredRight);
    }
}

// ----------------------------------------------------------------------------
//  Drum grid: 6 rows x 16 steps
// ----------------------------------------------------------------------------
class StepView::DrumGrid : public juce::Component
{
public:
    explicit DrumGrid (StepView& o) : owner (o) {}

    juce::Rectangle<float> cell (int row, int step) const
    {
        const float w = (float) getWidth() / StepPattern::numSteps, h = (float) getHeight() / StepPattern::numRows;
        return { step * w + 2.0f + ((step / 4) * 0.0f), row * h + 3.0f, w - 4.0f, h - 6.0f };
    }

    void paint (juce::Graphics& g) override
    {
        auto* t = owner.track();
        if (t == nullptr) return;
        auto& slot = t->pattern.edit();
        for (int r = 0; r < StepPattern::numRows; ++r)
        {
            const int len = t->pattern.rowLength[r];
            const int playing = owner.playStep (r);
            if (r == owner.selectedRow)
            {
                g.setColour (theme::amber.withAlpha (0.07f));
                g.fillRect (0.0f, cell (r, 0).getY() - 3.0f, (float) getWidth(), cell (r, 0).getHeight() + 6.0f);
            }
            for (int s = 0; s < StepPattern::numSteps; ++s)
            {
                auto c = cell (r, s);
                if (s >= len)
                {
                    g.setColour (theme::deep);
                    g.fillRoundedRectangle (c, 5.0f);
                    continue;
                }
                const auto& st = slot.drums[r][s];
                paintCell (g, c, st.on, st.accent, s == playing, t->colour, s);
                paintStepExtras (g, c, st);
            }
        }
    }

    bool hit (juce::Point<float> p, int& row, int& step) const
    {
        row = juce::jlimit (0, StepPattern::numRows - 1, (int) (p.y / ((float) getHeight() / StepPattern::numRows)));
        step = juce::jlimit (0, StepPattern::numSteps - 1, (int) (p.x / ((float) getWidth() / StepPattern::numSteps)));
        return true;
    }

    void mouseDown (const juce::MouseEvent& m) override
    {
        auto* t = owner.track();
        int r, s;
        if (t == nullptr || ! hit (m.position, r, s) || s >= t->pattern.rowLength[r]) return;
        owner.selectedRow = r;
        auto& st = t->pattern.edit().drums[r][s];
        {
            Engine::ScopedEdit e (owner.ctx.engine, "Steps");
            if (m.mods.isPopupMenu() || m.mods.isShiftDown())
            {
                // right-click / shift-click: accent (turns the step on too)
                st.accent = ! (st.on && st.accent);
                st.on = true;
                paintValue = true;
            }
            else
                st.on = paintValue = ! st.on;
            if (st.on && ! t->pattern.enabled) t->pattern.enabled = true;
        }
        dragRow = r;
        if (st.on && ! owner.ctx.engine.playing)
        {
            owner.ctx.engine.selectedTrackId = t->id;
            const int note = t->pattern.rowNotes[r];
            owner.ctx.engine.keyboardState.noteOn (1, note, st.accent ? 1.0f : 0.72f);
            juce::Timer::callAfterDelay (150, [this, note] { owner.ctx.engine.keyboardState.noteOff (1, note, 0.0f); });
        }
        owner.edited();
    }

    void mouseDrag (const juce::MouseEvent& m) override
    {
        auto* t = owner.track();
        int r, s;
        if (t == nullptr || m.mods.isPopupMenu() || ! hit (m.position, r, s) || r != dragRow || s >= t->pattern.rowLength[r]) return;
        auto& st = t->pattern.edit().drums[r][s];
        if (st.on != paintValue)
        {
            Engine::ScopedEdit e (owner.ctx.engine, {}, false);
            st.on = paintValue;
            repaint();
        }
    }
    void mouseUp (const juce::MouseEvent&) override { owner.edited(); }

private:
    StepView& owner;
    bool paintValue = true;
    int dragRow = -1;
};

// ----------------------------------------------------------------------------
//  Note grid (bass / lead sequencer): 2 octaves x 16 steps, shaded by key
// ----------------------------------------------------------------------------
class StepView::NoteGrid : public juce::Component
{
public:
    explicit NoteGrid (StepView& o) : owner (o) {}
    static constexpr int rows = 25;
    static constexpr int labelW = 44;

    int pitchForRow (int row) const { return owner.noteBase + (rows - 1 - row); }
    float rowH() const { return (float) getHeight() / rows; }
    float colW() const { return (float) (getWidth() - labelW) / StepPattern::numSteps; }

    void paint (juce::Graphics& g) override
    {
        auto* t = owner.track();
        if (t == nullptr) return;
        const auto& key = owner.ctx.engine.songKey;
        const auto& p = t->pattern;
        const auto& slot = t->pattern.edit();
        const int playing = owner.playStep (-1);
        g.setFont (juce::FontOptions (11.0f));
        for (int row = 0; row < rows; ++row)
        {
            const int pitch = pitchForRow (row);
            const float y = row * rowH();
            const bool inKey = keys::inKey (key, pitch), root = keys::isRoot (key, pitch);
            g.setColour (key.isSet() ? (root ? theme::amberDark.brighter (0.15f) : inKey ? theme::panel2 : theme::deep)
                                     : ((pitch % 12 == 1 || pitch % 12 == 3 || pitch % 12 == 6 || pitch % 12 == 8 || pitch % 12 == 10) ? theme::sidebar : theme::panel));
            g.fillRect (0.0f, y, (float) getWidth(), rowH());
            g.setColour (theme::bg);
            g.drawHorizontalLine ((int) (y + rowH()) - 1, 0.0f, (float) getWidth());
            g.setColour (root ? theme::amber : inKey ? theme::text : theme::muted.withAlpha (0.5f));
            g.drawText (keys::noteNames()[pitch % 12] + juce::String (pitch / 12 - 2), 4, (int) y, labelW - 8, (int) rowH(),
                        juce::Justification::centredLeft);
        }
        for (int s = 0; s < StepPattern::numSteps; ++s)
        {
            const float x = labelW + s * colW();
            g.setColour (s % 4 == 0 ? theme::border2 : theme::border.withAlpha (0.5f));
            g.drawVerticalLine ((int) x, 0.0f, (float) getHeight());
            if (s >= p.laneLength)
            {
                g.setColour (theme::deep.withAlpha (0.8f));
                g.fillRect (x, 0.0f, colW(), (float) getHeight());
                continue;
            }
            if (s == playing)
            {
                g.setColour (theme::green.withAlpha (0.12f));
                g.fillRect (x, 0.0f, colW(), (float) getHeight());
            }
            const auto& st = slot.lane[s];
            if (! st.on) continue;
            const int shown = p.keyLock ? keys::snap (key, st.note) : st.note;
            const int row = rows - 1 - (shown - owner.noteBase);
            const bool offGrid = row < 0 || row >= rows;
            const float y = offGrid ? (row < 0 ? 0.0f : (rows - 1) * rowH()) : row * rowH();
            auto r = juce::Rectangle<float> (x + 2.0f, y + 1.0f, colW() * juce::jlimit (0.25f, 1.0f, st.slide ? 1.0f : st.gate + 0.2f) - 3.0f, rowH() - 2.0f);
            const bool wrong = key.isSet() && ! keys::inKey (key, shown);
            g.setColour (st.accent ? t->colour.brighter (0.4f) : t->colour.withMultipliedBrightness (0.85f));
            g.fillRoundedRectangle (r, 3.0f);
            g.setColour (wrong ? theme::red : s == playing ? theme::green : t->colour.brighter (0.6f));
            g.drawRoundedRectangle (r, 3.0f, wrong || s == playing ? 2.0f : 1.0f);
            if (offGrid)
            {
                g.setColour (theme::text);
                g.drawText (row < 0 ? "^" : "v", r, juce::Justification::centred);
            }
            paintStepExtras (g, r, st);
        }
    }

    void mouseDown (const juce::MouseEvent& m) override
    {
        auto* t = owner.track();
        if (t == nullptr || m.x < labelW) return;
        const int s = juce::jlimit (0, StepPattern::numSteps - 1, (int) ((m.x - labelW) / colW()));
        const int row = juce::jlimit (0, rows - 1, (int) (m.y / rowH()));
        if (s >= t->pattern.laneLength) return;
        int pitch = pitchForRow (row);
        const auto& key = owner.ctx.engine.songKey;
        if (t->pattern.keyLock) pitch = keys::snap (key, pitch);
        auto& st = t->pattern.edit().lane[s];
        {
            Engine::ScopedEdit e (owner.ctx.engine, "Sequencer note");
            const int shown = t->pattern.keyLock ? keys::snap (key, st.note) : st.note;
            if (m.mods.isPopupMenu())
                st.on = false;
            else if (st.on && shown == pitch)
                st.on = false;   // click the note again to remove it
            else
            {
                st.on = true;
                st.note = pitch;
            }
            if (st.on && ! t->pattern.enabled) t->pattern.enabled = true;
        }
        dragStep = s;
        if (st.on && ! owner.ctx.engine.playing)
        {
            owner.ctx.engine.selectedTrackId = t->id;
            owner.ctx.engine.keyboardState.noteOn (1, pitch, 0.8f);
            juce::Timer::callAfterDelay (180, [this, pitch] { owner.ctx.engine.keyboardState.noteOff (1, pitch, 0.0f); });
        }
        owner.edited();
    }

    // Drag across to draw a run of notes at the same pitch
    void mouseDrag (const juce::MouseEvent& m) override
    {
        auto* t = owner.track();
        if (t == nullptr || m.mods.isPopupMenu() || m.x < labelW) return;
        const int s = juce::jlimit (0, StepPattern::numSteps - 1, (int) ((m.x - labelW) / colW()));
        if (s == dragStep || s >= t->pattern.laneLength) return;
        dragStep = s;
        int pitch = pitchForRow (juce::jlimit (0, rows - 1, (int) (m.y / rowH())));
        if (t->pattern.keyLock) pitch = keys::snap (owner.ctx.engine.songKey, pitch);
        Engine::ScopedEdit e (owner.ctx.engine, {}, false);
        auto& st = t->pattern.edit().lane[s];
        st.on = true;
        st.note = pitch;
        repaint();
    }
    void mouseUp (const juce::MouseEvent&) override { owner.edited(); }

    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w) override
    {
        owner.noteBase = juce::jlimit (12, 96, owner.noteBase + (w.deltaY > 0 ? 1 : -1));
        repaint();
    }

private:
    StepView& owner;
    int dragStep = -1;
};

// ----------------------------------------------------------------------------
//  Parameter lane: one setting per step (accent, roll, chance, length, slide),
//  or the arpeggiator's on/off rhythm
// ----------------------------------------------------------------------------
class StepView::ParamLane : public juce::Component
{
public:
    ParamLane (StepView& o, bool rhythmRow) : owner (o), rhythmOnly (rhythmRow) {}
    int labelW = 0;

    int param() const { return rhythmOnly ? pOn : owner.laneParam; }

    Step* stepAt (int s) const
    {
        auto* t = owner.track();
        if (t == nullptr) return nullptr;
        if (t->pattern.mode == StepPattern::Mode::drums)
            return &t->pattern.edit().drums[owner.selectedRow][s];
        return &t->pattern.edit().lane[s];
    }
    int length() const
    {
        auto* t = owner.track();
        if (t == nullptr) return 16;
        return t->pattern.mode == StepPattern::Mode::drums ? t->pattern.rowLength[owner.selectedRow] : t->pattern.laneLength;
    }
    float colW() const { return (float) (getWidth() - labelW) / StepPattern::numSteps; }

    static bool isToggle (int p) { return p == pOn || p == pAccent || p == pSlide; }
    static float valueOf (const Step& st, int p)
    {
        switch (p)
        {
            case pRoll:   return (float) (st.ratchet - 1) / 3.0f;
            case pChance: return (float) st.chance / 100.0f;
            case pGate:   return st.gate;
            case pAccent: return st.accent ? 1.0f : 0.0f;
            case pSlide:  return st.slide ? 1.0f : 0.0f;
            default:      return st.on ? 1.0f : 0.0f;
        }
    }
    static void setValue (Step& st, int p, float v)
    {
        switch (p)
        {
            case pRoll:   st.ratchet = juce::jlimit (1, 4, 1 + (int) std::round (v * 3.0f)); break;
            case pChance: st.chance = juce::jlimit (0, 100, (int) std::round (v * 20.0f) * 5); break;
            case pGate:   st.gate = juce::jlimit (0.1f, 1.0f, std::round (v * 20.0f) / 20.0f); break;
            case pAccent: st.accent = v > 0.5f; break;
            case pSlide:  st.slide = v > 0.5f; break;
            default:      st.on = v > 0.5f; break;
        }
    }
    static juce::String textOf (const Step& st, int p)
    {
        switch (p)
        {
            case pRoll:   return st.ratchet > 1 ? "x" + juce::String (st.ratchet) : juce::String();
            case pChance: return st.chance < 100 ? juce::String (st.chance) + "%" : juce::String();
            case pGate:   return juce::String (juce::roundToInt (st.gate * 100.0f)) + "%";
            default:      return {};
        }
    }

    void paint (juce::Graphics& g) override
    {
        auto* t = owner.track();
        if (t == nullptr) return;
        const int p = param(), len = length();
        const int playing = owner.playStep (t->pattern.mode == StepPattern::Mode::drums ? owner.selectedRow : -1);
        g.setFont (juce::FontOptions (10.0f));
        for (int s = 0; s < StepPattern::numSteps; ++s)
        {
            auto r = juce::Rectangle<float> (labelW + s * colW() + 2.0f, 2.0f, colW() - 4.0f, (float) getHeight() - 4.0f);
            if (s >= len) { g.setColour (theme::deep); g.fillRoundedRectangle (r, 4.0f); continue; }
            const auto& st = *stepAt (s);
            if (isToggle (p))
            {
                const bool on = valueOf (st, p) > 0.5f;
                paintCell (g, r, on, p == pAccent, s == playing, p == pOn ? t->colour : theme::amber, s);
                if (p == pOn) paintStepExtras (g, r, st);
                if (p == pSlide && on) { g.setColour (theme::deep); g.drawText ("~", r, juce::Justification::centred); }
                continue;
            }
            g.setColour ((s / 4) % 2 ? theme::panel : theme::panel2);
            g.fillRoundedRectangle (r, 4.0f);
            const float v = valueOf (st, p);
            auto bar = r.withTrimmedTop (r.getHeight() * (1.0f - juce::jmax (0.04f, v)));
            g.setColour (st.on ? theme::amber.withAlpha (0.85f) : theme::muted.withAlpha (0.35f));
            g.fillRoundedRectangle (bar, 3.0f);
            g.setColour (s == playing ? theme::green : theme::border);
            g.drawRoundedRectangle (r, 4.0f, s == playing ? 2.0f : 1.0f);
            g.setColour (theme::text);
            g.drawText (textOf (st, p), r.reduced (2.0f), juce::Justification::centredTop);
        }
    }

    void apply (const juce::MouseEvent& m, bool first)
    {
        auto* t = owner.track();
        if (t == nullptr || m.x < labelW) return;
        const int s = juce::jlimit (0, StepPattern::numSteps - 1, (int) ((m.x - labelW) / colW()));
        if (s >= length()) return;
        auto* st = stepAt (s);
        const int p = param();
        if (isToggle (p))
        {
            if (first) toggleValue = valueOf (*st, p) < 0.5f;
            else if (s == lastStep) return;
            Engine::ScopedEdit e (owner.ctx.engine, "Step setting", first);
            setValue (*st, p, toggleValue ? 1.0f : 0.0f);
            if (p != pOn && toggleValue) st->on = true;   // an accent/slide on an empty step adds the step
            if (st->on && ! t->pattern.enabled) t->pattern.enabled = true;
        }
        else
        {
            const float v = juce::jlimit (0.0f, 1.0f, 1.0f - (float) m.y / (float) getHeight());
            Engine::ScopedEdit e (owner.ctx.engine, "Step setting", first);
            setValue (*st, p, v);
        }
        lastStep = s;
        repaint();
    }
    void mouseDown (const juce::MouseEvent& m) override { lastStep = -1; apply (m, true); }
    void mouseDrag (const juce::MouseEvent& m) override { apply (m, false); }
    void mouseUp (const juce::MouseEvent&) override { owner.edited(); }

private:
    StepView& owner;
    bool rhythmOnly;
    bool toggleValue = true;
    int lastStep = -1;
};

// ============================================================================
StepView::StepView (AppContext& c) : View (c)
{
    drumGrid = std::make_unique<DrumGrid> (*this);
    noteGrid = std::make_unique<NoteGrid> (*this);
    rhythm = std::make_unique<ParamLane> (*this, true);
    paramLane = std::make_unique<ParamLane> (*this, false);
    for (juce::Component* comp : { (juce::Component*) drumGrid.get(), (juce::Component*) noteGrid.get(), (juce::Component*) rhythm.get(), (juce::Component*) paramLane.get() })
        addAndMakeVisible (comp);

    addAndMakeVisible (title);
    title.setFont (juce::FontOptions (16.0f, juce::Font::bold));
    for (auto* l : { &hint, &swingLabel, &chainLabel, &lengthLabel, &keyLabel })
    {
        addAndMakeVisible (l);
        l->setColour (juce::Label::textColourId, theme::muted);
    }
    swingLabel.setText ("Swing", juce::dontSendNotification);
    chainLabel.setText ("Bars play", juce::dontSendNotification);
    lengthLabel.setText ("Steps", juce::dontSendNotification);

    addAndMakeVisible (enabled);
    enabled.onClick = [this] { if (auto* t = track()) { Engine::ScopedEdit e (ctx.engine, "Pattern on/off"); t->pattern.enabled = enabled.getToggleState(); } };

    const char* modeNames[] { "Drums", "Notes", "Arp" };
    const char* modeTips[] {
        "Drum machine rows (kick, snare, hats...)",
        "Bass / lead sequencer: one note per step, in the song key",
        "Arpeggiator: plays the chords you hold on the keyboard or draw in a MIDI clip, in this rhythm" };
    for (int i = 0; i < 3; ++i)
    {
        addAndMakeVisible (modeButtons[i]);
        modeButtons[i].setButtonText (modeNames[i]);
        modeButtons[i].setTooltip (modeTips[i]);
        modeButtons[i].setClickingTogglesState (false);
        modeButtons[i].setColour (juce::TextButton::buttonOnColourId, theme::amber);
        modeButtons[i].setColour (juce::TextButton::textColourOnId, theme::deep);
        modeButtons[i].onClick = [this, i]
        {
            if (auto* t = track())
            {
                Engine::ScopedEdit e (ctx.engine, "Sequencer mode");
                t->pattern.mode = (StepPattern::Mode) i;
                t->needsAllNotesOff = true;
            }
            refresh();
        };
    }
    const char* slotNames[] { "A", "B", "Fill" };
    for (int i = 0; i < 3; ++i)
    {
        addAndMakeVisible (slotButtons[i]);
        slotButtons[i].setButtonText (slotNames[i]);
        slotButtons[i].setTooltip ("Edit pattern " + juce::String (slotNames[i]) + ". \"Bars play\" sets which pattern each bar uses.");
        slotButtons[i].setColour (juce::TextButton::buttonOnColourId, theme::blue);
        slotButtons[i].setColour (juce::TextButton::textColourOnId, theme::deep);
        slotButtons[i].onClick = [this, i] { if (auto* t = track()) { t->pattern.editSlot = i; refresh(); } };
    }
    addAndMakeVisible (chain);
    chain.setTooltip ("Which pattern each bar plays, repeating: e.g. AAAB, or AAAF for a fill every 4th bar");
    chain.setInputRestrictions (32, "ABFabf");
    chain.onTextChange = [this]
    {
        if (auto* t = track())
        {
            ctx.engine.checkpointCoalesced ("chain", "Pattern chain");
            Engine::ScopedEdit e (ctx.engine, {}, false);
            t->pattern.chain = chain.getText().toUpperCase();
        }
    };
    chain.onReturnKey = chain.onEscapeKey = chain.onFocusLost = [this] { if (auto* t = track()) if (t->pattern.chain.isEmpty()) chain.setText ("A", true); grabKeyboardFocus(); };

    addAndMakeVisible (swing);
    swing.setSliderStyle (juce::Slider::LinearBar);
    swing.setRange (0.0, 50.0, 1.0);
    swing.setTextValueSuffix ("% swing");
    swing.onValueChange = [this] { if (auto* t = track()) { ctx.engine.checkpointCoalesced ("swing", "Swing"); t->pattern.swing = (float) swing.getValue() / 100.0f; ctx.engine.markDirty(); } };

    addAndMakeVisible (laneLength);
    laneLength.setSliderStyle (juce::Slider::IncDecButtons);
    laneLength.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 34, 24);
    laneLength.setRange (1, 16, 1);
    laneLength.setTooltip ("How many steps before the line repeats (try 12 or 7 against the 16-step drums)");
    laneLength.onValueChange = [this] { if (auto* t = track()) { ctx.engine.checkpointCoalesced ("laneLength", "Steps"); t->pattern.laneLength = (int) laneLength.getValue(); ctx.engine.markDirty(); edited(); } };

    addAndMakeVisible (keyLockButton);
    keyLockButton.setTooltip ("Notes always land in the song key. Change the key and the line follows.");
    keyLockButton.onClick = [this] { if (auto* t = track()) { Engine::ScopedEdit e (ctx.engine, "Key lock"); t->pattern.keyLock = keyLockButton.getToggleState(); edited(); } };
    keyLabel.setTooltip ("Click to change the song key");
    keyLabel.addMouseListener (this, false);

    addAndMakeVisible (octDown);
    addAndMakeVisible (octUp);
    auto transpose = [this] (int semis)
    {
        if (auto* t = track())
        {
            Engine::ScopedEdit e (ctx.engine, "Transpose line");
            for (auto& st : t->pattern.edit().lane) st.note = juce::jlimit (0, 127, st.note + semis);
            noteBase = juce::jlimit (12, 96, noteBase + semis);
            edited();
        }
    };
    octDown.setTooltip ("Move the whole line down an octave");
    octUp.setTooltip ("Move the whole line up an octave");
    octDown.onClick = [transpose] { transpose (-12); };
    octUp.onClick = [transpose] { transpose (12); };

    addAndMakeVisible (arpOrder);
    arpOrder.addItemList ({ "Up", "Down", "Up-down", "Random", "As played", "Chord" }, 1);
    arpOrder.setTooltip ("Order the held notes are played in");
    arpOrder.onChange = [this] { if (auto* t = track()) { Engine::ScopedEdit e (ctx.engine, "Arp order"); t->pattern.arpOrder = (StepPattern::ArpOrder) (arpOrder.getSelectedId() - 1); } };
    addAndMakeVisible (arpRate);
    arpRate.addItemList ({ "1/8", "1/16", "1/16 triplets", "1/32" }, 1);
    arpRate.setTooltip ("How fast the arpeggiator steps");
    arpRate.onChange = [this] { if (auto* t = track()) { Engine::ScopedEdit e (ctx.engine, "Arp rate"); t->pattern.arpRate = arpRate.getSelectedId() - 1; } };
    addAndMakeVisible (arpOctaves);
    arpOctaves.addItemList ({ "1 octave", "2 octaves", "3 octaves", "4 octaves" }, 1);
    arpOctaves.setTooltip ("Repeat the chord this many octaves up");
    arpOctaves.onChange = [this] { if (auto* t = track()) { Engine::ScopedEdit e (ctx.engine, "Arp octaves"); t->pattern.arpOctaves = arpOctaves.getSelectedId(); } };

    for (int i = 0; i < 5; ++i)
    {
        addAndMakeVisible (paramTabs[i]);
        paramTabs[i].setButtonText (paramNames[i]);
        paramTabs[i].setTooltip (paramHelp[i]);
        paramTabs[i].setColour (juce::TextButton::buttonOnColourId, theme::amber);
        paramTabs[i].setColour (juce::TextButton::textColourOnId, theme::deep);
        paramTabs[i].onClick = [this, i] { laneParam = i; refresh(); };
    }

    for (auto* b : { &presets, &copySlot, &clear, &makeDrums, &chooseInstrument })
        addAndMakeVisible (b);
    presets.setColour (juce::TextButton::buttonColourId, theme::purple.withAlpha (0.5f));
    presets.setTooltip ("Starting points for EBM, industrial, synthpop, darkwave, metal and hip-hop (in the song key)");
    presets.onClick = [this] { showPresetMenu(); };
    copySlot.setTooltip ("Copy this pattern to another slot (e.g. A to B, then change B)");
    copySlot.onClick = [this] { showCopyMenu(); };
    clear.onClick = [this]
    {
        if (auto* t = track())
        {
            Engine::ScopedEdit e (ctx.engine, "Clear pattern");
            auto& slot = t->pattern.edit();
            if (t->pattern.mode == StepPattern::Mode::drums)
                for (auto& row : slot.drums) for (auto& st : row) st = Step();
            else
                for (auto& st : slot.lane) { const int n = st.note; st = Step(); st.note = n; }
            edited();
        }
    };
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
        l->setTooltip ("Double-click to rename. Click to edit this row's accents, rolls and chance below.");
        l->onTextChange = [this, r, l] { if (auto* t = track()) { Engine::ScopedEdit e (ctx.engine, "Rename row"); t->pattern.rowNames[r] = l->getText(); } };
        l->addMouseListener (this, false);

        auto* n = rowNotes.add (new juce::Slider());
        addAndMakeVisible (n);
        n->setSliderStyle (juce::Slider::IncDecButtons);
        n->setTextBoxStyle (juce::Slider::TextBoxLeft, false, 34, 24);
        n->setRange (0, 127, 1);
        n->setTooltip ("MIDI note this row plays (General MIDI drums: 36 kick, 38 snare, 42 hat...)");
        n->onValueChange = [this, r, n] { if (auto* t = track()) { ctx.engine.checkpointCoalesced ("rownote" + juce::String (r), "Row note"); t->pattern.rowNotes[r] = (int) n->getValue(); ctx.engine.markDirty(); } };

        auto* len = rowLengths.add (new juce::Slider());
        addAndMakeVisible (len);
        len->setSliderStyle (juce::Slider::IncDecButtons);
        len->setTextBoxStyle (juce::Slider::TextBoxLeft, false, 28, 24);
        len->setRange (1, 16, 1);
        len->setTooltip ("Row length in steps. Shorter rows loop sooner and drift against the others (polymeter) - an industrial trick.");
        len->onValueChange = [this, r, len] { if (auto* t = track()) { ctx.engine.checkpointCoalesced ("rowlen" + juce::String (r), "Row length"); t->pattern.rowLength[r] = (int) len->getValue(); ctx.engine.markDirty(); edited(); } };
    }
    startTimerHz (30);
}

StepView::~StepView() = default;

Track* StepView::track() const
{
    auto* t = ctx.engine.selectedTrack();
    return (t != nullptr && t->type == TrackType::instrument) ? t : nullptr;
}

int StepView::playStep (int rowOrLane) const
{
    auto* t = track();
    if (t == nullptr || ! t->pattern.enabled || ! ctx.engine.playing) return -1;
    const double beat = ctx.engine.getPositionBeats();
    const auto& p = t->pattern;
    // Only light up steps of the slot being edited when that slot is the one playing
    const auto bar = (juce::int64) std::floor (beat / 4.0);
    if (&p.slotForBar (bar) != &p.slots[juce::jlimit (0, 2, p.editSlot)]) return -1;
    if (p.mode == StepPattern::Mode::arp)
    {
        const auto j = (juce::int64) std::floor (beat / StepPattern::arpStepBeats (p.arpRate));
        return (int) (j % juce::jlimit (1, 16, p.laneLength));
    }
    const auto k = (juce::int64) std::floor (beat * 4.0);
    const int len = rowOrLane >= 0 ? p.rowLength[rowOrLane] : p.laneLength;
    return (int) (k % juce::jlimit (1, 16, len));
}

void StepView::edited()
{
    drumGrid->repaint();
    noteGrid->repaint();
    rhythm->repaint();
    paramLane->repaint();
}

void StepView::showPresetMenu()
{
    auto* t = track();
    if (t == nullptr) return;
    juce::PopupMenu m;
    const auto& list = patternPresets();
    const char* sections[] { "Drums", "Bass / lead lines", "Arpeggiator" };
    for (int mode = 0; mode < 3; ++mode)
    {
        m.addSectionHeader (sections[mode]);
        for (int i = 0; i < (int) list.size(); ++i)
            if ((int) list[(size_t) i].mode == mode)
                m.addItem (i + 1, juce::String (list[(size_t) i].name) + "   (" + list[(size_t) i].genre + ")");
    }
    const int id = t->id;
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&presets), [this, id] (int r)
    {
        auto* tr = ctx.engine.findTrack (id);
        if (r <= 0 || tr == nullptr) return;
        {
            Engine::ScopedEdit e (ctx.engine, "Pattern preset");
            applyPreset (tr->pattern, r - 1, ctx.engine.songKey);
            tr->needsAllNotesOff = true;
        }
        if (tr->pattern.mode != StepPattern::Mode::drums)
        {
            int lowest = 127;
            for (auto& st : tr->pattern.edit().lane) if (st.on) lowest = juce::jmin (lowest, st.note);
            noteBase = juce::jlimit (12, 96, lowest == 127 ? 36 : lowest - 2);
        }
        refresh();
    });
}

void StepView::showCopyMenu()
{
    auto* t = track();
    if (t == nullptr) return;
    const char* names[] { "A", "B", "Fill" };
    juce::PopupMenu m;
    for (int i = 0; i < 3; ++i)
        if (i != t->pattern.editSlot)
            m.addItem (i + 1, "Copy to pattern " + juce::String (names[i]));
    m.addSeparator();
    m.addItem (10, "Shift steps left");
    m.addItem (11, "Shift steps right");
    m.addItem (12, "New random seed for chance steps");
    const int id = t->id;
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&copySlot), [this, id] (int r)
    {
        auto* tr = ctx.engine.findTrack (id);
        if (r <= 0 || tr == nullptr) return;
        Engine::ScopedEdit e (ctx.engine, r <= 3 ? "Copy pattern" : "Edit pattern");
        auto& p = tr->pattern;
        auto& slot = p.edit();
        if (r <= 3) p.slots[r - 1] = slot;
        else if (r == 12) p.seed = juce::Random::getSystemRandom().nextInt (1 << 30);
        else
        {
            auto rotate = [r] (Step* steps, int len)
            {
                if (len < 2) return;
                if (r == 10) std::rotate (steps, steps + 1, steps + len);
                else std::rotate (steps, steps + len - 1, steps + len);
            };
            if (p.mode == StepPattern::Mode::drums)
                for (int row = 0; row < StepPattern::numRows; ++row) rotate (slot.drums[row], p.rowLength[row]);
            else
                rotate (slot.lane, p.laneLength);
        }
        edited();
    });
}

void StepView::mouseDown (const juce::MouseEvent& m)
{
    if (m.eventComponent == &keyLabel)
    {
        showSongKeyMenu (ctx, &keyLabel, [this] { ctx.refreshAll(); });
        return;
    }
    for (int r = 0; r < rowNames.size(); ++r)
        if (m.eventComponent == rowNames[r])
        {
            selectedRow = r;
            edited();
        }
}

void StepView::updateModeControls()
{
    auto* t = track();
    const bool has = t != nullptr;
    const auto mode = has ? t->pattern.mode : StepPattern::Mode::drums;
    const bool drums = mode == StepPattern::Mode::drums, notes = mode == StepPattern::Mode::notes, arp = mode == StepPattern::Mode::arp;

    for (auto* c : { (juce::Component*) &enabled, (juce::Component*) &swing, (juce::Component*) &swingLabel, (juce::Component*) &clear,
                     (juce::Component*) &chooseInstrument, (juce::Component*) &presets, (juce::Component*) &copySlot,
                     (juce::Component*) &chain, (juce::Component*) &chainLabel, (juce::Component*) paramLane.get() })
        c->setVisible (has);
    for (auto& b : modeButtons) b.setVisible (has);
    for (auto& b : slotButtons) b.setVisible (has);
    drumGrid->setVisible (has && drums);
    noteGrid->setVisible (has && notes);
    rhythm->setVisible (has && arp);
    for (int r = 0; r < StepPattern::numRows; ++r)
    {
        rowNames[r]->setVisible (has && drums);
        rowNotes[r]->setVisible (has && drums);
        rowLengths[r]->setVisible (has && drums);
    }
    for (auto* c : { (juce::Component*) &laneLength, (juce::Component*) &lengthLabel })
        c->setVisible (has && ! drums);
    for (auto* c : { (juce::Component*) &keyLockButton, (juce::Component*) &octDown, (juce::Component*) &octUp })
        c->setVisible (has && notes);
    keyLabel.setVisible (has && ! drums);
    for (auto* c : { (juce::Component*) &arpOrder, (juce::Component*) &arpRate, (juce::Component*) &arpOctaves })
        c->setVisible (has && arp);
    // Length and slide only mean something for pitched notes
    for (int i = 0; i < 5; ++i)
        paramTabs[i].setVisible (has && (i < 3 || ! drums));
    if (drums && laneParam > pChance) laneParam = pAccent;
}

void StepView::refresh()
{
    auto* t = track();
    const bool has = t != nullptr;
    title.setText (has ? t->name + "  -  " + (t->instrument.instance ? t->instrument.instance->getName() : juce::String ("no instrument yet"))
                       : juce::String ("Select an instrument track (or make a drum track) to use the step sequencer"),
                   juce::dontSendNotification);
    updateModeControls();
    if (has)
    {
        auto& p = t->pattern;
        enabled.setToggleState (p.enabled, juce::dontSendNotification);
        swing.setValue (p.swing * 100.0, juce::dontSendNotification);
        for (int i = 0; i < 3; ++i)
        {
            modeButtons[i].setToggleState ((int) p.mode == i, juce::dontSendNotification);
            slotButtons[i].setToggleState (p.editSlot == i, juce::dontSendNotification);
        }
        if (! chain.hasKeyboardFocus (true))
            chain.setText (p.chain, false);
        laneLength.setValue (p.laneLength, juce::dontSendNotification);
        keyLockButton.setToggleState (p.keyLock, juce::dontSendNotification);
        arpOrder.setSelectedId ((int) p.arpOrder + 1, juce::dontSendNotification);
        arpRate.setSelectedId (p.arpRate + 1, juce::dontSendNotification);
        arpOctaves.setSelectedId (p.arpOctaves, juce::dontSendNotification);
        for (int r = 0; r < StepPattern::numRows; ++r)
        {
            rowNames[r]->setText (p.rowNames[r], juce::dontSendNotification);
            rowNames[r]->setColour (juce::Label::textColourId, r == selectedRow ? theme::amber : theme::text);
            rowNotes[r]->setValue (p.rowNotes[r], juce::dontSendNotification);
            rowLengths[r]->setValue (p.rowLength[r], juce::dontSendNotification);
        }
        for (int i = 0; i < 5; ++i)
            paramTabs[i].setToggleState (laneParam == i, juce::dontSendNotification);
        const auto& key = ctx.engine.songKey;
        keyLabel.setText ("Key: " + (key.isSet() ? keys::describe (key) : juce::String ("not set (click)")), juce::dontSendNotification);
        keyLabel.setColour (juce::Label::textColourId, key.isSet() ? theme::amber : theme::muted);

        juce::String help;
        if (p.mode == StepPattern::Mode::drums)
            help = "Click squares to add hits (drag to paint). Right-click or Shift-click = accent. Click a row name, then use "
                   "the lane below for accents, rolls and chance. Row lengths under 16 make polymeter grooves.";
        else if (p.mode == StepPattern::Mode::notes)
            help = "Click to place a note on a step (click it again to remove it, drag across to draw a run). With Key lock, "
                   "notes snap to the song key. The lane below sets length, accent, slide, rolls and chance.";
        else
            help = "Hold a chord on the keyboard (or laptop keys), or draw chords in a MIDI clip on this track: the arpeggiator "
                   "plays them in this rhythm. Drag across the top row to set which steps play.";
        hint.setText (help + "  " + paramHelp[juce::jlimit (0, 4, laneParam)], juce::dontSendNotification);
    }
    else
        hint.setText ({}, juce::dontSendNotification);
    makeDrums.setVisible (true);
    stopStealingFocus (*this);
    chain.setWantsKeyboardFocus (true);
    resized();
    edited();
}

void StepView::resized()
{
    auto r = getLocalBounds().reduced (16, 10);
    auto top = r.removeFromTop (30);
    makeDrums.setBounds (top.removeFromRight (200));
    top.removeFromRight (8);
    chooseInstrument.setBounds (top.removeFromRight (150));
    title.setBounds (top);
    r.removeFromTop (8);

    auto bar1 = r.removeFromTop (30);
    enabled.setBounds (bar1.removeFromLeft (100));
    for (auto& b : modeButtons) { b.setBounds (bar1.removeFromLeft (62)); bar1.removeFromLeft (2); }
    bar1.removeFromLeft (14);
    for (auto& b : slotButtons) { b.setBounds (bar1.removeFromLeft (b.getButtonText() == "Fill" ? 44 : 32)); bar1.removeFromLeft (2); }
    bar1.removeFromLeft (8);
    chainLabel.setBounds (bar1.removeFromLeft (64));
    chain.setBounds (bar1.removeFromLeft (80).reduced (0, 2));
    bar1.removeFromLeft (12);
    clear.setBounds (bar1.removeFromRight (64)); bar1.removeFromRight (4);
    copySlot.setBounds (bar1.removeFromRight (70)); bar1.removeFromRight (4);
    presets.setBounds (bar1.removeFromRight (130)); bar1.removeFromRight (10);
    swingLabel.setBounds (bar1.removeFromLeft (44));
    swing.setBounds (bar1.removeFromLeft (juce::jmin (150, bar1.getWidth())));
    r.removeFromTop (6);

    auto bar2 = r.removeFromTop (28);
    lengthLabel.setBounds (bar2.removeFromLeft (44));
    laneLength.setBounds (bar2.removeFromLeft (90)); bar2.removeFromLeft (10);
    keyLockButton.setBounds (bar2.removeFromLeft (90)); bar2.removeFromLeft (4);
    octDown.setBounds (bar2.removeFromLeft (52)); bar2.removeFromLeft (2);
    octUp.setBounds (bar2.removeFromLeft (52)); bar2.removeFromLeft (10);
    arpOrder.setBounds (bar2.removeFromLeft (110)); bar2.removeFromLeft (4);
    arpRate.setBounds (bar2.removeFromLeft (120)); bar2.removeFromLeft (4);
    arpOctaves.setBounds (bar2.removeFromLeft (100)); bar2.removeFromLeft (10);
    keyLabel.setBounds (bar2);
    r.removeFromTop (6);

    hint.setBounds (r.removeFromBottom (36));
    r.removeFromBottom (4);
    auto lane = r.removeFromBottom (juce::jlimit (50, 80, r.getHeight() / 5));
    auto tabs = r.removeFromBottom (26);
    r.removeFromBottom (6);

    auto* t = track();
    const auto mode = t != nullptr ? t->pattern.mode : StepPattern::Mode::drums;
    const int labelW = 130, noteW = 92, lenW = 80;
    const int leftW = mode == StepPattern::Mode::drums ? labelW + noteW + lenW + 12 : NoteGrid::labelW;

    tabs.removeFromLeft (leftW);
    for (int i = 0; i < 5; ++i)
        if (paramTabs[i].isVisible()) { paramTabs[i].setBounds (tabs.removeFromLeft (76)); tabs.removeFromLeft (3); }

    if (mode == StepPattern::Mode::drums)
    {
        const int rowH = juce::jlimit (26, 60, r.getHeight() / StepPattern::numRows);
        auto grid = r.withHeight (rowH * StepPattern::numRows);
        auto left = grid.removeFromLeft (leftW);
        for (int row = 0; row < StepPattern::numRows; ++row)
        {
            auto line = left.removeFromTop (rowH);
            rowNames[row]->setBounds (line.removeFromLeft (labelW));
            rowNotes[row]->setBounds (line.removeFromLeft (noteW).withSizeKeepingCentre (noteW - 4, 26));
            rowLengths[row]->setBounds (line.removeFromLeft (lenW).withSizeKeepingCentre (lenW - 4, 26));
        }
        drumGrid->setBounds (grid);
        paramLane->labelW = leftW;
        paramLane->setBounds (lane);
    }
    else if (mode == StepPattern::Mode::notes)
    {
        noteGrid->setBounds (r);
        paramLane->labelW = NoteGrid::labelW;
        paramLane->setBounds (lane);
    }
    else
    {
        rhythm->labelW = NoteGrid::labelW;
        rhythm->setBounds (r.removeFromTop (juce::jlimit (48, 110, r.getHeight() / 2)));
        paramLane->labelW = NoteGrid::labelW;
        paramLane->setBounds (lane);
    }
}

void StepView::paint (juce::Graphics& g)
{
    g.fillAll (theme::bg);
    auto* t = track();
    if (t != nullptr && t->pattern.mode == StepPattern::Mode::arp && rhythm->isVisible())
    {
        // Show what the arpeggiator is holding right now
        int held[64];
        const int n = heldNotesAt (*t, ctx.engine.getPositionBeats(), true, held, 64);
        juce::String s = "Holding: ";
        if (n == 0) s << "nothing - hold a chord on the keyboard, or draw one in a MIDI clip on this track";
        for (int i = 0; i < n; ++i) s << keys::noteNames()[held[i] % 12] << (held[i] / 12 - 2) << "  ";
        g.setColour (n > 0 ? theme::green : theme::muted);
        g.setFont (juce::FontOptions (14.0f, juce::Font::bold));
        auto area = rhythm->getBounds().translated (0, rhythm->getHeight() + 8).withHeight (22);
        g.drawText (s, area, juce::Justification::centredLeft);
        g.setColour (theme::muted);
        g.setFont (juce::FontOptions (13.0f));
        g.drawMultiLineText ("Top row: which steps play.  Order, speed and octaves are above.  "
                             "Try Up-down at 1/8 for darkwave, Up at 1/16 over two octaves for synthpop, "
                             "or Chord with gaps in the rhythm for EBM stabs. Use Roll and Chance below for movement.",
                             area.getX(), area.getBottom() + 20, juce::jmin (900, area.getWidth()));
    }
    if (t != nullptr && t->pattern.mode == StepPattern::Mode::drums && drumGrid->isVisible())
    {
        // Column headings over the row controls
        g.setColour (theme::muted);
        g.setFont (juce::FontOptions (11.0f));
        const auto y = drumGrid->getY() - 16;
        g.drawText ("Row (click to edit below)", rowNames[0]->getX(), y, 160, 14, juce::Justification::centredLeft);
        g.drawText ("Note", rowNotes[0]->getX(), y, rowNotes[0]->getWidth(), 14, juce::Justification::centredLeft);
        g.drawText ("Steps", rowLengths[0]->getX(), y, rowLengths[0]->getWidth(), 14, juce::Justification::centredLeft);
    }
}

void StepView::timerCallback()
{
    if (! isShowing()) return;
    auto* t = track();
    int now = -1;
    if (t != nullptr && ctx.engine.playing)
        now = (int) std::floor (ctx.engine.getPositionBeats() * 24.0);   // fine enough for 1/32 and triplets
    if (now != lastBeatStep)
    {
        lastBeatStep = now;
        edited();
    }
    if (t != nullptr && t->pattern.mode == StepPattern::Mode::arp)
        repaint (rhythm->getBounds().translated (0, rhythm->getHeight() + 8).withHeight (22));
    // keep the labels in step with undo/redo or a key change made elsewhere
    if (t != nullptr && (int) t->pattern.mode != lastMode) { lastMode = (int) t->pattern.mode; refresh(); }
}

} // namespace carrageenan
