#include "Views.h"
#include "Dialogs.h"

namespace carrageenan
{

// ============================================================================
//  Ruler: bar numbers, click to move the playhead, drag to set the loop
// ============================================================================
class ArrangeView::Ruler : public juce::Component
{
public:
    explicit Ruler (ArrangeView& o) : owner (o) {}
    void paint (juce::Graphics& g) override
    {
        auto& e = owner.ctx.engine;
        g.fillAll (theme::sidebar);
        // loop region
        if (e.looping || dragging)
        {
            const int x0 = owner.xForBeat (e.loopStart), x1 = owner.xForBeat (e.loopEnd);
            g.setColour (theme::amber.withAlpha (e.looping ? 0.8f : 0.35f));
            g.fillRect (x0, 0, x1 - x0, 6);
        }
        g.setFont (juce::FontOptions (11.0f));
        const int firstBar = juce::jmax (0, (int) (owner.scrollBeats / 4.0));
        for (int bar = firstBar; ; ++bar)
        {
            const int x = owner.xForBeat (bar * 4.0);
            if (x > getWidth()) break;
            g.setColour (theme::border);
            g.drawVerticalLine (x, 8.0f, (float) getHeight());
            if (owner.pixelsPerBeat * 4 > 26 || bar % 4 == 0)
            {
                g.setColour (theme::muted);
                g.drawText (juce::String (bar + 1), x + 4, 8, 40, getHeight() - 8, juce::Justification::centredLeft);
            }
        }
        g.setColour (theme::border);
        g.drawHorizontalLine (getHeight() - 1, 0, (float) getWidth());
    }
    void mouseDown (const juce::MouseEvent& m) override
    {
        dragStart = owner.snap (owner.beatForX (m.x), false);
        if (! m.mods.isShiftDown())
            owner.ctx.engine.setPositionBeats (owner.snap (owner.beatForX (m.x), true));
    }
    void mouseDrag (const juce::MouseEvent& m) override
    {
        if (! m.mods.isShiftDown() && std::abs (m.getDistanceFromDragStartX()) < 6) return;
        dragging = true;
        auto& e = owner.ctx.engine;
        const double b = owner.snap (owner.beatForX (m.x), false);
        e.loopStart = juce::jmin (dragStart, b);
        e.loopEnd = juce::jmax (dragStart + 4.0, b);
        if (b < dragStart) e.loopEnd = dragStart;
        e.looping = true;
        repaint();
    }
    void mouseUp (const juce::MouseEvent&) override { dragging = false; owner.ctx.engine.markDirty(); repaint(); }
private:
    ArrangeView& owner;
    double dragStart = 0;
    bool dragging = false;
};

// ============================================================================
//  Playhead overlay (only repaints the thin strip that moves)
// ============================================================================
class ArrangeView::Playhead : public juce::Component
{
public:
    explicit Playhead (ArrangeView& o) : owner (o) { setInterceptsMouseClicks (false, false); }
    void paint (juce::Graphics& g) override
    {
        g.setColour (owner.ctx.engine.recording ? theme::red : theme::green);
        g.fillRect (lastX - 1, 0, 2, getHeight());
    }
    void update()
    {
        const int x = owner.xForBeat (owner.ctx.engine.getPositionBeats());
        if (x != lastX)
        {
            repaint (lastX - 2, 0, 4, getHeight());
            lastX = x;
            repaint (lastX - 2, 0, 4, getHeight());
        }
    }
private:
    ArrangeView& owner;
    int lastX = -10;
};

// ============================================================================
//  Track header
// ============================================================================
class ArrangeView::Header : public juce::Component
{
public:
    Header (ArrangeView& o, Track& t) : owner (o), track (t)
    {
        addAndMakeVisible (name);
        name.setText (t.name, juce::dontSendNotification);
        name.setFont (juce::FontOptions (14.0f, juce::Font::bold));
        name.setEditable (false, true, false);
        name.onTextChange = [this] { Engine::ScopedEdit e (owner.ctx.engine, "Rename track"); track.name = name.getText(); };
        name.setInterceptsMouseClicks (false, false);

        addAndMakeVisible (sub);
        sub.setColour (juce::Label::textColourId, theme::muted);
        sub.setFont (juce::FontOptions (11.0f));
        sub.setInterceptsMouseClicks (false, false);

        auto setupToggle = [this] (juce::TextButton& b, const juce::String& text, juce::Colour on)
        {
            addAndMakeVisible (b);
            b.setButtonText (text);
            b.setClickingTogglesState (true);
            b.setColour (juce::TextButton::buttonOnColourId, on);
            b.setColour (juce::TextButton::textColourOnId, theme::deep);
        };
        setupToggle (mute, "M", theme::amber);
        setupToggle (solo, "S", theme::green);
        setupToggle (arm, "R", theme::red);
        setupToggle (monitor, "In", theme::blue);
        mute.setTooltip ("Mute");
        solo.setTooltip ("Solo");
        arm.setTooltip (t.type == TrackType::audio ? "Arm for recording audio" : "Arm for recording MIDI from your keyboard");
        monitor.setTooltip ("Hear the input live (use headphones to avoid feedback)");
        mute.setToggleState (t.mute, juce::dontSendNotification);
        solo.setToggleState (t.solo, juce::dontSendNotification);
        arm.setToggleState (t.armed, juce::dontSendNotification);
        monitor.setToggleState (t.monitor, juce::dontSendNotification);
        mute.onClick = [this] { Engine::ScopedEdit e (owner.ctx.engine, "Mute"); track.mute = mute.getToggleState(); };
        solo.onClick = [this] { Engine::ScopedEdit e (owner.ctx.engine, "Solo"); track.solo = solo.getToggleState(); };
        arm.onClick = [this] { track.armed = arm.getToggleState(); if (track.armed && track.type == TrackType::instrument) owner.ctx.engine.selectedTrackId = track.id; owner.repaintLanes(); };
        monitor.onClick = [this] { track.monitor = monitor.getToggleState(); };
        monitor.setVisible (t.type == TrackType::audio);

        addAndMakeVisible (volume);
        volume.setSliderStyle (juce::Slider::LinearBar);
        volume.setRange (-60.0, 6.0, 0.1);
        volume.setSkewFactorFromMidPoint (-12.0);
        volume.setValue (t.volumeDb, juce::dontSendNotification);
        volume.setTextValueSuffix (" dB");
        volume.setDoubleClickReturnValue (true, 0.0);
        volume.onValueChange = [this] { owner.ctx.engine.checkpointCoalesced ("vol" + juce::String (track.id), "Volume"); track.volumeDb = (float) volume.getValue(); owner.ctx.engine.markDirty(); };

        addAndMakeVisible (menu);
        menu.setButtonText ("...");
        menu.onClick = [this] { showMenu(); };
        updateSub();
    }

