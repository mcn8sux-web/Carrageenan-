#include "Views.h"

namespace carrageenan
{

static bool isBlackKey (int pitch)
{
    const int n = pitch % 12;
    return n == 1 || n == 3 || n == 6 || n == 8 || n == 10;
}

// ============================================================================
//  Note grid
// ============================================================================
class PianoRollView::Grid : public juce::Component
{
public:
    explicit Grid (PianoRollView& o) : owner (o) {}

    int yForPitch (int p) const { return (127 - p) * noteHeight; }
    int pitchForY (int y) const { return juce::jlimit (0, 127, 127 - y / noteHeight); }
    double beatForX (int x) const { return x / owner.pixelsPerBeat; }
    int xForBeat (double b) const { return (int) std::round (b * owner.pixelsPerBeat); }

    void paint (juce::Graphics& g) override
    {
        auto clip = g.getClipBounds();
        for (int p = 0; p < 128; ++p)
        {
            const int y = yForPitch (p);
            if (y > clip.getBottom() || y + noteHeight < clip.getY()) continue;
            g.setColour (isBlackKey (p) ? theme::sidebar : theme::panel);
            g.fillRect (clip.getX(), y, clip.getWidth(), noteHeight);
            g.setColour (p % 12 == 0 ? theme::border2 : theme::bg);
            g.drawHorizontalLine (y + noteHeight - 1, (float) clip.getX(), (float) clip.getRight());
        }
        auto* c = owner.clip();
        const double len = c ? c->length : 16.0;
        const double grid = owner.gridBeats();
        for (double b = 0; b <= len + 0.001; b += grid)
        {
            const int x = xForBeat (b);
            if (x < clip.getX() - 1 || x > clip.getRight() + 1) continue;
            const bool bar = std::fmod (b, 4.0) < 0.001, beat = std::fmod (b, 1.0) < 0.001;
            g.setColour (bar ? theme::border2 : beat ? theme::border : theme::panel2);
            g.drawVerticalLine (x, (float) clip.getY(), (float) clip.getBottom());
        }
        // area past the clip end
        g.setColour (juce::Colours::black.withAlpha (0.35f));
        g.fillRect (xForBeat (len), clip.getY(), getWidth(), clip.getHeight());

        if (c == nullptr) return;
        juce::ScopedLock sl (owner.ctx.engine.lock);
        auto* t = owner.track();
        const auto colour = t ? t->colour : theme::blue;
        for (int i = 0; i < (int) c->notes.size(); ++i)
        {
            auto& n = c->notes[(size_t) i];
            auto r = noteRect (n);
            const bool sel = i == owner.selectedNote;
            g.setColour (colour.withMultipliedBrightness (0.55f + 0.45f * n.velocity));
            g.fillRoundedRectangle (r.toFloat(), 3.0f);
            g.setColour (sel ? theme::text : colour.brighter (0.5f));
            g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 3.0f, sel ? 2.0f : 1.0f);
        }
        // playhead
        const double pos = owner.ctx.engine.getPositionBeats() - c->start;
        if (pos >= 0 && pos <= c->length)
        {
            g.setColour (theme::green);
            g.fillRect (xForBeat (pos) - 1, clip.getY(), 2, clip.getHeight());
        }
    }

    juce::Rectangle<int> noteRect (const Note& n) const
    {
        return { xForBeat (n.start), yForPitch (n.pitch) + 1, juce::jmax (4, xForBeat (n.start + n.length) - xForBeat (n.start)), noteHeight - 2 };
    }

    int hitNote (juce::Point<int> p, bool& edge) const
    {
        auto* c = owner.clip();
        if (c == nullptr) return -1;
        for (int i = (int) c->notes.size(); --i >= 0;)
        {
            auto r = noteRect (c->notes[(size_t) i]);
            if (r.contains (p)) { edge = p.x > r.getRight() - 6; return i; }
        }
        return -1;
    }

