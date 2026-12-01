#include "Dialogs.h"
#include "Engine/Export.h"

namespace carrageenan
{

// ============================================================================
//  Look and feel
// ============================================================================
CarrageenanLook::CarrageenanLook()
{
    auto scheme = juce::LookAndFeel_V4::getDarkColourScheme();
    scheme.setUIColour (ColourScheme::windowBackground, theme::bg);
    scheme.setUIColour (ColourScheme::widgetBackground, theme::panel2);
    scheme.setUIColour (ColourScheme::menuBackground, theme::panel);
    scheme.setUIColour (ColourScheme::outline, theme::border);
    scheme.setUIColour (ColourScheme::defaultText, theme::text);
    scheme.setUIColour (ColourScheme::defaultFill, theme::amber);
    scheme.setUIColour (ColourScheme::highlightedText, theme::deep);
    scheme.setUIColour (ColourScheme::highlightedFill, theme::amber);
    scheme.setUIColour (ColourScheme::menuText, theme::text);
    setColourScheme (scheme);

    setColour (juce::TextButton::buttonColourId, theme::panel2);
    setColour (juce::TextButton::buttonOnColourId, theme::amberDark);
    setColour (juce::TextButton::textColourOffId, theme::text);
    setColour (juce::TextButton::textColourOnId, theme::amber);
    setColour (juce::ComboBox::backgroundColourId, theme::deep);
    setColour (juce::ComboBox::outlineColourId, theme::border);
    setColour (juce::Slider::thumbColourId, theme::text);
    setColour (juce::Slider::trackColourId, theme::amber);
    setColour (juce::Slider::backgroundColourId, theme::border);
    setColour (juce::Slider::rotarySliderFillColourId, theme::amber);
    setColour (juce::Slider::rotarySliderOutlineColourId, theme::border);
    setColour (juce::Slider::textBoxBackgroundColourId, theme::deep);
    setColour (juce::Slider::textBoxOutlineColourId, theme::border);
    setColour (juce::Label::textColourId, theme::text);
    setColour (juce::TextEditor::backgroundColourId, theme::deep);
    setColour (juce::TextEditor::outlineColourId, theme::border);
    setColour (juce::PopupMenu::backgroundColourId, theme::panel);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, theme::amberDark);
    setColour (juce::PopupMenu::highlightedTextColourId, theme::amber);
    setColour (juce::ToggleButton::tickColourId, theme::amber);
    setColour (juce::ScrollBar::thumbColourId, theme::border2);
    setColour (juce::MidiKeyboardComponent::keyDownOverlayColourId, theme::amber.withAlpha (0.8f));
    setColour (juce::MidiKeyboardComponent::mouseOverKeyOverlayColourId, theme::amber.withAlpha (0.3f));
    setColour (juce::ResizableWindow::backgroundColourId, theme::bg);
    setColour (juce::DocumentWindow::textColourId, theme::text);
    setColour (juce::AlertWindow::backgroundColourId, theme::panel);
    setColour (juce::AlertWindow::textColourId, theme::text);
    setColour (juce::ListBox::backgroundColourId, theme::deep);
}

void CarrageenanLook::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& base, bool over, bool down)
{
    auto r = b.getLocalBounds().toFloat().reduced (0.5f);
    auto fill = b.getToggleState() ? b.findColour (juce::TextButton::buttonOnColourId) : base;
    if (down) fill = fill.brighter (0.15f);
    else if (over) fill = fill.brighter (0.07f);
    g.setColour (fill);
    g.fillRoundedRectangle (r, 6.0f);
    g.setColour (b.getToggleState() ? theme::amber : theme::border);
    g.drawRoundedRectangle (r, 6.0f, 1.0f);
}

void CarrageenanLook::drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float minPos, float maxPos,
                                    juce::Slider::SliderStyle style, juce::Slider& s)
{
    if (style == juce::Slider::LinearVertical)
    {
        auto track = juce::Rectangle<float> ((float) x + (float) w * 0.5f - 2.0f, (float) y, 4.0f, (float) h);
        g.setColour (theme::border);
        g.fillRoundedRectangle (track, 2.0f);
        auto thumb = juce::Rectangle<float> ((float) x + (float) w * 0.5f - 18.0f, pos - 11.0f, 36.0f, 22.0f);
        g.setColour (theme::text);
        g.fillRoundedRectangle (thumb, 4.0f);
        g.setColour (theme::deep);
        g.drawHorizontalLine ((int) pos, thumb.getX() + 6, thumb.getRight() - 6);
        return;
    }
    LookAndFeel_V4::drawLinearSlider (g, x, y, w, h, pos, minPos, maxPos, style, s);
}

// ============================================================================
//  Small helpers
// ============================================================================
void stopStealingFocus (juce::Component& c)
{
    if (dynamic_cast<juce::TextEditor*> (&c) == nullptr)
    {
        c.setWantsKeyboardFocus (false);
        c.setMouseClickGrabsKeyboardFocus (false);
    }
    for (auto* child : c.getChildren())
        stopStealingFocus (*child);
}