    void updateSub()
    {
        juce::String s = track.type == TrackType::audio ? "AUDIO" : "INSTRUMENT";
        if (track.type == TrackType::instrument)
            s << " - " << (track.instrument.instance ? track.instrument.instance->getName() : juce::String ("no instrument"));
        else
            s << " - Input " << (track.inputChannel + 1) << (track.stereoInput ? "+" + juce::String (track.inputChannel + 2) : juce::String());
        if (! track.effects.empty())
            s << " - " << (int) track.effects.size() << " FX";
        if (track.duckSourceId != 0)
            if (auto* src = owner.ctx.engine.findTrack (track.duckSourceId))
                s << " - ducks to " << src->name;
        if (track.frozen)
            s = "FROZEN (plugins off) - " + s;
        sub.setText (s, juce::dontSendNotification);
        sub.setColour (juce::Label::textColourId, track.frozen ? juce::Colour (0xff7dd3fc) : theme::muted);
    }

    void paint (juce::Graphics& g) override
    {
        const bool selected = owner.ctx.engine.selectedTrackId == track.id;
        g.fillAll (selected ? theme::panel2 : theme::panel);
        g.setColour (track.colour);
        g.fillRoundedRectangle (8.0f, 10.0f, 4.0f, (float) getHeight() - 20.0f, 2.0f);
        g.setColour (theme::border);
        g.drawVerticalLine (getWidth() - 1, 0, (float) getHeight());
        g.drawHorizontalLine (getHeight() - 1, 0, (float) getWidth());
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (10, 8).withTrimmedLeft (12);
        auto top = r.removeFromTop (20);
        menu.setBounds (top.removeFromRight (30));
        name.setBounds (top);
        sub.setBounds (r.removeFromTop (16));
        r.removeFromTop (4);
        auto row = r.removeFromTop (24);
        for (auto* b : { &mute, &solo, &arm, &monitor })
            if (b->isVisible())
            {
                b->setBounds (row.removeFromLeft (b == &monitor ? 30 : 26));
                row.removeFromLeft (3);
            }
        row.removeFromLeft (4);
        volume.setBounds (row);
    }

