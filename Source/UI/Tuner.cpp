#include "Dialogs.h"
#include "Engine/PitchDetector.h"

namespace carrageenan
{

namespace
{
struct Tuning { const char* name; const char* strings; };

const std::vector<Tuning>& guitarTunings()
{
    static const std::vector<Tuning> t {
        { "Standard E", "E2 A2 D3 G3 B3 E4" },      { "Eb standard", "D#2 G#2 C#3 F#3 A#3 D#4" },
        { "Drop D", "D2 A2 D3 G3 B3 E4" },          { "D standard", "D2 G2 C3 F3 A3 D4" },
        { "Drop C", "C2 G2 C3 F3 A3 D4" },          { "Drop B", "B1 F#2 B2 E3 G#3 C#4" },
        { "B standard (7-string)", "B1 E2 A2 D3 G3 B3 E4" }, { "Drop A (7-string)", "A1 E2 A2 D3 G3 B3 E4" },
        { "F# standard (8-string)", "F#1 B1 E2 A2 D3 G3 B3 E4" } };
    return t;
}

const std::vector<Tuning>& bassTunings()
{
    static const std::vector<Tuning> t {
        { "Standard E (4)", "E1 A1 D2 G2" },   { "Eb standard (4)", "D#1 G#1 C#2 F#2" },
        { "Drop D (4)", "D1 A1 D2 G2" },       { "D standard (4)", "D1 G1 C2 F2" },
        { "Drop C (4)", "C1 G1 C2 F2" },       { "B standard (5)", "B0 E1 A1 D2 G2" },
        { "Drop A (5)", "A0 E1 A1 D2 G2" },    { "B standard (6)", "B0 E1 A1 D2 G2 C3" } };
    return t;
}

// "F#1" -> MIDI note (scientific pitch: A4 = 69)
int parseNote (const juce::String& s)
{
    static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    const auto letters = s.trimCharactersAtEnd ("0123456789");
    const int octave = s.substring (letters.length()).getIntValue();
    for (int i = 0; i < 12; ++i)
        if (letters == names[i])
            return (octave + 1) * 12 + i;
    return 60;
}

juce::String noteName (int midi)
{
    static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return juce::String (names[((midi % 12) + 12) % 12]) + juce::String (midi / 12 - 1);
}

// Remembered between openings
struct TunerPrefs { bool bass = false; int guitarTuning = 0, bassTuning = 0; double a4 = 440.0; };
TunerPrefs& prefs() { static TunerPrefs p; return p; }

// ---------------------------------------------------------------------------
class Needle : public juce::Component
{
public:
    double cents = 0.0;
    bool active = false;
    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (8.0f);
        g.setColour (theme::deep);
        g.fillRoundedRectangle (r, 8.0f);
        const float mid = r.getCentreX();
        const float pxPerCent = r.getWidth() / 100.0f;
        // in-tune zone (+-3 cents)
        g.setColour (theme::green.withAlpha (0.18f));
        g.fillRect (mid - 3 * pxPerCent, r.getY(), 6 * pxPerCent, r.getHeight());
        // ticks every 10 cents
        g.setFont (juce::FontOptions (10.0f));
        for (int c = -50; c <= 50; c += 10)
        {
            const float x = mid + c * pxPerCent;
            g.setColour (c == 0 ? theme::text : theme::border2);
            g.drawVerticalLine ((int) x, r.getY() + 4, r.getY() + (c == 0 ? 26.0f : 14.0f));
            if (c % 50 == 0 && c != 0)
            {
                g.setColour (theme::muted);
                g.drawText (c < 0 ? "flat" : "sharp", (int) x - (c < 0 ? 0 : 40), (int) r.getBottom() - 18, 40, 14,
                            c < 0 ? juce::Justification::centredLeft : juce::Justification::centredRight);
            }
        }
        if (! active) return;
        const float x = mid + (float) juce::jlimit (-50.0, 50.0, cents) * pxPerCent;
        const bool inTune = std::abs (cents) <= 3.0;
        g.setColour (inTune ? theme::green : std::abs (cents) <= 15.0 ? theme::amber : theme::red);
        g.fillRoundedRectangle (x - 4.0f, r.getY() + 2.0f, 8.0f, r.getHeight() - 4.0f, 4.0f);
    }
};

// ---------------------------------------------------------------------------
class TunerComponent : public juce::Component, private juce::Timer
{
public:
    explicit TunerComponent (Engine& e) : engine (e)
    {
        auto setupToggle = [this] (juce::TextButton& b, const juce::String& text)
        {
            addAndMakeVisible (b);
            b.setButtonText (text);
            b.setClickingTogglesState (true);
            b.setRadioGroupId (77);
        };
        setupToggle (guitarButton, "Guitar");
        setupToggle (bassButton, "Bass");
        guitarButton.onClick = [this] { prefs().bass = false; lockedString = -1; rebuildTunings(); };
        bassButton.onClick = [this] { prefs().bass = true; lockedString = -1; rebuildTunings(); };

        addAndMakeVisible (inputBox);
        int numIn = 2;
        if (auto* d = engine.deviceManager.getCurrentAudioDevice())
            numIn = juce::jmax (1, d->getActiveInputChannels().countNumberOfSetBits());
        for (int i = 0; i < numIn; ++i)
            inputBox.addItem ("Input " + juce::String (i + 1), i + 1);
        inputBox.onChange = [this] { engine.tunerChannel = inputBox.getSelectedId() - 1; };

        addAndMakeVisible (muteToggle);
        muteToggle.setButtonText ("Mute speakers while tuning");
        muteToggle.setToggleState (engine.tunerMutesOutput, juce::dontSendNotification);
        muteToggle.onClick = [this] { engine.tunerMutesOutput = muteToggle.getToggleState(); };

        addAndMakeVisible (note);
        note.setFont (juce::FontOptions (84.0f, juce::Font::bold));
        note.setJustificationType (juce::Justification::centred);
        addAndMakeVisible (detail);
        detail.setFont (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 15.0f, juce::Font::plain));
        detail.setJustificationType (juce::Justification::centred);
        detail.setColour (juce::Label::textColourId, theme::muted);
        addAndMakeVisible (needle);