    void mouseMove (const juce::MouseEvent& m) override
    {
        bool edge = false;
        const int i = hitNote (m.getPosition(), edge);
        setMouseCursor (i < 0 ? juce::MouseCursor::NormalCursor : edge ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::DraggingHandCursor);
    }

    void mouseDown (const juce::MouseEvent& m) override
    {
        auto* c = owner.clip();
        if (c == nullptr) return;
        bool edge = false;
        justAdded = false;
        int i = hitNote (m.getPosition(), edge);
        if (m.mods.isPopupMenu())
        {
            if (i >= 0) { owner.selectedNote = i; owner.deleteSelection(); }
            return;
        }
        if (i < 0)
        {
            // add a note
            const double grid = owner.gridBeats();
            Note n;
            n.start = juce::jlimit (0.0, juce::jmax (0.0, c->length - grid), std::floor (beatForX (m.x) / grid) * grid);
            n.length = grid;
            n.pitch = pitchForY (m.y);
            n.velocity = owner.velocity;
            {
                Engine::ScopedEdit e (owner.ctx.engine, "Add note");
                c->notes.push_back (n);
            }
            i = (int) c->notes.size() - 1;
            justAdded = true;
            edge = true; // dragging right after adding stretches the new note
            owner.previewNote (n.pitch);
        }
        dragUndoSaved = i == (int) c->notes.size() - 1 && justAdded;
        owner.selectedNote = i;
        dragEdge = edge;
        dragNote = c->notes[(size_t) i];
        repaint();
    }

    void mouseDrag (const juce::MouseEvent& m) override
    {
        auto* c = owner.clip();
        if (c == nullptr || owner.selectedNote < 0 || owner.selectedNote >= (int) c->notes.size() || m.mods.isPopupMenu()) return;
        const double grid = m.mods.isAltDown() ? 1.0 / 32.0 : owner.gridBeats();
        const double dBeats = m.getDistanceFromDragStartX() / owner.pixelsPerBeat;
        if (std::abs (m.getDistanceFromDragStartX()) < 2 && std::abs (m.getDistanceFromDragStartY()) < 2) return;
        // adding a note already saved an undo step; moving an existing one saves one when it first moves
        Engine::ScopedEdit e (owner.ctx.engine, dragEdge ? "Resize note" : "Move note", ! dragUndoSaved);
        dragUndoSaved = true;
        auto& n = c->notes[(size_t) owner.selectedNote];
        if (dragEdge)
            n.length = juce::jmax (grid, std::round ((dragNote.length + dBeats) / grid) * grid);
        else
        {
            n.start = juce::jlimit (0.0, juce::jmax (0.0, c->length - grid), std::round ((dragNote.start + dBeats) / grid) * grid);
            const int newPitch = juce::jlimit (0, 127, dragNote.pitch - (int) std::round (m.getDistanceFromDragStartY() / (double) noteHeight));
            if (newPitch != n.pitch) { n.pitch = newPitch; owner.previewNote (newPitch); }
        }
        repaint();
    }

    void mouseDoubleClick (const juce::MouseEvent& m) override
    {
        bool edge = false;
        const int i = hitNote (m.getPosition(), edge);
        if (i >= 0) { owner.selectedNote = i; owner.deleteSelection(); }
    }

private:
    PianoRollView& owner;
    bool dragEdge = false, dragUndoSaved = false, justAdded = false;
    Note dragNote;
};