    void mouseDown (const juce::MouseEvent& m) override
    {
        owner.ctx.engine.selectedTrackId = track.id;
        owner.repaintLanes();
        if (m.mods.isPopupMenu()) showMenu();
    }
    void mouseDoubleClick (const juce::MouseEvent&) override { name.showEditor(); }

private:
    void showMenu()
    {
        auto& e = owner.ctx.engine;
        juce::PopupMenu m;
        m.addItem (1, "Rename");
        if (track.type == TrackType::instrument)
        {
            m.addItem (2, "Choose instrument...");
            m.addItem (3, "Show instrument window", track.instrument.instance != nullptr);
            m.addItem (9, "Open step sequencer");
        }
        else
        {
            juce::PopupMenu inputs;
            int numIn = 2;
            if (auto* d = e.deviceManager.getCurrentAudioDevice())
                numIn = juce::jmax (1, d->getActiveInputChannels().countNumberOfSetBits());
            for (int i = 0; i < numIn; ++i)
                inputs.addItem (100 + i, "Input " + juce::String (i + 1) + " (mono)", true, ! track.stereoInput && track.inputChannel == i);
            for (int i = 0; i + 1 < numIn; i += 2)
                inputs.addItem (200 + i, "Inputs " + juce::String (i + 1) + "+" + juce::String (i + 2) + " (stereo)", true, track.stereoInput && track.inputChannel == i);
            m.addSubMenu ("Record from", inputs);
            m.addItem (10, "Tuner...");
            m.addItem (8, "Import audio file...");
        }
        m.addSeparator();
        if (track.frozen) m.addItem (11, "Unfreeze (to edit)");
        else m.addItem (12, "Freeze (saves CPU and battery)", owner.ctx.engine.hasContentToRender (track));
        m.addItem (13, "Sidechain / duck...");
        m.addSeparator();
        m.addItem (4, "Move up");
        m.addItem (5, "Move down");
        m.addItem (6, "Change colour");
        m.addSeparator();
        m.addItem (7, "Delete track");

        juce::Component::SafePointer<Header> safe (this);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&menu), [safe] (int r)
        {
            if (safe == nullptr || r == 0) return;
            auto& self = *safe;
            auto& ctx = self.owner.ctx;
            const int id = self.track.id;
            if (r == 1) self.name.showEditor();
            else if (r == 2) choosePlugin (ctx.engine, true, &self.menu, [&ctx, id] (const juce::PluginDescription& d) { loadInstrumentWithFeedback (ctx, id, d); });
            else if (r == 3 && self.track.instrument.instance) ctx.windows.show (*self.track.instrument.instance, self.track.name + " - " + self.track.instrument.instance->getName());
            else if (r == 4) { ctx.engine.moveTrack (id, -1); ctx.refreshAll(); }
            else if (r == 5) { ctx.engine.moveTrack (id, 1); ctx.refreshAll(); }
            else if (r == 6) { { Engine::ScopedEdit e (ctx.engine, "Change colour"); self.track.colour = colourForIndex (juce::Random::getSystemRandom().nextInt (8)); } ctx.refreshAll(); }
            else if (r == 7) { ctx.engine.removeTrack (id); ctx.refreshAll(); }
            else if (r == 9) { if (ctx.openSteps) ctx.openSteps (id); }
            else if (r == 10) { ctx.engine.selectedTrackId = id; showTuner (ctx); }
            else if (r == 11) { ctx.engine.unfreeze (id); ctx.refreshAll(); }
            else if (r == 12) freezeTrack (ctx, id);
            else if (r == 13) showDuckMenu (ctx, id, &self.menu);
            else if (r == 8)
            {
                auto chooser = std::make_shared<juce::FileChooser> ("Import audio", juce::File(), "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3");
                chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                      [chooser, &ctx, id] (const juce::FileChooser& fc)
                {
                    auto f = fc.getResult();
                    if (! f.existsAsFile()) return;
                    if (auto* t = ctx.engine.findTrack (id))
                    {
                        juce::String err;
                        if (! ctx.engine.addAudioClipFromFile (*t, f, ctx.engine.getPositionBeats(), true, err))
                            showMessage ("Import", err);
                        ctx.refreshAll();
                        if (err.isEmpty())
                            analyseClips (ctx, { { id, (int) t->audioClips.size() - 1 } }, true);
                    }
                });
            }
            else if (r >= 200) { self.track.inputChannel = r - 200; self.track.stereoInput = true; self.updateSub(); }
            else if (r >= 100) { self.track.inputChannel = r - 100; self.track.stereoInput = false; self.updateSub(); }
        });
    }

    ArrangeView& owner;
    Track& track;
    juce::Label name, sub;
    juce::TextButton mute, solo, arm, monitor, menu;
    juce::Slider volume;
};

// ============================================================================
//  Track lane: clips on the timeline
// ============================================================================
class ArrangeView::Lane : public juce::Component, public juce::SettableTooltipClient
{
public:
    Lane (ArrangeView& o, Track& t) : owner (o), track (t)
    {
        setTooltip (t.type == TrackType::instrument ? "Double-click to add a MIDI clip. Double-click a clip to edit notes."
                                                    : "Drop audio files here, or arm (R) and press Record.");
    }