        addAndMakeVisible (tuningLabel);
        tuningLabel.setColour (juce::Label::textColourId, theme::muted);
        addAndMakeVisible (refSlider);
        refSlider.setSliderStyle (juce::Slider::LinearBar);
        refSlider.setRange (430.0, 450.0, 1.0);
        refSlider.setValue (prefs().a4, juce::dontSendNotification);
        refSlider.setTextValueSuffix (" Hz (A4 reference)");
        refSlider.onValueChange = [this] { prefs().a4 = refSlider.getValue(); };
        addAndMakeVisible (hint);
        hint.setColour (juce::Label::textColourId, theme::muted);
        hint.setFont (juce::FontOptions (12.0f));
        hint.setText ("Play one open string at a time. The tuner picks the nearest string - "
                      "click a string to lock onto it (handy when you're way out).", juce::dontSendNotification);

        // Defaults from the selected track
        int channel = 0;
        if (auto* t = engine.selectedTrack())
        {
            if (t->type == TrackType::audio) channel = t->inputChannel;
            if (t->name.containsIgnoreCase ("bass")) prefs().bass = true;
            else if (t->name.containsIgnoreCase ("gtr") || t->name.containsIgnoreCase ("guitar")) prefs().bass = false;
        }
        inputBox.setSelectedId (juce::jlimit (1, numIn, channel + 1), juce::dontSendNotification);
        engine.tunerChannel = inputBox.getSelectedId() - 1;
        (prefs().bass ? bassButton : guitarButton).setToggleState (true, juce::dontSendNotification);

        detector.setSampleRate (engine.getSampleRate() > 0 ? engine.getSampleRate() : 48000.0);
        history.assign ((size_t) detector.windowSize(), 0.0f);
        incoming.resize (1 << 16);
        rebuildTunings();
        engine.tunerActive = true;
        startTimerHz (30);
        setSize (560, 560);
    }

    ~TunerComponent() override
    {
        engine.tunerActive = false;
    }

    void paint (juce::Graphics& g) override { g.fillAll (theme::panel); }