juce::String beatsToText (double beats)
{
    beats = juce::jmax (0.0, beats);
    const int bar = (int) (beats / 4.0) + 1;
    const int beat = (int) std::fmod (beats, 4.0) + 1;
    const int tick = (int) (std::fmod (beats, 1.0) * 4.0) + 1;
    return juce::String (bar).paddedLeft ('0', 3) + "." + juce::String (beat) + "." + juce::String (tick);
}

void showMessage (const juce::String& title, const juce::String& text)
{
    juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, title, text);
}

// ============================================================================
//  Plugin windows
// ============================================================================
struct PluginWindows::Window : public juce::DocumentWindow
{
    Window (PluginWindows& o, juce::AudioPluginInstance& p, const juce::String& title)
        : DocumentWindow (title, theme::panel, DocumentWindow::closeButton), owner (o), processor (&p)
    {
        setUsingNativeTitleBar (true);
        juce::AudioProcessorEditor* ed = p.hasEditor() ? p.createEditorIfNeeded() : nullptr;
        if (ed == nullptr)
            ed = new juce::GenericAudioProcessorEditor (p);
        setContentOwned (ed, true);
        if (dynamic_cast<juce::GenericAudioProcessorEditor*> (ed) != nullptr)
            setSize (juce::jmax (420, ed->getWidth()), juce::jmin (600, juce::jmax (160, ed->getHeight())));
        setResizable (ed->isResizable() || dynamic_cast<juce::GenericAudioProcessorEditor*> (ed) != nullptr, false);
        setAlwaysOnTop (true);
        centreWithSize (getWidth(), getHeight());
        setVisible (true);
    }
    ~Window() override { clearContentComponent(); }
    void closeButtonPressed() override { owner.closeFor (processor); }
    PluginWindows& owner;
    juce::AudioProcessor* processor;
};

PluginWindows::PluginWindows() = default;
PluginWindows::~PluginWindows() { windows.clear(); }

void PluginWindows::show (juce::AudioPluginInstance& p, const juce::String& title)
{
    for (auto* w : windows)
        if (w->processor == &p)
        {
            w->toFront (true);
            return;
        }
    windows.add (new Window (*this, p, title));
}

void PluginWindows::closeFor (juce::AudioProcessor* p)
{
    for (int i = windows.size(); --i >= 0;)
        if (windows[i]->processor == p)
            windows.remove (i);
}

void PluginWindows::closeAll() { windows.clear(); }

// ============================================================================
//  Plugin chooser + loading
// ============================================================================
void choosePlugin (Engine& engine, bool instruments, juce::Component* target,
                   std::function<void (const juce::PluginDescription&)> onChosen)
{
    auto choices = std::make_shared<std::vector<juce::PluginDescription>>();
    juce::PopupMenu menu;
    menu.addSectionHeader ("Built-in (always available)");
    for (auto& b : builtinList())
        if (b.isInstrument == instruments)
        {
            choices->push_back (describeBuiltin (b));
            menu.addItem ((int) choices->size(), b.name);
        }

    juce::PopupMenu vstMenu;
    std::map<juce::String, juce::PopupMenu> byMaker;
    const auto types = engine.knownPlugins.getTypes();
    auto hasVst3Twin = [&types] (const juce::PluginDescription& d)
    {
        for (auto& o : types)
            if (o.pluginFormatName == "VST3" && o.name.equalsIgnoreCase (d.name)
                && o.manufacturerName.equalsIgnoreCase (d.manufacturerName))
                return true;
        return false;
    };
    for (auto& d : types)
        if (d.isInstrument == instruments)
        {
            const bool isVst2 = d.pluginFormatName == "VST";
            if (isVst2 && hasVst3Twin (d))
                continue;   // the VST3 version of the same plugin is listed instead
            choices->push_back (d);
            byMaker[d.manufacturerName.isEmpty() ? juce::String ("Other") : d.manufacturerName]
                .addItem ((int) choices->size(), isVst2 ? d.name + "  (VST2)" : d.name);
        }
    if (byMaker.empty())
        menu.addItem (-1, "No plugin " + juce::String (instruments ? "instruments" : "effects") + " found yet - use Plugins > Scan", false, false);
    else
    {
        menu.addSectionHeader ("Your plugins");
        for (auto& [maker, sub] : byMaker)
            menu.addSubMenu (maker, sub);
    }

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (target),
                        [choices, onChosen] (int r)
                        {
                            if (r > 0 && r <= (int) choices->size())
                                onChosen ((*choices)[(size_t) r - 1]);
                        });
}

bool loadInstrumentWithFeedback (AppContext& ctx, int trackId, const juce::PluginDescription& d)
{
    juce::String err;
    if (! ctx.engine.setInstrument (trackId, d, err))
    {
        showMessage ("Couldn't load instrument", err);
        return false;
    }
    if (ctx.refreshAll) ctx.refreshAll();
    return true;
}