    void paint (juce::Graphics& g) override
    {
        const bool selectedTrack = owner.ctx.engine.selectedTrackId == track.id;
        g.fillAll (selectedTrack ? theme::bg.brighter (0.03f) : theme::bg);
        const int firstBar = juce::jmax (0, (int) (owner.scrollBeats / 4.0));
        for (int bar = firstBar; ; ++bar)
        {
            const int x = owner.xForBeat (bar * 4.0);
            if (x > getWidth()) break;
            g.setColour (theme::panel2);
            g.drawVerticalLine (x, 0, (float) getHeight());
        }
        g.setColour (theme::panel2);
        g.drawHorizontalLine (getHeight() - 1, 0, (float) getWidth());

        juce::ScopedLock sl (owner.ctx.engine.lock);
        const double spb = owner.ctx.engine.samplesPerBeat();
        for (int i = 0; i < (int) track.audioClips.size(); ++i)
        {
            auto& c = track.audioClips[(size_t) i];
            const double lenBeats = c.lengthSeconds() * owner.ctx.engine.getSampleRate() / spb;
            juce::String label = c.name;
            const auto pl = pitchLabel (c);
            if (pl.isNotEmpty()) label << "  [" << pl << "]";
            const auto tl = tempoLabel (c);
            if (tl.isNotEmpty()) label << "   " << tl;
            if (c.analysed && c.keyInfo.isNotEmpty()) label << "   " << c.keyInfo;
            drawClip (g, c.start, lenBeats, label, false, i);
            drawWave (g, c, clipRect (c.start, lenBeats));
        }
        for (int i = 0; i < (int) track.midiClips.size(); ++i)
        {
            auto& c = track.midiClips[(size_t) i];
            drawClip (g, c.start, c.length, c.name, true, i);
            drawNotes (g, c, clipRect (c.start, c.length));
        }
        if (track.frozen)
        {
            g.setColour (juce::Colour (0xff7dd3fc).withAlpha (0.10f));
            g.fillRect (getLocalBounds());
            g.setColour (juce::Colour (0xff7dd3fc));
            g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
            g.drawText ("FROZEN - playing a rendered copy. Unfreeze (... menu) to edit.", getLocalBounds().reduced (12, 6),
                        juce::Justification::bottomRight);
        }
        if (track.pattern.enabled && track.midiClips.empty())
        {
            g.setColour (track.colour.withAlpha (0.12f));
            g.fillRect (getLocalBounds().reduced (0, 10));
            g.setColour (theme::muted);
            g.setFont (juce::FontOptions (11.0f));
            const auto mode = track.pattern.mode;
            g.drawText (mode == StepPattern::Mode::arp ? "Arpeggiator on: hold a chord on the keyboard, or add a MIDI clip of chords here"
                        : mode == StepPattern::Mode::notes ? "Step sequencer line plays all through the song"
                                                           : "Step pattern plays all through the song",
                        getLocalBounds().reduced (12, 10), juce::Justification::centredLeft);
        }
    }

    juce::Rectangle<int> clipRect (double start, double len) const
    {
        const int x0 = owner.xForBeat (start), x1 = owner.xForBeat (start + len);
        return { x0, 8, juce::jmax (4, x1 - x0), getHeight() - 16 };
    }