    void resized() override
    {
        auto r = getLocalBounds().reduced (16);
        auto top = r.removeFromTop (34);
        guitarButton.setBounds (top.removeFromLeft (80)); top.removeFromLeft (4);
        bassButton.setBounds (top.removeFromLeft (80)); top.removeFromLeft (12);
        inputBox.setBounds (top.removeFromLeft (110)); top.removeFromLeft (10);
        muteToggle.setBounds (top);
        r.removeFromTop (6);
        note.setBounds (r.removeFromTop (96));
        detail.setBounds (r.removeFromTop (22));
        r.removeFromTop (6);
        needle.setBounds (r.removeFromTop (70));
        r.removeFromTop (10);
        auto strings = r.removeFromTop (40);
        const int sw = stringButtons.isEmpty() ? 40 : strings.getWidth() / stringButtons.size();
        for (auto* b : stringButtons) b->setBounds (strings.removeFromLeft (sw).reduced (2, 0));
        r.removeFromTop (10);
        tuningLabel.setBounds (r.removeFromTop (20));
        const int rows = (tuningButtons.size() + 2) / 3;
        auto grid = r.removeFromTop (rows * 34);
        for (int i = 0; i < tuningButtons.size(); ++i)
        {
            const int row = i / 3, col = i % 3;
            const int w = grid.getWidth() / 3;
            tuningButtons[i]->setBounds (grid.getX() + col * w + 2, grid.getY() + row * 34, w - 4, 30);
        }
        r.removeFromTop (10);
        refSlider.setBounds (r.removeFromTop (26));
        r.removeFromTop (6);
        hint.setBounds (r);
    }

private:
    void rebuildTunings()
    {
        const auto& list = prefs().bass ? bassTunings() : guitarTunings();
        int& selected = prefs().bass ? prefs().bassTuning : prefs().guitarTuning;
        selected = juce::jlimit (0, (int) list.size() - 1, selected);

        tuningButtons.clear();
        for (int i = 0; i < (int) list.size(); ++i)
        {
            auto* b = tuningButtons.add (new juce::TextButton (list[(size_t) i].name));
            b->setClickingTogglesState (true);
            b->setRadioGroupId (78);
            b->setToggleState (i == selected, juce::dontSendNotification);
            b->onClick = [this, i] { (prefs().bass ? prefs().bassTuning : prefs().guitarTuning) = i; lockedString = -1; rebuildStrings(); };
            addAndMakeVisible (b);
        }
        tuningLabel.setText (prefs().bass ? "Bass tuning" : "Guitar tuning", juce::dontSendNotification);
        rebuildStrings();
    }

    void rebuildStrings()
    {
        const auto& list = prefs().bass ? bassTunings() : guitarTunings();
        const int selected = prefs().bass ? prefs().bassTuning : prefs().guitarTuning;
        targets.clear();
        for (auto& s : juce::StringArray::fromTokens (list[(size_t) selected].strings, " ", ""))
            targets.push_back (parseNote (s));
        stringButtons.clear();
        for (int i = 0; i < (int) targets.size(); ++i)
        {
            auto* b = stringButtons.add (new juce::TextButton (noteName (targets[(size_t) i])));
            b->setTooltip ("Click to lock onto this string; click again for automatic");
            b->onClick = [this, i] { lockedString = lockedString == i ? -1 : i; };
            addAndMakeVisible (b);
        }
        stopStealingFocus (*this);
        resized();
    }

