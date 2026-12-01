#include "MainComponent.h"
#include "Dialogs.h"

namespace carrageenan
{

static const char* noteKeys = "awsedftgyhujk";  // A..K = C..C, like the mockup

MainComponent::MainComponent (Engine& e)
    : engine (e), ctx { e, windows, {}, {}, {} },
      keyboard (e.keyboardState, juce::MidiKeyboardComponent::horizontalKeyboard)
{
    juce::LookAndFeel::setDefaultLookAndFeel (&look);
    octave = 5;

    ctx.refreshAll = [this] { refreshAll(); };
    ctx.openPianoRoll = [this] (int trackId, int clipIndex)
    {
        ctx.pianoRollTrack = trackId;
        ctx.pianoRollClip = clipIndex;
        engine.selectedTrackId = trackId;
        pianoRoll->refresh();
        showView (2);
    };
    ctx.openSteps = [this] (int trackId) { engine.selectedTrackId = trackId; showView (3); };
    engine.onPluginWillBeDeleted = [this] (juce::AudioProcessor* p) { windows.closeFor (p); };

    // --- top bar -------------------------------------------------------------
    addAndMakeVisible (logo);
    logo.setText ("Carrageenan", juce::dontSendNotification);
    logo.setFont (juce::FontOptions (17.0f, juce::Font::bold));
    logo.setColour (juce::Label::textColourId, theme::amber);

    addAndMakeVisible (fileButton);
    fileButton.onClick = [this] { showFileMenu(); };
    addAndMakeVisible (pluginsButton);
    pluginsButton.onClick = [this] { showPluginsMenu(); };
    addAndMakeVisible (undoButton);
    addAndMakeVisible (redoButton);
    undoButton.onClick = [this] { doUndo (false); };
    redoButton.onClick = [this] { doUndo (true); };

    const char* tabNames[] = { "Arrange", "Mixer", "Piano roll", "Steps" };
    for (int i = 0; i < 4; ++i)
    {
        addAndMakeVisible (tabs[i]);
        tabs[i].setButtonText (tabNames[i]);
        tabs[i].setRadioGroupId (1);
        tabs[i].setClickingTogglesState (true);
        tabs[i].onClick = [this, i] { showView (i); };
    }

    auto transport = [this] (juce::TextButton& b, const juce::String& text, const juce::String& tip)
    {
        addAndMakeVisible (b);
        b.setButtonText (text);
        b.setTooltip (tip);
    };
    transport (toStart, "|<", "Go to start (Home)");
    transport (stopButton, "Stop", "Stop (Space)");
    transport (playButton, "Play", "Play / stop (Space)");
    transport (recordButton, "Rec", "Record armed tracks (R)");
    transport (loopButton, "Loop", "Loop (L). Shift-drag on the ruler to set the loop.");
    transport (clickButton, "Click", "Metronome");
    playButton.setColour (juce::TextButton::buttonColourId, theme::green);
    playButton.setColour (juce::TextButton::textColourOffId, theme::deep);
    recordButton.setColour (juce::TextButton::buttonColourId, theme::red.darker (0.3f));
    loopButton.setClickingTogglesState (true);
    clickButton.setClickingTogglesState (true);
    toStart.onClick = [this] { engine.setPositionBeats (0.0); };
    stopButton.onClick = [this] { engine.stop(); };
    playButton.onClick = [this] { engine.togglePlay(); };
    recordButton.onClick = [this]
    {
        if (engine.recording) { engine.stopRecording(); return; }
        bool anyArmed = false;
        for (auto& t : engine.tracks) anyArmed = anyArmed || t->armed;
        if (! anyArmed) { showMessage ("Record", "Arm a track first: press its R button. Audio tracks record your input; "
                                                "instrument tracks record what you play on the laptop keys or a MIDI keyboard."); return; }
        engine.startRecording();
    };
    loopButton.onClick = [this] { engine.looping = loopButton.getToggleState(); arrange->repaintLanes(); };
    clickButton.onClick = [this] { engine.metronome = clickButton.getToggleState(); };

    addAndMakeVisible (position);
    position.setFont (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 20.0f, juce::Font::plain));
    position.setColour (juce::Label::textColourId, theme::green);
    position.setColour (juce::Label::backgroundColourId, theme::deep);
    position.setJustificationType (juce::Justification::centred);