    void drawClip (juce::Graphics& g, double start, double len, const juce::String& name, bool midi, int index)
    {
        auto r = clipRect (start, len);
        if (r.getRight() < 0 || r.getX() > getWidth()) return;
        const bool sel = owner.selection.trackId == track.id && owner.selection.midi == midi && owner.selection.index == index;
        g.setColour (track.colour.darker (1.6f));
        g.fillRoundedRectangle (r.toFloat(), 5.0f);
        g.setColour (sel ? theme::text : track.colour);
        g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 5.0f, sel ? 2.0f : 1.0f);
        auto top = r.removeFromTop (18);
        g.setColour (track.colour);
        g.fillRoundedRectangle (top.toFloat(), 5.0f);
        g.setColour (theme::deep);
        g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
        g.drawText (name, top.reduced (6, 0), juce::Justification::centredLeft, true);
    }

    void drawWave (juce::Graphics& g, const AudioClip& c, juce::Rectangle<int> r)
    {
        if (c.buffer == nullptr) return;
        r = r.withTrimmedTop (18).reduced (0, 4);
        const auto& b = *c.buffer;
        const int offset = (int) (c.playOffsetSeconds() * c.bufferRate);
        const double samplesPerPixel = (owner.ctx.engine.samplesPerBeat() / owner.pixelsPerBeat) * (c.bufferRate / owner.ctx.engine.getSampleRate());
        const float mid = (float) r.getCentreY(), half = r.getHeight() * 0.5f;
        g.setColour (track.colour.withAlpha (0.85f));
        const int xStart = juce::jmax (r.getX(), 0), xEnd = juce::jmin (r.getRight(), getWidth());
        for (int x = xStart; x < xEnd; ++x)
        {
            const int s0 = offset + (int) ((x - r.getX()) * samplesPerPixel);
            const int s1 = juce::jmin (b.getNumSamples(), s0 + juce::jmax (1, (int) samplesPerPixel));
            if (s0 >= b.getNumSamples()) break;
            float peak = 0.0f;
            const int stride = juce::jmax (1, (s1 - s0) / 64);
            for (int s = s0; s < s1; s += stride)
                peak = juce::jmax (peak, std::abs (b.getSample (0, s)));
            g.drawVerticalLine (x, mid - peak * half, mid + peak * half + 1.0f);
        }
    }

    void drawNotes (juce::Graphics& g, const MidiClip& c, juce::Rectangle<int> r)
    {
        if (c.notes.empty()) return;
        r = r.withTrimmedTop (18).reduced (0, 4);
        int lo = 127, hi = 0;
        for (auto& n : c.notes) { lo = juce::jmin (lo, n.pitch); hi = juce::jmax (hi, n.pitch); }
        const int range = juce::jmax (12, hi - lo + 1);
        g.setColour (track.colour.brighter (0.3f));
        for (auto& n : c.notes)
        {
            if (n.start >= c.length) continue;
            const float x = (float) r.getX() + (float) (n.start * owner.pixelsPerBeat);
            const float w = juce::jmax (2.0f, (float) (juce::jmin (n.length, c.length - n.start) * owner.pixelsPerBeat) - 1.0f);
            const float y = (float) r.getBottom() - (float) (n.pitch - lo + 1) * r.getHeight() / (float) range;
            g.fillRect (x, y, w, juce::jmax (2.0f, (float) r.getHeight() / range - 1.0f));
        }
    }

    // --- Mouse: select, move, resize, create ----------------------------------
    struct Hit { bool midi = false; int index = -1; bool edge = false; };
    Hit hitClip (juce::Point<int> p)
    {
        juce::ScopedLock sl (owner.ctx.engine.lock);
        const double spb = owner.ctx.engine.samplesPerBeat();
        for (int i = (int) track.midiClips.size(); --i >= 0;)
        {
            auto& c = track.midiClips[(size_t) i];
            auto r = clipRect (c.start, c.length);
            if (r.contains (p)) return { true, i, p.x > r.getRight() - 8 };
        }
        for (int i = (int) track.audioClips.size(); --i >= 0;)
        {
            auto& c = track.audioClips[(size_t) i];
            if (clipRect (c.start, c.lengthSeconds() * owner.ctx.engine.getSampleRate() / spb).contains (p)) return { false, i, false };
        }
        return {};
    }

    void mouseMove (const juce::MouseEvent& m) override
    {
        auto h = hitClip (m.getPosition());
        setMouseCursor (h.edge ? juce::MouseCursor::LeftRightResizeCursor : h.index >= 0 ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
    }

    void mouseDown (const juce::MouseEvent& m) override
    {
        owner.ctx.engine.selectedTrackId = track.id;
        if (track.frozen) { drag = {}; owner.selection = {}; owner.repaintLanes(); return; }
        drag = hitClip (m.getPosition());
        owner.selection = { track.id, drag.midi, drag.index };
        dragUndoSaved = false;
        if (drag.index >= 0)
        {
            juce::ScopedLock sl (owner.ctx.engine.lock);
            dragStartBeat = drag.midi ? track.midiClips[(size_t) drag.index].start : track.audioClips[(size_t) drag.index].start;
            dragStartLen = drag.midi ? track.midiClips[(size_t) drag.index].length : 0.0;
        }
        owner.repaintLanes();
        if (m.mods.isPopupMenu() && drag.index >= 0)
            clipMenu();
    }

    void mouseDrag (const juce::MouseEvent& m) override
    {
        if (drag.index < 0 || m.mods.isPopupMenu()) return;
        if (std::abs (m.getDistanceFromDragStartX()) < 3) return;
        const double delta = m.getDistanceFromDragStartX() / owner.pixelsPerBeat;
        // one undo step per drag, saved when the clip first moves (a plain click adds nothing)
        Engine::ScopedEdit e (owner.ctx.engine, drag.edge ? "Resize clip" : "Move clip", ! dragUndoSaved);
        dragUndoSaved = true;
        if (drag.midi)
        {
            if (drag.index >= (int) track.midiClips.size()) return;
            auto& c = track.midiClips[(size_t) drag.index];
            if (drag.edge) c.length = juce::jmax (1.0, owner.snap (dragStartLen + delta, m.mods.isAltDown()));
            else           c.start = juce::jmax (0.0, owner.snap (dragStartBeat + delta, m.mods.isAltDown()));
        }
        else
        {
            if (drag.index >= (int) track.audioClips.size()) return;
            track.audioClips[(size_t) drag.index].start = juce::jmax (0.0, owner.snap (dragStartBeat + delta, m.mods.isAltDown()));
        }
        repaint();
    }

    void mouseDoubleClick (const juce::MouseEvent& m) override
    {
        auto h = hitClip (m.getPosition());
        if (track.type != TrackType::instrument || track.frozen) return;
        if (h.midi && h.index >= 0)
        {
            if (owner.ctx.openPianoRoll) owner.ctx.openPianoRoll (track.id, h.index);
            return;
        }
        MidiClip c;
        c.name = "Clip " + juce::String ((int) track.midiClips.size() + 1);
        c.start = std::floor (owner.beatForX (m.x) / 4.0) * 4.0;
        c.length = 16.0;
        {
            Engine::ScopedEdit e (owner.ctx.engine, "New clip");
            track.midiClips.push_back (c);
        }
        owner.selection = { track.id, true, (int) track.midiClips.size() - 1 };
        repaint();
        if (owner.ctx.openPianoRoll) owner.ctx.openPianoRoll (track.id, (int) track.midiClips.size() - 1);
    }

    void clipMenu()
    {
        juce::PopupMenu menu;
        if (drag.midi) menu.addItem (1, "Edit notes");
        menu.addItem (2, "Duplicate (place after)");
        menu.addItem (3, "Rename");
        if (! drag.midi)
        {
            menu.addSubMenu ("Tempo", clipTempoMenu (owner.ctx, { track.id, drag.index }));
            menu.addSubMenu ("Key and pitch", clipPitchMenu (owner.ctx, { track.id, drag.index }));
        }
        menu.addSeparator();
        menu.addItem (4, "Delete");
        const Hit h = drag;
        juce::Component::SafePointer<Lane> safe (this);
        menu.showMenuAsync ({}, [safe, h] (int r)
        {
            if (safe == nullptr || r == 0) return;
            auto& self = *safe;
            auto& e = self.owner.ctx.engine;
            if (r >= 2000) { handleClipTempoMenu (self.owner.ctx, { self.track.id, h.index }, r); return; }
            if (r >= 1000) { handleClipPitchMenu (self.owner.ctx, { self.track.id, h.index }, r); return; }
            if (r == 1 && self.owner.ctx.openPianoRoll) self.owner.ctx.openPianoRoll (self.track.id, h.index);
            else if (r == 2)
            {
                Engine::ScopedEdit ed (e, "Duplicate clip");
                if (h.midi) { auto c = self.track.midiClips[(size_t) h.index]; c.start += c.length; self.track.midiClips.push_back (c); }
                else
                {
                    auto c = self.track.audioClips[(size_t) h.index];
                    c.start += c.lengthSeconds() * e.getSampleRate() / e.samplesPerBeat();
                    self.track.audioClips.push_back (c);
                }
            }
            else if (r == 3)
            {
                auto* aw = new juce::AlertWindow ("Rename clip", {}, juce::MessageBoxIconType::NoIcon);
                aw->addTextEditor ("name", h.midi ? self.track.midiClips[(size_t) h.index].name : self.track.audioClips[(size_t) h.index].name);
                aw->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
                aw->addButton ("Cancel", 0);
                aw->enterModalState (true, juce::ModalCallbackFunction::create ([safe, h, aw] (int ok)
                {
                    if (ok && safe != nullptr)
                    {
                        Engine::ScopedEdit ed (safe->owner.ctx.engine, "Rename clip");
                        auto text = aw->getTextEditorContents ("name");
                        if (h.midi) safe->track.midiClips[(size_t) h.index].name = text;
                        else safe->track.audioClips[(size_t) h.index].name = text;
                        safe->repaint();
                    }
                }), true);
            }
            else if (r == 4)
            {
                self.owner.selection = { self.track.id, h.midi, h.index };
                self.owner.deleteSelection();
                return;
            }
            self.repaint();
        });
    }

    ArrangeView& owner;
    Track& track;
    Hit drag;
    bool dragUndoSaved = false;
    double dragStartBeat = 0, dragStartLen = 0;
};