// ============================================================================
//  Keyboard strip on the left (scrolls with the grid)
// ============================================================================
class PianoRollView::Keys : public juce::Component
{
public:
    explicit Keys (PianoRollView& o) : owner (o) {}
    int offsetY = 0;
    void paint (juce::Graphics& g) override
    {
        g.fillAll (theme::panel);
        g.setFont (juce::FontOptions (10.0f));
        for (int p = 0; p < 128; ++p)
        {
            const int y = (127 - p) * noteHeight - offsetY;
            if (y > getHeight() || y + noteHeight < 0) continue;
            const bool black = isBlackKey (p);
            g.setColour (black ? theme::panel2 : juce::Colour (0xffd9dce1));
            g.fillRect (0, y, getWidth() - (black ? 18 : 0), noteHeight - 1);
            if (p % 12 == 0)
            {
                g.setColour (theme::deep);
                g.drawText ("C" + juce::String (p / 12 - 2), 0, y, getWidth() - 4, noteHeight, juce::Justification::centredRight);
            }
        }
    }
    void mouseDown (const juce::MouseEvent& m) override
    {
        owner.previewNote (juce::jlimit (0, 127, 127 - (m.y + offsetY) / noteHeight));
    }
private:
    PianoRollView& owner;
};

class PianoRollView::SyncViewport : public juce::Viewport
{
public:
    std::function<void (int)> onScrollY;
    void visibleAreaChanged (const juce::Rectangle<int>& r) override { if (onScrollY) onScrollY (r.getY()); }
};

// ============================================================================
PianoRollView::PianoRollView (AppContext& c) : View (c)
{
    grid = std::make_unique<Grid> (*this);
    keys = std::make_unique<Keys> (*this);
    viewport = std::make_unique<SyncViewport>();
    viewport->setViewedComponent (grid.get(), false);
    viewport->onScrollY = [this] (int y) { keys->offsetY = y; keys->repaint(); };
    addAndMakeVisible (*viewport);
    addAndMakeVisible (*keys);

    addAndMakeVisible (title);
    title.setFont (juce::FontOptions (15.0f, juce::Font::bold));
    addAndMakeVisible (hint);
    hint.setColour (juce::Label::textColourId, theme::muted);
    hint.setText ("Click to add a note (drag to lengthen) - drag to move - right-click or double-click to delete - Alt = fine",
                  juce::dontSendNotification);

    addAndMakeVisible (snapBox);
    snapBox.addItemList ({ "Snap 1/4", "Snap 1/8", "Snap 1/16", "Snap 1/32", "Snap 1/8 triplet" }, 1);
    snapBox.setSelectedId (3, juce::dontSendNotification);
    snapBox.onChange = [this] { grid->repaint(); };

    addAndMakeVisible (velocitySlider);
    velocitySlider.setSliderStyle (juce::Slider::LinearBar);
    velocitySlider.setRange (1, 127, 1);
    velocitySlider.setValue (100, juce::dontSendNotification);
    velocitySlider.setTextValueSuffix (" velocity");
    velocitySlider.onValueChange = [this]
    {
        velocity = (float) velocitySlider.getValue() / 127.0f;
        if (auto* c = clip())
            if (selectedNote >= 0 && selectedNote < (int) c->notes.size())
            {
                ctx.engine.checkpointCoalesced ("velocity", "Velocity");
                Engine::ScopedEdit e (ctx.engine, {}, false);
                c->notes[(size_t) selectedNote].velocity = velocity;
                grid->repaint();
            }
    };

    for (auto* b : { &quantize, &zoomIn, &zoomOut, &lengthDown, &lengthUp })
        addAndMakeVisible (b);
    quantize.setTooltip ("Snap every note's start to the grid");
    quantize.onClick = [this]
    {
        if (auto* c = clip())
        {
            Engine::ScopedEdit e (ctx.engine, "Quantize");
            const double g = gridBeats();
            for (auto& n : c->notes) n.start = std::round (n.start / g) * g;
            grid->repaint();
        }
    };
    zoomIn.onClick = [this] { pixelsPerBeat = juce::jmin (400.0, pixelsPerBeat * 1.3); resized(); };
    zoomOut.onClick = [this] { pixelsPerBeat = juce::jmax (16.0, pixelsPerBeat / 1.3); resized(); };
    lengthDown.onClick = [this] { if (auto* c = clip()) { Engine::ScopedEdit e (ctx.engine, "Clip length"); c->length = juce::jmax (4.0, c->length - 4.0); resized(); } };
    lengthUp.onClick = [this] { if (auto* c = clip()) { Engine::ScopedEdit e (ctx.engine, "Clip length"); c->length += 4.0; resized(); } };
    startTimerHz (30);
}