bool loadEffectWithFeedback (AppContext& ctx, int trackId, int slot, const juce::PluginDescription& d)
{
    juce::String err;
    if (! ctx.engine.insertEffect (trackId, slot, d, err))
    {
        showMessage ("Couldn't load effect", err);
        return false;
    }
    if (ctx.refreshAll) ctx.refreshAll();
    return true;
}

// ============================================================================
//  Audio setup
// ============================================================================
namespace
{
class AudioSetupComponent : public juce::Component, private juce::Timer
{
public:
    explicit AudioSetupComponent (Engine& e)
        : engine (e), selector (e.deviceManager, 0, 8, 0, 2, false, false, true, false)
    {
        addAndMakeVisible (title);
        title.setText ("Where are you working?", juce::dontSendNotification);
        title.setFont (juce::FontOptions (16.0f, juce::Font::bold));
        addAndMakeVisible (travel);
        addAndMakeVisible (home);
        travel.setButtonText ("Travelling - laptop only (Windows Audio, 256)");
        home.setButtonText ("At home - audio interface (ASIO, 128)");
        travel.onClick = [this] { applyPreset (false); };
        home.onClick = [this] { applyPreset (true); };
        addAndMakeVisible (selector);
        addAndMakeVisible (latency);
        latency.setColour (juce::Label::textColourId, theme::muted);
        startTimerHz (4);
        setSize (640, 560);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (16);
        title.setBounds (r.removeFromTop (26));
        auto row = r.removeFromTop (44);
        travel.setBounds (row.removeFromLeft (row.getWidth() / 2 - 4));
        row.removeFromLeft (8);
        home.setBounds (row);
        r.removeFromTop (8);
        latency.setBounds (r.removeFromBottom (40));
        selector.setBounds (r);
    }

private:
    void applyPreset (bool atHome)
    {
        auto& dm = engine.deviceManager;
        juce::StringArray wanted = atHome ? juce::StringArray { "ASIO", "Windows Audio (Low Latency Mode)", "Windows Audio" }
                                          : juce::StringArray { "Windows Audio", "DirectSound", "ALSA", "CoreAudio" };
        for (auto& typeName : wanted)
            for (auto* t : dm.getAvailableDeviceTypes())
                if (t->getTypeName() == typeName)
                {
                    dm.setCurrentAudioDeviceType (typeName, true);
                    auto setup = dm.getAudioDeviceSetup();
                    setup.bufferSize = atHome ? 128 : 256;
                    dm.setAudioDeviceSetup (setup, true);
                    engine.saveSettings();
                    return;
                }
        showMessage ("Audio setup", atHome ? "No ASIO driver found. Install your audio interface's driver (or ASIO4ALL), then try again."
                                           : "Couldn't switch to the built-in Windows driver.");
    }

    void timerCallback() override
    {
        juce::String t;
        if (auto* d = engine.deviceManager.getCurrentAudioDevice())
        {
            const double ms = engine.latencyMs();
            t << d->getTypeName() << " - " << d->getName() << "  |  " << (int) d->getCurrentSampleRate() << " Hz, "
              << d->getCurrentBufferSizeSamples() << " samples  |  round trip " << juce::String (ms, 1) << " ms  -  "
              << (ms <= 12 ? "great for playing live" : ms <= 25 ? "fine for mixing, slight lag when playing" : "best for mixing on battery");
        }
        else
            t = "No audio device is open.";
        latency.setText (t, juce::dontSendNotification);
    }