    addAndMakeVisible (bpm);
    bpm.setSliderStyle (juce::Slider::LinearBar);
    bpm.setRange (40.0, 260.0, 1.0);
    bpm.setValue (engine.bpm.load(), juce::dontSendNotification);
    bpm.setTextValueSuffix (" BPM");
    bpm.setTooltip ("Tempo - drag or double-click to type");
    bpm.onValueChange = [this]
    {
        const double beats = engine.getPositionBeats();
        engine.checkpointCoalesced ("bpm", "Tempo");
        engine.bpm = bpm.getValue();
        engine.setPositionBeats (beats);
        engine.dirty = true;
        arrange->repaintLanes();
    };

    addAndMakeVisible (keyButton);
    keyButton.setTooltip ("Song key: the piano roll and step sequencer follow it, and imported audio is checked against it");
    keyButton.onClick = [this] { showSongKeyMenu (ctx, &keyButton, [this] { refreshAll(); }); };

    addAndMakeVisible (deviceButton);
    deviceButton.setColour (juce::TextButton::textColourOffId, theme::muted);
    deviceButton.onClick = [this] { showAudioSetup (ctx); };
    addAndMakeVisible (exportButton);
    exportButton.setColour (juce::TextButton::buttonColourId, theme::amber);
    exportButton.setColour (juce::TextButton::textColourOffId, theme::deep);
    exportButton.onClick = [this] { showExportDialog (ctx); };

    // --- views -----------------------------------------------------------------
    arrange = std::make_unique<ArrangeView> (ctx);
    mixer = std::make_unique<MixerView> (ctx);
    pianoRoll = std::make_unique<PianoRollView> (ctx);
    stepView = std::make_unique<StepView> (ctx);
    for (View* v : { (View*) arrange.get(), (View*) mixer.get(), (View*) pianoRoll.get(), (View*) stepView.get() })
        addChildComponent (v);

    // --- bottom ------------------------------------------------------------------
    addAndMakeVisible (keyboard);
    keyboard.setAvailableRange (24, 108);
    keyboard.setLowestVisibleKey (48);
    keyboard.setOctaveForMiddleC (3);
    keyboard.setColour (juce::MidiKeyboardComponent::whiteNoteColourId, juce::Colour (0xffd9dce1));
    keyboard.setColour (juce::MidiKeyboardComponent::blackNoteColourId, theme::panel2);
    keyboard.setColour (juce::MidiKeyboardComponent::keySeparatorLineColourId, theme::border);
    keyboard.setColour (juce::MidiKeyboardComponent::upDownButtonBackgroundColourId, theme::panel);
    addAndMakeVisible (status);
    status.setFont (juce::FontOptions (11.0f));
    status.setColour (juce::Label::textColourId, theme::muted);

    engine.addChangeListener (this);
    refreshAll();
    showView (0);
    tabs[0].setToggleState (true, juce::dontSendNotification);
    stopStealingFocus (*this);
    setWantsKeyboardFocus (true);
    setSize (1366, 800);
    startTimerHz (20);
}

MainComponent::~MainComponent()
{
    engine.removeChangeListener (this);
    engine.onPluginWillBeDeleted = nullptr;
    closeTuner();
    windows.closeAll();
    juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
}

void MainComponent::saveAndQuit()
{
    closeTuner();
    windows.closeAll();
    if (engine.dirty)
        engine.saveProject (engine.projectFile);
}