PianoRollView::~PianoRollView() = default;

Track* PianoRollView::track() const { return ctx.engine.findTrack (ctx.pianoRollTrack); }

MidiClip* PianoRollView::clip() const
{
    auto* t = track();
    if (t == nullptr || ctx.pianoRollClip < 0 || ctx.pianoRollClip >= (int) t->midiClips.size())
        return nullptr;
    return &t->midiClips[(size_t) ctx.pianoRollClip];
}

double PianoRollView::gridBeats() const
{
    switch (snapBox.getSelectedId())
    {
        case 1: return 1.0;
        case 2: return 0.5;
        case 4: return 0.125;
        case 5: return 1.0 / 3.0;
        default: return 0.25;
    }
}

void PianoRollView::previewNote (int pitch)
{
    auto* t = track();
    if (t == nullptr) return;
    ctx.engine.selectedTrackId = t->id;
    ctx.engine.keyboardState.noteOn (1, pitch, velocity);
    juce::Timer::callAfterDelay (250, [this, pitch] { ctx.engine.keyboardState.noteOff (1, pitch, 0.0f); });
}

void PianoRollView::refresh()
{
    selectedNote = -1;
    auto* t = track();
    auto* c = clip();
    if (c == nullptr)
        title.setText ("No clip open - double-click a MIDI clip in Arrange (or double-click an empty instrument lane to make one)",
                       juce::dontSendNotification);
    else
        title.setText (t->name + "  -  " + c->name, juce::dontSendNotification);
    stopStealingFocus (*this);
    resized();

    if (c != nullptr && ! scrolledToNotes)
    {
        int centre = 60;
        if (! c->notes.empty())
        {
            int sum = 0;
            for (auto& n : c->notes) sum += n.pitch;
            centre = sum / (int) c->notes.size();
        }
        viewport->setViewPosition (0, juce::jmax (0, (127 - centre) * noteHeight - viewport->getHeight() / 2));
        scrolledToNotes = true;
    }
    grid->repaint();
}

void PianoRollView::deleteSelection()
{
    auto* c = clip();
    if (c == nullptr || selectedNote < 0 || selectedNote >= (int) c->notes.size()) return;
    {
        Engine::ScopedEdit e (ctx.engine, "Delete note");
        c->notes.erase (c->notes.begin() + selectedNote);
    }
    selectedNote = -1;
    grid->repaint();
}

void PianoRollView::resized()
{
    auto r = getLocalBounds();
    auto bar = r.removeFromTop (48).reduced (12, 8);
    lengthUp.setBounds (bar.removeFromRight (96)); bar.removeFromRight (4);
    lengthDown.setBounds (bar.removeFromRight (96)); bar.removeFromRight (10);
    zoomOut.setBounds (bar.removeFromRight (30)); bar.removeFromRight (4);
    zoomIn.setBounds (bar.removeFromRight (30)); bar.removeFromRight (10);
    quantize.setBounds (bar.removeFromRight (86)); bar.removeFromRight (6);
    velocitySlider.setBounds (bar.removeFromRight (140)); bar.removeFromRight (6);
    snapBox.setBounds (bar.removeFromRight (130)); bar.removeFromRight (10);
    title.setBounds (bar);
    hint.setBounds (r.removeFromBottom (24).reduced (12, 0));
    keys->setBounds (r.removeFromLeft (keysWidth));
    viewport->setBounds (r);
    auto* c = clip();
    const double len = c ? c->length : 16.0;
    grid->setSize (juce::jmax (r.getWidth() - 12, (int) (len * pixelsPerBeat) + 120), 128 * noteHeight);
}

void PianoRollView::paint (juce::Graphics& g) { g.fillAll (theme::sidebar); }

void PianoRollView::timerCallback()
{
    if (isShowing() && ctx.engine.playing)
        grid->repaint();
}

} // namespace carrageenan