    Engine& engine;
    juce::Label title, latency;
    juce::TextButton travel, home;
    juce::AudioDeviceSelectorComponent selector;
};

class PluginFolderComponent : public juce::Component
{
public:
    explicit PluginFolderComponent (Engine& e) : engine (e)
    {
        addAndMakeVisible (info);
        info.setText ("VST3 folders. The standard Windows folder is C:\\Program Files\\Common Files\\VST3. "
                      "Add any extra folders, then use Plugins > Scan.", juce::dontSendNotification);
        info.setColour (juce::Label::textColourId, theme::muted);
        addAndMakeVisible (list);
        list.setPath (engine.pluginSearchPath);

        hasVst2 = engine.vst2Available();
        addAndMakeVisible (info2);
        info2.setText (hasVst2 ? "VST2 folders (64-bit .dll plugins). Leave out \"Program Files (x86)\": those are 32-bit "
                                 "plugins and can't load in a 64-bit program."
                               : "VST2 support isn't included in this build.", juce::dontSendNotification);
        info2.setColour (juce::Label::textColourId, theme::muted);
        if (hasVst2)
        {
            addAndMakeVisible (list2);
            list2.setPath (engine.vst2SearchPath);
        }
        setSize (600, hasVst2 ? 560 : 400);
    }
    ~PluginFolderComponent() override
    {
        engine.pluginSearchPath = list.getPath();
        if (hasVst2)
            engine.vst2SearchPath = list2.getPath();
        engine.saveSettings();
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (12);
        if (! hasVst2)
        {
            info2.setBounds (r.removeFromBottom (28));
            info.setBounds (r.removeFromTop (40));
            list.setBounds (r);
            return;
        }
        auto top = r.removeFromTop (r.getHeight() / 2);
        info.setBounds (top.removeFromTop (40));
        list.setBounds (top.withTrimmedBottom (8));
        info2.setBounds (r.removeFromTop (40));
        list2.setBounds (r);
    }
private:
    Engine& engine;
    bool hasVst2 = false;
    juce::Label info, info2;
    juce::FileSearchPathListComponent list, list2;
};

class ScanJob : public juce::ThreadWithProgressWindow
{
public:
    explicit ScanJob (Engine& e) : ThreadWithProgressWindow ("Scanning for plugins...", true, true), engine (e) {}
    void run() override
    {
        for (auto* format : engine.formatManager.getFormats())
        {
            const bool vst3 = format->getName() == "VST3", vst2 = format->getName() == "VST";
            if (! vst3 && ! vst2)
                continue;
            const auto& path = vst3 ? engine.pluginSearchPath : engine.vst2SearchPath;
            if (path.getNumPaths() == 0)
                continue;
            juce::PluginDirectoryScanner scanner (engine.knownPlugins, *format, path, true,
                                                  engine.deadMansPedalFile(), false);
            juce::String name;
            for (;;)
            {
                if (threadShouldExit())
                    break;
                setStatusMessage ((vst3 ? "VST3 - " : "VST2 - ") + scanner.getNextPluginFileThatWillBeScanned());
                if (! scanner.scanNextFile (true, name))
                    break;
                setProgress (scanner.getProgress());
            }
            failed.addArray (scanner.getFailedFiles());
        }
    }
    Engine& engine;
    juce::StringArray failed;
};
} // namespace

static void launchDialog (const juce::String& title, juce::Component* content, bool resizable = true)
{
    juce::DialogWindow::LaunchOptions o;
    o.dialogTitle = title;
    o.content.setOwned (content);
    o.dialogBackgroundColour = theme::panel;
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = resizable;
    o.launchAsync();
}

void showAudioSetup (AppContext& ctx)
{
    launchDialog ("Audio setup", new AudioSetupComponent (ctx.engine));
}

void editPluginFolders (AppContext& ctx)
{
    launchDialog ("Plugin folders", new PluginFolderComponent (ctx.engine));
}

void scanPlugins (AppContext& ctx)
{
    auto* job = new ScanJob (ctx.engine);
    job->launchThread();
    struct Poll : juce::Timer
    {
        Poll (ScanJob* j, AppContext& c) : job (j), ctx (c) { startTimer (300); }
        void timerCallback() override
        {
            if (job->isThreadRunning())
                return;
            stopTimer();
            ctx.engine.savePluginList();
            int inst = 0, fx = 0, v2 = 0;
            for (auto& d : ctx.engine.knownPlugins.getTypes())
            {
                (d.isInstrument ? inst : fx)++;
                if (d.pluginFormatName == "VST") ++v2;
            }
            juce::String msg;
            msg << "Found " << inst << " instruments and " << fx << " effects";
            if (ctx.engine.vst2Available())
                msg << " (" << v2 << " of them VST2)";
            msg << ".";
            if (job->failed.size() > 0)
                msg << "\n\nThese failed to load and have been set aside so they can't crash your songs:\n"
                    << job->failed.joinIntoString ("\n")
                    << "\n\nCommon reasons: a 32-bit plugin (only 64-bit ones work), a missing licence or "
                       "installer step, or a plugin that crashed while being checked. Install the 64-bit or VST3 "
                       "version if there is one.";
            showMessage ("Plugin scan finished", msg);
            delete job;
            delete this;
        }
        ScanJob* job;
        AppContext& ctx;
    };
    new Poll (job, ctx);
}