void MainComponent::refreshAll()
{
    arrange->refresh();
    mixer->refresh();
    pianoRoll->refresh();
    stepView->refresh();
    bpm.setValue (engine.bpm.load(), juce::dontSendNotification);
    updateKeyButton();
    loopButton.setToggleState (engine.looping, juce::dontSendNotification);
    stopStealingFocus (*this);
    setWantsKeyboardFocus (true);   // the main window itself keeps the keys (for shortcuts and laptop notes)
    grabKeyboardFocus();
}

void MainComponent::updateKeyButton()
{
    const auto& k = engine.songKey;
    juce::String text = "Key";
    if (k.isSet())
    {
        text = keys::noteNames()[k.root];
        if (k.scale == 0) {}
        else if (k.scale == 1) text << "m";
        else text << " " << keys::scaleNames()[k.scale].toLowerCase().replace ("minor", "min").replace ("major", "maj");
    }
    keyButton.setButtonText (text);
    keyButton.setColour (juce::TextButton::textColourOffId, k.isSet() ? theme::amber : theme::muted);
}

void MainComponent::showView (int index)
{
    View* views[] = { arrange.get(), mixer.get(), pianoRoll.get(), stepView.get() };
    for (int i = 0; i < 4; ++i)
    {
        views[i]->setVisible (i == index);
        tabs[i].setToggleState (i == index, juce::dontSendNotification);
    }
    current = views[index];
    currentIndex = index;
    current->refresh();
    grabKeyboardFocus();
}

void MainComponent::paint (juce::Graphics& g)
{
    g.fillAll (theme::bg);
    g.setColour (theme::panel);
    g.fillRect (0, 0, getWidth(), 56);
    g.setColour (theme::border);
    g.drawHorizontalLine (56, 0, (float) getWidth());
    g.setColour (theme::panel);
    g.fillRect (0, getHeight() - 92, getWidth(), 92);
    g.setColour (theme::border);
    g.drawHorizontalLine (getHeight() - 92, 0, (float) getWidth());
}

void MainComponent::resized()
{
    auto r = getLocalBounds();
    auto top = r.removeFromTop (56).reduced (10, 9);
    logo.setBounds (top.removeFromLeft (100));
    fileButton.setBounds (top.removeFromLeft (48)); top.removeFromLeft (4);
    pluginsButton.setBounds (top.removeFromLeft (64)); top.removeFromLeft (8);
    undoButton.setBounds (top.removeFromLeft (50)); top.removeFromLeft (3);
    redoButton.setBounds (top.removeFromLeft (50)); top.removeFromLeft (10);
    for (auto& t : tabs) { t.setBounds (top.removeFromLeft (t.getButtonText() == "Piano roll" ? 76 : 66)); top.removeFromLeft (3); }
    top.removeFromLeft (8);
    exportButton.setBounds (top.removeFromRight (74)); top.removeFromRight (6);
    // the transport needs ~500 px; the device box gets whatever is left
    deviceButton.setBounds (top.removeFromRight (juce::jlimit (0, 260, top.getWidth() - 600)));
    deviceButton.setVisible (deviceButton.getWidth() > 60);
    top.removeFromRight (6);
    for (auto* b : { &toStart, &stopButton, &playButton, &recordButton, &loopButton })
    {
        b->setBounds (top.removeFromLeft (b == &toStart ? 32 : 48));
        top.removeFromLeft (3);
    }
    top.removeFromLeft (4);
    position.setBounds (top.removeFromLeft (100));
    top.removeFromLeft (4);
    clickButton.setBounds (top.removeFromRight (48));
    top.removeFromRight (4);
    keyButton.setBounds (top.removeFromRight (juce::jlimit (56, 110, top.getWidth() - 90)));
    top.removeFromRight (4);
    bpm.setBounds (top);

    auto bottom = r.removeFromBottom (92);
    status.setBounds (bottom.removeFromBottom (22).reduced (10, 0));
    keyboard.setBounds (bottom.reduced (10, 4));
    keyboard.setKeyWidth ((float) keyboard.getWidth() / 36.0f); // about 5 octaves visible
    keyboard.setLowestVisibleKey (octave * 12 - 24);

    for (View* v : { (View*) arrange.get(), (View*) mixer.get(), (View*) pianoRoll.get(), (View*) stepView.get() })
        v->setBounds (r);
}