    void timerCallback() override
    {
        // Pull new input into the analysis window
        const int got = engine.readTunerInput (incoming.data(), (int) incoming.size());
        if (got > 0)
        {
            const int keep = (int) history.size() - got;
            if (keep > 0)
            {
                std::memmove (history.data(), history.data() + got, sizeof (float) * (size_t) keep);
                std::copy (incoming.begin(), incoming.begin() + got, history.begin() + keep);
            }
            else
                std::copy (incoming.begin() + (got - (int) history.size()), incoming.begin() + got, history.begin());
        }

        auto res = detector.analyse (history.data());
        if (res.found && res.confidence > 0.5)
        {
            recent.push_back (res.frequency);
            if (recent.size() > 5) recent.erase (recent.begin());
            silentFrames = 0;
        }
        else if (++silentFrames > 12)
            recent.clear();

        if (recent.empty())
        {
            note.setText ("-", juce::dontSendNotification);
            note.setColour (juce::Label::textColourId, theme::muted);
            detail.setText (engine.deviceManager.getCurrentAudioDevice() == nullptr ? "No audio input - open Audio setup"
                                                                                    : "Play a string...", juce::dontSendNotification);
            needle.active = false;
            needle.repaint();
            highlight (-1);
            return;
        }

        auto sorted = recent;
        std::sort (sorted.begin(), sorted.end());
        const double freq = sorted[sorted.size() / 2];
        const double a4 = prefs().a4;
        const double played = PitchDetector::noteNumber (freq, a4);

        // which string?
        int stringIndex = lockedString;
        if (stringIndex < 0 && ! targets.empty())
        {
            stringIndex = 0;
            for (int i = 1; i < (int) targets.size(); ++i)
                if (std::abs (played - targets[(size_t) i]) < std::abs (played - targets[(size_t) stringIndex]))
                    stringIndex = i;
            if (std::abs (played - targets[(size_t) stringIndex]) > 1.5)
                stringIndex = -1; // not near any string of this tuning: show the chromatic note
        }
        const int targetNote = stringIndex >= 0 ? targets[(size_t) stringIndex] : (int) std::round (played);
        const double cents = (played - targetNote) * 100.0;

        smoothedCents = std::abs (cents - smoothedCents) > 30 ? cents : smoothedCents * 0.6 + cents * 0.4;
        const bool inTune = std::abs (smoothedCents) <= 3.0;
        note.setText (noteName (targetNote), juce::dontSendNotification);
        note.setColour (juce::Label::textColourId, inTune ? theme::green : theme::text);
        juce::String d;
        d << juce::String (freq, 1) << " Hz   " << (smoothedCents >= 0 ? "+" : "") << juce::String (smoothedCents, 1) << " cents   "
          << (inTune ? "in tune" : smoothedCents < 0 ? "tune UP" : "tune DOWN");
        if (stringIndex < 0 && ! targets.empty()) d << "   (not a string in this tuning)";
        detail.setText (d, juce::dontSendNotification);
        needle.cents = smoothedCents;
        needle.active = true;
        needle.repaint();
        highlight (stringIndex);
    }

    void highlight (int index)
    {
        for (int i = 0; i < stringButtons.size(); ++i)
        {
            auto* b = stringButtons[i];
            const bool on = i == index;
            b->setColour (juce::TextButton::buttonColourId, on ? (std::abs (smoothedCents) <= 3.0 ? theme::green : theme::amberDark) : theme::panel2);
            b->setColour (juce::TextButton::textColourOffId, on && std::abs (smoothedCents) <= 3.0 ? theme::deep : (i == lockedString ? theme::amber : theme::text));
        }
    }

    Engine& engine;
    PitchDetector detector;
    std::vector<float> history, incoming;
    std::vector<double> recent;
    std::vector<int> targets;
    int silentFrames = 0, lockedString = -1;
    double smoothedCents = 0.0;

    juce::TextButton guitarButton, bassButton;
    juce::ComboBox inputBox;
    juce::ToggleButton muteToggle;
    juce::Label note, detail, tuningLabel, hint;
    Needle needle;
    juce::OwnedArray<juce::TextButton> stringButtons, tuningButtons;
    juce::Slider refSlider;
};

class TunerWindow : public juce::DocumentWindow
{
public:
    explicit TunerWindow (Engine& e) : DocumentWindow ("Tuner", theme::panel, DocumentWindow::closeButton)
    {
        setUsingNativeTitleBar (true);
        setContentOwned (new TunerComponent (e), true);
        setAlwaysOnTop (true);
        centreWithSize (getWidth(), getHeight());
        setVisible (true);
    }
    void closeButtonPressed() override { setVisible (false); juce::MessageManager::callAsync ([] { tunerWindow().reset(); }); }
    static std::unique_ptr<TunerWindow>& tunerWindow() { static std::unique_ptr<TunerWindow> w; return w; }
};
} // namespace

void showTuner (AppContext& ctx)
{
    auto& w = TunerWindow::tunerWindow();
    if (w != nullptr) { w->toFront (true); return; }
    w = std::make_unique<TunerWindow> (ctx.engine);
}

void closeTuner()
{
    TunerWindow::tunerWindow().reset();
}

} // namespace carrageenan