// ============================================================================
//  Export dialog
// ============================================================================
namespace
{
class ExportJob : public juce::ThreadWithProgressWindow
{
public:
    ExportJob (Engine& e, std::vector<ExportSettings> s, bool asStems = false)
        : ThreadWithProgressWindow ("Exporting...", true, true), engine (e), jobs (std::move (s)), stems (asStems) {}
    void run() override
    {
        for (size_t i = 0; i < jobs.size(); ++i)
        {
            const double base = (double) i / (double) jobs.size(), span = 1.0 / (double) jobs.size();
            auto cb = [this, base, span] (double p, const juce::String& msg)
            {
                setProgress (base + p * span);
                setStatusMessage (msg);
                return ! threadShouldExit();
            };
            auto r = stems ? exportStems (engine, jobs[i], cb) : exportSong (engine, jobs[i], cb);
            report << r.message << "\n\n";
            if (! r.ok) { ok = false; break; }
        }
    }
    Engine& engine;
    std::vector<ExportSettings> jobs;
    bool stems = false;
    juce::String report;
    bool ok = true;
};

class ExportComponent : public juce::Component
{
public:
    explicit ExportComponent (Engine& e) : engine (e)
    {
        auto label = [this] (juce::Label& l, const juce::String& t) { addAndMakeVisible (l); l.setText (t, juce::dontSendNotification); l.setColour (juce::Label::textColourId, theme::muted); };
        label (formatLabel, "Format");
        label (rangeLabel, "What to export");
        label (loudLabel, "Loudness");
        label (note, safeNote);
        note.setJustificationType (juce::Justification::topLeft);

        addAndMakeVisible (format);
        format.addItemList ({ "WAV 24-bit (keep / master)", "WAV 16-bit (CD)", "MP3 320 kbps (share)", "MP3 192 kbps (small)",
                              "Stems - every track as its own WAV (for collaborators)" }, 1);
        format.setSelectedId (1);
        format.onChange = [this] { const bool st = format.getSelectedId() == 5; target.setEnabled (! st); beatTape.setEnabled (! st);
                                   note.setText (st ? stemNote : safeNote, juce::dontSendNotification); };
        addAndMakeVisible (range);
        range.addItemList ({ "Whole song", "Loop region only", "First 8 bars", "First 12 bars", "First 16 bars" }, 1);
        range.setSelectedId (1);
        addAndMakeVisible (target);
        target.addItemList ({ "-14 LUFS  (streaming, recommended)", "-11 LUFS  (loud)", "-9 LUFS  (very loud - beats for rappers)",
                              "-16 LUFS  (quiet / dynamic)", "Don't change loudness (limiter only)" }, 1);
        target.setSelectedId (1);
        addAndMakeVisible (beatTape);
        beatTape.setButtonText ("Beat tape: also export 8, 12 and 16-bar versions");
        addAndMakeVisible (exportButton);
        exportButton.setButtonText ("Export...");
        exportButton.setColour (juce::TextButton::buttonColourId, theme::amber);
        exportButton.setColour (juce::TextButton::textColourOffId, theme::deep);
        exportButton.onClick = [this] { start(); };
        setSize (520, 360);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (18);
        auto row = [&r] (juce::Label& l, juce::Component& c) { l.setBounds (r.removeFromTop (22)); c.setBounds (r.removeFromTop (34)); r.removeFromTop (10); };
        row (formatLabel, format);
        row (rangeLabel, range);
        row (loudLabel, target);
        beatTape.setBounds (r.removeFromTop (28));
        r.removeFromTop (6);
        exportButton.setBounds (r.removeFromBottom (40).removeFromRight (160));
        note.setBounds (r);
    }

private:
    void start()
    {
        ExportSettings s;
        const int f = format.getSelectedId();
        s.format = f == 1 ? ExportSettings::Format::wav24 : f == 2 ? ExportSettings::Format::wav16
                 : f == 3 ? ExportSettings::Format::mp3_320 : ExportSettings::Format::mp3_192;
        const int t = target.getSelectedId();
        s.normalise = t != 5;
        s.targetLufs = t == 1 ? -14.0 : t == 2 ? -11.0 : t == 3 ? -9.0 : -16.0;
        const int rg = range.getSelectedId();
        s.loopOnly = rg == 2;
        s.bars = rg == 3 ? 8 : rg == 4 ? 12 : rg == 5 ? 16 : 0;

        if (f == 5)
        {
            auto suggestedFolder = engine.projectFolder.getChildFile ("Exports").getChildFile ("Stems");
            suggestedFolder.createDirectory();
            chooser = std::make_unique<juce::FileChooser> ("Choose a folder for the stems", suggestedFolder);
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                                  [this, s] (const juce::FileChooser& fc) mutable
            {
                auto dir = fc.getResult();
                if (dir == juce::File()) return;
                s.file = dir;
                auto* job = new ExportJob (engine, { s }, true);
                job->launchThread();
                struct Poll : juce::Timer
                {
                    explicit Poll (ExportJob* j) : job (j) { startTimer (200); }
                    void timerCallback() override
                    {
                        if (job->isThreadRunning()) return;
                        stopTimer();
                        showMessage (job->ok ? "Stems exported" : "Export problem", job->report.trim());
                        if (job->ok) job->jobs.front().file.startAsProcess();
                        delete job;
                        delete this;
                    }
                    ExportJob* job;
                };
                new Poll (job);
            });
            return;
        }