void MainComponent::updateTransportButtons()
{
    playButton.setButtonText (engine.playing ? "Pause" : "Play");
    recordButton.setColour (juce::TextButton::buttonColourId, engine.recording ? theme::red : theme::red.darker (0.6f));
    loopButton.setToggleState (engine.looping, juce::dontSendNotification);
}

void MainComponent::timerCallback()
{
    position.setText (beatsToText (engine.getPositionBeats()), juce::dontSendNotification);
    updateTransportButtons();

    juce::String dev = "No audio device - click to set up";
    if (auto* d = engine.deviceManager.getCurrentAudioDevice())
        dev = d->getName().substring (0, 26) + " - " + juce::String (engine.latencyMs(), 0) + " ms - CPU "
            + juce::String ((int) (engine.deviceManager.getCpuUsage() * 100)) + "%";
    deviceButton.setButtonText (dev);

    if (currentIndex == 3 && engine.selectedTrackId != lastSelectedTrack)
        stepView->refresh();
    lastSelectedTrack = engine.selectedTrackId;

    juce::String s;
    auto* sel = engine.selectedTrack();
    s << "Space play/stop   R record   L loop   Ctrl+Z undo   Ctrl+S save   Ctrl+E export   |   Laptop keys A-K play notes"
      << " (octave " << (octave - 2) << ", Z/X change, C/V velocity " << (int) (keyVelocity * 127) << ") on: "
      << (sel ? sel->name : juce::String ("-"));
    if (engine.recording) s = "RECORDING...  press R or Space to stop    |    " + s;
    if (juce::Time::currentTimeMillis() < flashUntil) s = flashMessage + "    |    " + s;

    undoButton.setEnabled (engine.canUndo());
    redoButton.setEnabled (engine.canRedo());
    undoButton.setTooltip (engine.canUndo() ? "Undo " + engine.nextUndoName() + " (Ctrl+Z)" : juce::String ("Nothing to undo"));
    redoButton.setTooltip (engine.canRedo() ? "Redo " + engine.nextRedoName() + " (Ctrl+Y)" : juce::String ("Nothing to redo"));
    status.setText (s, juce::dontSendNotification);

    if (onTitleChange)
        onTitleChange (engine.projectName + (engine.dirty ? " *" : "") + " - Carrageenan");

    // keep keyboard focus on the main window so the laptop keys keep playing notes
    // (unless you're typing in a text box or a dialog is open)
    auto* focused = juce::Component::getCurrentlyFocusedComponent();
    const bool typing = dynamic_cast<juce::TextEditor*> (focused) != nullptr;
    if (! typing && ! hasKeyboardFocus (false) && juce::Component::getCurrentlyModalComponent() == nullptr)
        if (auto* tlw = dynamic_cast<juce::TopLevelWindow*> (getTopLevelComponent()); tlw != nullptr && tlw->isActiveWindow())
            grabKeyboardFocus();

}

void MainComponent::changeListenerCallback (juce::ChangeBroadcaster*)
{
    updateTransportButtons();
}