// ============================================================================
//  Row = header + lane
// ============================================================================
class ArrangeView::Row : public juce::Component
{
public:
    Row (ArrangeView& o, Track& t) : header (o, t), lane (o, t), track (t)
    {
        addAndMakeVisible (header);
        addAndMakeVisible (lane);
    }
    void resized() override
    {
        auto r = getLocalBounds();
        header.setBounds (r.removeFromLeft (ArrangeView::headerWidth));
        lane.setBounds (r);
    }
    Header header;
    Lane lane;
    Track& track;
};

// ============================================================================
//  ArrangeView
// ============================================================================
ArrangeView::ArrangeView (AppContext& c) : View (c)
{
    ruler = std::make_unique<Ruler> (*this);
    playhead = std::make_unique<Playhead> (*this);
    addAndMakeVisible (*ruler);
    addAndMakeVisible (viewport);
    viewport.setViewedComponent (&rowsHolder, false);
    viewport.setScrollBarsShown (true, false);
    addAndMakeVisible (hbar);
    hbar.addListener (this);
    hbar.setAutoHide (false);
    addAndMakeVisible (*playhead);
    for (auto* b : { &zoomIn, &zoomOut, &tunerButton })
        addAndMakeVisible (b);
    tunerButton.setTooltip ("Guitar & bass tuner (Ctrl+T)");
    tunerButton.onClick = [this] { showTuner (ctx); };
    zoomIn.onClick = [this] { pixelsPerBeat = juce::jmin (200.0, pixelsPerBeat * 1.4); updateScrollRange(); repaintLanes(); };
    zoomOut.onClick = [this] { pixelsPerBeat = juce::jmax (4.0, pixelsPerBeat / 1.4); updateScrollRange(); repaintLanes(); };

    rowsHolder.addAndMakeVisible (addAudio);
    rowsHolder.addAndMakeVisible (addInstrument);
    rowsHolder.addAndMakeVisible (dropHint);
    dropHint.setText ("Drop audio files, stems or an acapella here to add tracks. Drop a .mid file on an instrument track.",
                      juce::dontSendNotification);
    dropHint.setColour (juce::Label::textColourId, theme::muted);
    addAudio.onClick = [this] { ctx.engine.addTrack (TrackType::audio, "Audio " + juce::String ((int) ctx.engine.tracks.size() + 1)); ctx.refreshAll(); };
    addInstrument.onClick = [this]
    {
        auto* t = ctx.engine.addTrack (TrackType::instrument, "Instrument " + juce::String ((int) ctx.engine.tracks.size() + 1));
        const int id = t->id;
        ctx.refreshAll();
        choosePlugin (ctx.engine, true, &addInstrument, [this, id] (const juce::PluginDescription& d) { loadInstrumentWithFeedback (ctx, id, d); });
    };
    rowsHolder.addAndMakeVisible (welcome);
    welcome.setText ("Start a new song - pick a starting point (you can change everything later):", juce::dontSendNotification);
    welcome.setFont (juce::FontOptions (16.0f, juce::Font::bold));
    for (auto& t : songTemplates())
    {
        auto* b = templateButtons.add (new juce::TextButton (t.name));
        b->setTooltip (t.description);
        const auto id = t.id;
        b->onClick = [this, id] { buildTemplate (ctx, id); };
        rowsHolder.addAndMakeVisible (b);
    }
    startTimerHz (30);
}