        engine.projectFolder.createDirectory();
        const auto suggested = engine.projectFolder.getChildFile ("Exports").getChildFile (engine.projectName + formatExtension (s.format));
        suggested.getParentDirectory().createDirectory();
        chooser = std::make_unique<juce::FileChooser> ("Export to...", suggested, "*" + formatExtension (s.format));
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                              [this, s] (const juce::FileChooser& fc) mutable
        {
            auto file = fc.getResult();
            if (file == juce::File())
                return;
            s.file = file;
            std::vector<ExportSettings> jobs { s };
            if (beatTape.getToggleState())
                for (int bars : { 8, 12, 16 })
                {
                    auto v = s;
                    v.bars = bars;
                    v.file = file.getSiblingFile (file.getFileNameWithoutExtension() + " " + juce::String (bars) + " bar" + file.getFileExtension());
                    jobs.push_back (v);
                }
            auto* job = new ExportJob (engine, jobs);
            job->launchThread();
            struct Poll : juce::Timer
            {
                explicit Poll (ExportJob* j) : job (j) { startTimer (200); }
                void timerCallback() override
                {
                    if (job->isThreadRunning()) return;
                    stopTimer();
                    showMessage (job->ok ? "Export finished" : "Export problem", job->report.trim());
                    if (job->ok && ! job->jobs.empty())
                        job->jobs.front().file.getParentDirectory().startAsProcess();
                    delete job;
                    delete this;
                }
                ExportJob* job;
            };
            new Poll (job);
        });
    }

    const juce::String safeNote { "Every export goes through a true-peak limiter at -1 dBTP, so it can never clip - "
                                  "even after a phone or streaming site re-encodes it." };
    const juce::String stemNote { "Each unmuted track becomes its own 32-bit float WAV, all starting at the same point and "
                                  "exactly as loud as in your mix. Pick a folder; the files are named after the song and track." };
    Engine& engine;
    juce::Label formatLabel, rangeLabel, loudLabel, note;
    juce::ComboBox format, range, target;
    juce::ToggleButton beatTape;
    juce::TextButton exportButton;
    std::unique_ptr<juce::FileChooser> chooser;
};
} // namespace

void showExportDialog (AppContext& ctx)
{
    launchDialog ("Export your song", new ExportComponent (ctx.engine), false);
}

// ============================================================================
//  Freeze
// ============================================================================
namespace
{
class FreezeJob : public juce::ThreadWithProgressWindow
{
public:
    FreezeJob (Engine& e, int id) : ThreadWithProgressWindow ("Freezing track...", true, true), engine (e), trackId (id) {}
    void run() override
    {
        ok = engine.renderFreezeFile (trackId, file, error, [this] (double p) { setProgress (p); return ! threadShouldExit(); });
    }
    Engine& engine;
    int trackId;
    juce::File file;
    juce::String error;
    bool ok = false;
};
} // namespace

void freezeTrack (AppContext& ctx, int trackId)
{
    auto* job = new FreezeJob (ctx.engine, trackId);
    job->launchThread();
    struct Poll : juce::Timer
    {
        Poll (FreezeJob* j, AppContext& c) : job (j), ctx (c) { startTimer (150); }
        void timerCallback() override
        {
            if (job->isThreadRunning()) return;
            stopTimer();
            juce::String err = job->error;
            if (job->ok && ctx.engine.applyFreeze (job->trackId, job->file, err))
            {
                // close its plugin windows: they're not running while frozen
                if (auto* t = ctx.engine.findTrack (job->trackId))
                {
                    if (t->instrument.instance) ctx.windows.closeFor (t->instrument.instance.get());
                    for (auto& fx : t->effects) if (fx.instance) ctx.windows.closeFor (fx.instance.get());
                }
                ctx.refreshAll();
            }
            else if (err.isNotEmpty())
                showMessage ("Freeze", err);
            delete job;
            delete this;
        }
        FreezeJob* job;
        AppContext& ctx;
    };
    new Poll (job, ctx);
}

// ============================================================================
//  Sidechain ducking menu
// ============================================================================
void showDuckMenu (AppContext& ctx, int trackId, juce::Component* target)
{
    auto& e = ctx.engine;
    auto* t = e.findTrack (trackId);
    if (t == nullptr) return;
    juce::PopupMenu m;
    m.addSectionHeader ("Duck this track when another track plays");
    m.addItem (1, "Off", true, t->duckSourceId == 0);
    juce::PopupMenu sources;
    for (auto& other : e.tracks)
        if (other->id != trackId)
            sources.addItem (1000 + other->id, other->name, true, t->duckSourceId == other->id);
    m.addSubMenu ("Duck when this plays", sources);
    juce::PopupMenu amount;
    for (int pct : { 25, 50, 75, 100 })
        amount.addItem (2000 + pct, juce::String (pct) + "%" + (pct == 50 ? "  (classic EBM pump)" : pct == 100 ? "  (full gate)" : ""),
                        true, std::abs (t->duckDepth * 100.0f - (float) pct) < 1.0f);
    m.addSubMenu ("Amount", amount);
    juce::PopupMenu rel;
    for (int ms : { 60, 150, 300, 500 })
        rel.addItem (3000 + ms, juce::String (ms) + " ms" + (ms == 60 ? "  (tight)" : ms == 150 ? "  (pumping)" : ms == 500 ? "  (slow swell)" : ""),
                     true, std::abs (t->duckReleaseMs - (float) ms) < 1.0f);
    m.addSubMenu ("Release", rel);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (target), [&ctx, trackId] (int r)
    {
        if (r == 0) return;
        {
            Engine::ScopedEdit ed (ctx.engine, "Sidechain");
            auto* tr = ctx.engine.findTrack (trackId);
            if (tr == nullptr) return;
            if (r == 1) tr->duckSourceId = 0;
            else if (r >= 3000) tr->duckReleaseMs = (float) (r - 3000);
            else if (r >= 2000) tr->duckDepth = (float) (r - 2000) / 100.0f;
            else if (r >= 1000) tr->duckSourceId = r - 1000;
        }
        ctx.refreshAll();
    });
}