bool MainComponent::keyPressed (const juce::KeyPress& key)
{
    const auto mods = key.getModifiers();
    const int code = (int) juce::CharacterFunctions::toUpperCase ((juce::juce_wchar) key.getKeyCode());
    if (mods.isCommandDown())
    {
        if (code == 'T') { showTuner (ctx); return true; }
        if (code == 'Z' && mods.isShiftDown()) { doUndo (true); return true; }
        if (code == 'Z') { doUndo (false); return true; }
        if (code == 'Y') { doUndo (true); return true; }
        if (code == 'S' && mods.isShiftDown()) { if (engine.saveNewVersion()) showMessage ("Saved new version", engine.projectFile.getFileName()); return true; }
        if (code == 'S') { saveSong (false); return true; }
        if (code == 'O') { openSong(); return true; }
        if (code == 'E') { showExportDialog (ctx); return true; }
        if (code == 'N') { showFileMenu(); return true; }
        return false;
    }
    if (code == juce::KeyPress::spaceKey) { engine.togglePlay(); return true; }
    if (code == juce::KeyPress::homeKey || code == juce::KeyPress::returnKey) { engine.setPositionBeats (0.0); return true; }
    if (code == juce::KeyPress::deleteKey || code == juce::KeyPress::backspaceKey) { if (current) current->deleteSelection(); return true; }
    const auto ch = juce::CharacterFunctions::toLowerCase (key.getTextCharacter());
    if (ch == 'r') { recordButton.triggerClick(); return true; }
    if (ch == 'l') { engine.looping = ! engine.looping; arrange->repaintLanes(); return true; }
    if (ch == 'z') { octave = juce::jmax (1, octave - 1); keyboard.setLowestVisibleKey (octave * 12 - 12); return true; }
    if (ch == 'x') { octave = juce::jmin (9, octave + 1); keyboard.setLowestVisibleKey (octave * 12 - 12); return true; }
    if (ch == 'c') { keyVelocity = juce::jmax (0.1f, keyVelocity - 0.1f); return true; }
    if (ch == 'v') { keyVelocity = juce::jmin (1.0f, keyVelocity + 0.1f); return true; }
    if (juce::String (noteKeys).containsChar (ch)) return true;
    return false;
}

bool MainComponent::keyStateChanged (bool)
{
    bool used = false;
    const juce::String keys (noteKeys);
    for (int i = 0; i < keys.length(); ++i)
    {
        const int note = octave * 12 + i;
        const bool down = juce::KeyPress::isKeyCurrentlyDown (juce::CharacterFunctions::toUpperCase (keys[i]))
                       || juce::KeyPress::isKeyCurrentlyDown (keys[i]);
        if (down && ! heldNotes.count (note))
        {
            if (juce::ModifierKeys::getCurrentModifiers().isCommandDown()) continue;
            heldNotes.insert (note);
            engine.keyboardState.noteOn (1, note, keyVelocity);
            used = true;
        }
        else if (! down && heldNotes.count (note))
        {
            heldNotes.erase (note);
            engine.keyboardState.noteOff (1, note, 0.0f);
            used = true;
        }
    }
    return used;
}

void MainComponent::doUndo (bool redo)
{
    const auto name = redo ? engine.nextRedoName() : engine.nextUndoName();
    if (! (redo ? engine.redo() : engine.undo()))
        return;
    arrange->selection = {};
    pianoRoll->selectedNote = -1;
    refreshAll();
    current->refresh();
    flashMessage = (redo ? "Redid: " : "Undid: ") + name;
    flashUntil = juce::Time::currentTimeMillis() + 2500;
}