ArrangeView::~ArrangeView() { hbar.removeListener (this); }

double ArrangeView::snap (double beat, bool fine) const
{
    // Snap to beats normally, to 16ths with Alt (or when zoomed far in).
    const double grid = fine || pixelsPerBeat > 90 ? 0.25 : (pixelsPerBeat < 10 ? 4.0 : 1.0);
    return std::round (beat / grid) * grid;
}

void ArrangeView::refresh()
{
    rows.clear();
    for (auto& t : ctx.engine.tracks)
    {
        auto* r = rows.add (new Row (*this, *t));
        rowsHolder.addAndMakeVisible (r);
    }
    stopStealingFocus (*this);
    resized();
    updateScrollRange();
    repaintLanes();
}

void ArrangeView::repaintLanes()
{
    for (auto* r : rows) { r->lane.repaint(); r->header.repaint(); r->header.updateSub(); }
    ruler->repaint();
    playhead->repaint();
}

void ArrangeView::updateScrollRange()
{
    double end;
    {
        juce::ScopedLock sl (ctx.engine.lock);
        end = ctx.engine.songEndBeats();
    }
    const double visibleBeats = juce::jmax (1, getWidth() - headerWidth) / pixelsPerBeat;
    const double total = juce::jmax (end + 32.0, 64.0, visibleBeats);
    hbar.setRangeLimits (0.0, total);
    hbar.setCurrentRange (scrollBeats, visibleBeats);
}

void ArrangeView::scrollBarMoved (juce::ScrollBar*, double newStart)
{
    scrollBeats = juce::jmax (0.0, newStart);
    repaintLanes();
}

void ArrangeView::mouseWheelMove (const juce::MouseEvent& m, const juce::MouseWheelDetails& w)
{
    if (m.mods.isCtrlDown())
    {
        pixelsPerBeat = juce::jlimit (4.0, 200.0, pixelsPerBeat * (w.deltaY > 0 ? 1.15 : 1.0 / 1.15));
        updateScrollRange();
        repaintLanes();
    }
    else if (m.mods.isShiftDown() || std::abs (w.deltaX) > std::abs (w.deltaY))
        hbar.setCurrentRangeStart (scrollBeats - (w.deltaX != 0 ? w.deltaX : w.deltaY) * 40.0 / pixelsPerBeat);
    else
        View::mouseWheelMove (m, w);
}

void ArrangeView::resized()
{
    auto r = getLocalBounds();
    auto top = r.removeFromTop (rulerHeight);
    auto zoom = top.removeFromLeft (headerWidth).reduced (8, 4);
    tunerButton.setBounds (zoom.removeFromLeft (70));
    zoomOut.setBounds (zoom.removeFromRight (26));
    zoom.removeFromRight (4);
    zoomIn.setBounds (zoom.removeFromRight (26));
    ruler->setBounds (top);
    hbar.setBounds (r.removeFromBottom (12).withTrimmedLeft (headerWidth));
    viewport.setBounds (r);
    playhead->setBounds (r.withTrimmedLeft (headerWidth).withTop (rulerHeight));

    const int w = viewport.getMaximumVisibleWidth();
    int y = 0;
    for (auto* row : rows)
    {
        row->setBounds (0, y, w, rowHeight);
        y += rowHeight;
    }
    const bool empty = rows.isEmpty();
    welcome.setVisible (empty);
    for (auto* b : templateButtons) b->setVisible (empty);
    if (empty)
    {
        welcome.setBounds (headerWidth + 16, 60, juce::jmax (100, w - headerWidth - 32), 30);
        int bx = headerWidth + 16, by = 100;
        for (auto* b : templateButtons)
        {
            if (bx + 200 > w) { bx = headerWidth + 16; by += 52; }
            b->setBounds (bx, by, 196, 44);
            bx += 204;
        }
    }
    addAudio.setBounds (12, y + 12, 100, 34);
    addInstrument.setBounds (118, y + 12, 104, 34);
    dropHint.setBounds (headerWidth + 16, y + 12, juce::jmax (100, w - headerWidth - 32), 34);
    rowsHolder.setSize (w, juce::jmax (y + 70, viewport.getHeight()));
    updateScrollRange();
}