// ============================================================================
//  Song templates (from the genre analysis)
// ============================================================================
const std::vector<TemplateInfo>& songTemplates()
{
    static const std::vector<TemplateInfo> t {
        { "empty",      "Empty song",          "One audio track.", 120 },
        { "quick",      "Quick idea",          "Drum machine + keys. Lowest CPU, good on battery.", 110 },
        { "hiphop",     "Hip-hop beat",        "Swung drums, sub bass, samples, lead vocal + doubles.", 90 },
        { "metal",      "Metal band",          "Two rhythm guitars, lead, bass DI, drums, vocal.", 180 },
        { "postmetal",  "Post-metal / Doom",   "Slow and huge: two guitars, ambient guitar, bass, drums, vocal.", 70 },
        { "ebm",        "EBM",                 "16th-note sequenced bass, hard drum machine, stabs, pad, vocal.", 125 },
        { "industrial", "Industrial",          "Machine drums, distorted bass, guitar, noise, vocal.", 135 },
        { "synthpop",   "Synthpop",            "Drum machine with swing, chorus bass, arp, lead, vocal.", 118 },
        { "darkwave",   "Darkwave",            "Slow cold drums, chorused bass, clean guitar, pad, vocal.", 100 },
        { "remix",      "Remix (acapella + stems)", "Empty tracks ready for an acapella and stems - drop the files in.", 120 },
    };
    return t;
}