// ============================================================================
//  Menus
// ============================================================================
void MainComponent::showFileMenu()
{
    juce::PopupMenu newMenu;
    int id = 100;
    for (auto& t : songTemplates())
        newMenu.addItem (id++, t.name + "  -  " + t.description);

    juce::PopupMenu m;
    m.addSubMenu ("New song from template", newMenu);
    m.addItem (2, "Open song...                Ctrl+O");
    m.addItem (9, "Undo " + engine.nextUndoName() + "        Ctrl+Z", engine.canUndo());
    m.addItem (10, "Redo " + engine.nextRedoName() + "        Ctrl+Y", engine.canRedo());
    m.addSeparator();
    m.addItem (3, "Save                             Ctrl+S");
    m.addItem (4, "Save as...");
    m.addItem (5, "Save new version          Ctrl+Shift+S");
    m.addItem (6, "Show song folder");
    m.addSeparator();
    m.addItem (7, "Export...                        Ctrl+E");
    m.addItem (8, "Audio setup...");

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&fileButton), [this] (int r)
    {
        if (r >= 100)
        {
            const auto& list = songTemplates();
            if (r - 100 < (int) list.size())
            {
                if (engine.dirty) engine.saveProject (engine.projectFile);
                buildTemplate (ctx, list[(size_t) (r - 100)].id);
                ctx.pianoRollClip = -1;
                showView (0);
            }
        }
        else if (r == 2) openSong();
        else if (r == 3) saveSong (false);
        else if (r == 4) saveSong (true);
        else if (r == 5) { if (engine.saveNewVersion()) showMessage ("Saved new version", engine.projectFile.getFileName() + "\n\nIt shares the audio files with the other versions, so it takes almost no space."); }
        else if (r == 6) { engine.projectFolder.createDirectory(); engine.projectFolder.startAsProcess(); }
        else if (r == 7) showExportDialog (ctx);
        else if (r == 8) showAudioSetup (ctx);
        else if (r == 9) doUndo (false);
        else if (r == 10) doUndo (true);
    });
}

void MainComponent::showPluginsMenu()
{
    int inst = 0, fx = 0;
    for (auto& d : engine.knownPlugins.getTypes())
        (d.isInstrument ? inst : fx)++;
    juce::PopupMenu m;
    const juce::String kinds = engine.vst2Available() ? "VST3 + VST2" : "VST3";
    m.addSectionHeader (juce::String (inst) + " instruments, " + juce::String (fx) + " effects found (" + kinds + ")");
    m.addItem (1, "Scan for " + kinds + " plugins");
    m.addItem (2, "Plugin folders...");
    const auto failed = engine.failedPlugins();
    if (failed.size() > 0)
    {
        juce::PopupMenu f;
        for (int i = 0; i < failed.size(); ++i)
            f.addItem (1000 + i, juce::File (failed[i]).getFileName() + "  (click to try again next scan)");
        m.addSubMenu ("Failed plugins (" + juce::String (failed.size()) + ")", f);
    }
    m.addItem (3, "Forget all scanned plugins");
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&pluginsButton), [this, failed] (int r)
    {
        if (r == 1) scanPlugins (ctx);
        else if (r == 2) editPluginFolders (ctx);
        else if (r == 3) { engine.knownPlugins.clear(); engine.knownPlugins.clearBlacklistedFiles(); engine.savePluginList(); }
        else if (r >= 1000) { engine.knownPlugins.removeFromBlacklist (failed[r - 1000]); engine.savePluginList(); }
    });
}

void MainComponent::openSong()
{
    chooser = std::make_unique<juce::FileChooser> ("Open a song", Engine::defaultProjectsFolder(), "*.carrageenan;*.carryon");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& fc)
    {
        auto f = fc.getResult();
        if (! f.existsAsFile()) return;
        if (engine.dirty) engine.saveProject (engine.projectFile);
        windows.closeAll();
        juce::String err;
        const bool ok = engine.loadProject (f, err);
        ctx.pianoRollClip = -1;
        refreshAll();
        showView (0);
        if (! ok || err.isNotEmpty())
            showMessage (ok ? "Song opened" : "Couldn't open song", err);
    });
}

void MainComponent::saveSong (bool saveAs)
{
    if (! saveAs)
    {
        if (! engine.saveProject (engine.projectFile))
            showMessage ("Save", "Couldn't save to " + engine.projectFile.getFullPathName());
        return;
    }
    chooser = std::make_unique<juce::FileChooser> ("Save song as", engine.projectFile, "*.carrageenan");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting, [this] (const juce::FileChooser& fc)
    {
        auto f = fc.getResult();
        if (f == juce::File()) return;
        if (! engine.saveProject (f.withFileExtension (".carrageenan")))
            showMessage ("Save", "Couldn't save to " + f.getFullPathName());
    });
}

} // namespace carrageenan