void ArrangeView::paint (juce::Graphics& g)
{
    g.fillAll (theme::bg);
    g.setColour (theme::sidebar);
    g.fillRect (0, 0, headerWidth, rulerHeight);
    g.setColour (theme::border);
    g.drawHorizontalLine (rulerHeight - 1, 0, (float) headerWidth);
}

void ArrangeView::timerCallback()
{
    playhead->update();
    // follow the playhead while playing
    if (ctx.engine.playing)
    {
        const double pos = ctx.engine.getPositionBeats();
        const double visible = juce::jmax (1, getWidth() - headerWidth) / pixelsPerBeat;
        if (pos > scrollBeats + visible * 0.9 || pos < scrollBeats)
            hbar.setCurrentRangeStart (juce::jmax (0.0, pos - visible * 0.1));
    }
    if (ctx.engine.recording)
        repaintLanes();
}

void ArrangeView::deleteSelection()
{
    auto* t = ctx.engine.findTrack (selection.trackId);
    if (t == nullptr || selection.index < 0) return;
    {
        Engine::ScopedEdit e (ctx.engine, "Delete clip");
        if (selection.midi && selection.index < (int) t->midiClips.size())
            t->midiClips.erase (t->midiClips.begin() + selection.index);
        else if (! selection.midi && selection.index < (int) t->audioClips.size())
            t->audioClips.erase (t->audioClips.begin() + selection.index);
    }
    selection = {};
    repaintLanes();
}

bool ArrangeView::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (auto& f : files)
        if (juce::File (f).hasFileExtension ("wav;aif;aiff;flac;ogg;mp3;mid;midi"))
            return true;
    return false;
}

void ArrangeView::filesDropped (const juce::StringArray& files, int x, int y)
{
    auto& e = ctx.engine;
    const double beat = juce::jmax (0.0, snap (beatForX (x - headerWidth), false));
    // Which track row is under the mouse?
    Track* target = nullptr;
    auto pt = viewport.getLocalPoint (this, juce::Point<int> (x, y));
    pt += viewport.getViewPosition();
    for (auto* r : rows)
        if (r->getBounds().contains (pt))
            target = &r->track;

    juce::StringArray errors;
    std::vector<ClipRef> added;
    bool first = true;
    e.checkpoint (files.size() > 1 ? "Drop files" : "Drop file");
    Engine::ScopedNoUndo noUndo (e);   // all dropped files = one undo step
    for (auto& path : files)
    {
        juce::File f (path);
        if (f.hasFileExtension ("mid;midi"))
        {
            Track* t = (target && target->type == TrackType::instrument) ? target : nullptr;
            if (t == nullptr)
            {
                t = e.addTrack (TrackType::instrument, f.getFileNameWithoutExtension());
                juce::String err;
                e.setInstrument (t->id, describeBuiltin (builtinList()[0]), err);
            }
            juce::FileInputStream in (f);
            juce::MidiFile mf;
            if (! in.openedOk() || ! mf.readFrom (in)) { errors.add (f.getFileName()); continue; }
            mf.convertTimestampTicksToSeconds();
            const int tpq = mf.getTimeFormat() > 0 ? mf.getTimeFormat() : 960;
            juce::ignoreUnused (tpq);
            MidiClip clip;
            clip.name = f.getFileNameWithoutExtension();
            clip.start = beat;
            const double spb = 60.0 / e.bpm.load();  // seconds per beat
            for (int tr = 0; tr < mf.getNumTracks(); ++tr)
            {
                juce::MidiMessageSequence seq (*mf.getTrack (tr));
                seq.updateMatchedPairs();
                for (auto* ev : seq)
                    if (ev->message.isNoteOn() && ev->noteOffObject != nullptr)
                    {
                        const double s = ev->message.getTimeStamp() / spb;
                        const double len = (ev->noteOffObject->message.getTimeStamp() - ev->message.getTimeStamp()) / spb;
                        clip.notes.push_back ({ s, juce::jmax (0.05, len), ev->message.getNoteNumber(), ev->message.getFloatVelocity() });
                    }
            }
            double end = 4.0;
            for (auto& n : clip.notes) end = juce::jmax (end, n.start + n.length);
            clip.length = std::ceil (end / 4.0) * 4.0;
            Engine::ScopedEdit ed (e);
            t->midiClips.push_back (std::move (clip));
            continue;
        }

        // Audio: first file goes onto the audio track under the mouse; extra files (stems) get their own tracks.
        Track* t = (first && target && target->type == TrackType::audio) ? target : nullptr;
        if (t == nullptr)
            t = e.addTrack (TrackType::audio, f.getFileNameWithoutExtension());
        juce::String err;
        if (! e.addAudioClipFromFile (*t, f, files.size() > 1 ? 0.0 : beat, true, err))
            errors.add (err);
        else
            added.push_back ({ t->id, (int) t->audioClips.size() - 1 });
        first = false;
    }
    ctx.refreshAll();
    if (errors.size() > 0)
        showMessage ("Some files couldn't be added", errors.joinIntoString ("\n"));
    else if (! added.empty())
        analyseClips (ctx, added, true);   // key + tuning check (remixes)
}

} // namespace carrageenan