void buildTemplate (AppContext& ctx, const juce::String& id)
{
    auto& e = ctx.engine;
    ctx.windows.closeAll();
    e.newProject();
    Engine::ScopedNoUndo noUndo (e);   // a fresh template starts with an empty undo history
    for (auto& t : songTemplates())
        if (t.id == id)
        {
            e.bpm = t.bpm;
            e.projectName = t.name + " " + juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H%M");
        }

    auto builtin = [] (const juce::String& bid)
    {
        for (auto& b : builtinList())
            if (b.id == bid)
                return describeBuiltin (b);
        return juce::PluginDescription();
    };
    auto audio = [&] (const juce::String& name, std::initializer_list<const char*> fx, float pan = 0.0f)
    {
        auto* t = e.addTrack (TrackType::audio, name);
        t->pan = pan;
        for (auto* f : fx) { juce::String err; e.insertEffect (t->id, -1, builtin (f), err); }
        return t;
    };
    auto inst = [&] (const juce::String& name, const char* instrument, std::initializer_list<const char*> fx)
    {
        auto* t = e.addTrack (TrackType::instrument, name);
        juce::String err;
        e.setInstrument (t->id, builtin (instrument), err);
        for (auto* f : fx) e.insertEffect (t->id, -1, builtin (f), err);
        return t;
    };
    auto pattern = [] (Track* t, std::initializer_list<const char*> rows, float swing)
    {
        int r = 0;
        for (auto* bits : rows)
        {
            for (int s = 0; s < StepPattern::numSteps && bits[s] != 0; ++s)
                t->pattern.steps[r][s] = bits[s] == 'x';
            ++r;
        }
        t->pattern.enabled = true;
        t->pattern.swing = swing;
    };
    auto bassClip = [] (Track* t, std::initializer_list<int> notes16, double bars)
    {
        MidiClip c; c.name = "Bassline"; c.start = 0; c.length = bars * 4.0;
        for (int bar = 0; bar < (int) bars; ++bar)
        {
            int i = 0;
            for (int n : notes16)
            {
                if (n > 0) c.notes.push_back ({ bar * 4.0 + i * 0.25, 0.22, n, 0.85f });
                ++i;
            }
        }
        t->midiClips.push_back (std::move (c));
    };

    if (id == "empty")
        audio ("Audio 1", {});
    else if (id == "quick")
    {
        pattern (inst ("Drums", "drums", {}), { "x...x...x...x...", "....x.......x...", "", "x.x.x.x.x.x.x.x." }, 0.0f);
        inst ("Keys", "keys", { "reverb" });
    }
    else if (id == "hiphop")
    {
        audio ("Sample Chop", { "eq", "bitcrusher" });
        pattern (inst ("Drums", "drums", { "compressor" }), { "x......x..x.....", "....x.......x...", "", "x.x.x.x.x.x.xxx." }, 0.16f);
        inst ("Bass", "bass", { "distortion" });
        auto* v = audio ("Lead Vocal", { "eq", "compressor" });
        v->monitor = false;
        audio ("Ad-libs / Doubles", { "eq", "compressor" }, 0.4f);
    }
    else if (id == "metal" || id == "postmetal")
    {
        const bool doom = id == "postmetal";
        audio ("Rhythm Gtr L", { "eq", "distortion" }, -0.8f);
        audio ("Rhythm Gtr R", { "eq", "distortion" }, 0.8f);
        if (doom) audio ("Ambient Gtr", { "chorus", "delay", "reverb" });
        else      audio ("Lead Gtr", { "eq", "distortion", "delay" });
        audio ("Bass DI", { "compressor", "distortion" });
        pattern (inst ("Drums", "drums", { "compressor", "reverb" }),
                 doom ? std::initializer_list<const char*> { "x.......x.......", "........x.......", "", "x...x...x...x..." }
                      : std::initializer_list<const char*> { "xxxxxxxxxxxxxxxx", "....x.......x...", "", "x.x.x.x.x.x.x.x." }, 0.0f);
        audio ("Vocals", { "eq", "compressor", "reverb" });
    }
    else if (id == "ebm" || id == "industrial")
    {
        const bool ind = id == "industrial";
        pattern (inst (ind ? "Machine Drums" : "Drum Machine", "drums", ind ? std::initializer_list<const char*> { "distortion", "compressor" }
                                                                           : std::initializer_list<const char*> { "compressor" }),
                 { "x...x...x...x...", "....x.......x...", ind ? "....x..x....x..x" : "", "..x...x...x...x." }, 0.0f);
        bassClip (inst ("Seq Bass", "bass", ind ? std::initializer_list<const char*> { "distortion" } : std::initializer_list<const char*> {}),
                  { 33, 33, 45, 33, 33, 33, 43, 33, 29, 29, 41, 29, 31, 31, 43, 36 }, 4);
        if (ind) audio ("Guitar", { "eq", "distortion" }); else inst ("Stab Synth", "synth", { "delay" });
        if (ind) audio ("Noise / Samples", { "bitcrusher", "reverb" }); else inst ("Pad", "pad", { "chorus", "reverb" });
        audio ("Vocals", { "eq", "distortion", "delay" });
    }
    else if (id == "synthpop" || id == "darkwave")
    {
        const bool dark = id == "darkwave";
        pattern (inst ("Drum Machine", "drums", { "reverb" }),
                 dark ? std::initializer_list<const char*> { "x.......x.......", "....x.......x...", "", "x.x.x.x.x.x.x.x." }
                      : std::initializer_list<const char*> { "x...x...x...x...", "....x.......x...", "............x...", "xxxxxxxxxxxxxxxx" },
                 dark ? 0.0f : 0.08f);
        inst ("Bass", dark ? "synth" : "bass", { "chorus" });
        if (dark) audio ("Guitar (clean)", { "chorus", "delay", "reverb" }); else inst ("Arp", "synth", { "delay" });
        inst (dark ? "Pad" : "Lead", dark ? "pad" : "synth", { "reverb" });
        audio ("Vocals", { "eq", "compressor", "reverb" });
    }
    // Sidechain: in the electronic templates the drums pump the bass and pads
    if (id == "ebm" || id == "industrial" || id == "synthpop" || id == "darkwave")
    {
        int drumsId = 0;
        for (auto& t : e.tracks)
            if (t->name.containsIgnoreCase ("drum")) { drumsId = t->id; break; }
        for (auto& t : e.tracks)
            if (drumsId != 0 && (t->name.containsIgnoreCase ("bass") || t->name.containsIgnoreCase ("pad")))
            {
                t->duckSourceId = drumsId;
                t->duckDepth = id == "darkwave" ? 0.3f : 0.5f;
                t->duckReleaseMs = id == "industrial" ? 100.0f : 150.0f;
            }
    }

    if (id == "remix")
    {
        audio ("Acapella", { "eq", "compressor" });
        audio ("Stem 1", {});
        audio ("Stem 2", {});
        pattern (inst ("New Drums", "drums", { "compressor" }), { "x...x...x...x...", "....x.......x...", "", "x.x.x.x.x.x.x.x." }, 0.0f);
        inst ("New Bass", "bass", {});
    }

    if (! e.tracks.empty())
        e.selectedTrackId = e.tracks.front()->id;
    {
        auto unused = e.projectFolder; // the placeholder folder newProject() made
        unused.getChildFile ("Audio").deleteFile();
        unused.deleteFile();
    }
    e.projectFolder = Engine::defaultProjectsFolder().getChildFile (e.projectName);
    e.projectFile = e.projectFolder.getChildFile (e.projectName + ".carrageenan");
    e.dirty = false;
    if (ctx.refreshAll) ctx.refreshAll();
}

} // namespace carrageenan
