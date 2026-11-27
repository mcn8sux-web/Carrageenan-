#include "UI/MainComponent.h"

namespace carrageenan
{

class MainWindow : public juce::DocumentWindow
{
public:
    explicit MainWindow (Engine& engine)
        : DocumentWindow ("Carrageenan", theme::bg, DocumentWindow::allButtons)
    {
        setUsingNativeTitleBar (true);
        auto* content = new MainComponent (engine);
        content->onTitleChange = [this] (const juce::String& t) { if (getName() != t) setName (t); };
        main = content;
        setContentOwned (content, true);
        setResizable (true, false);
        setResizeLimits (1000, 640, 10000, 10000);
       #if JUCE_WINDOWS || JUCE_LINUX
        // Laptop screens: start maximised-ish
        if (auto* d = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
            if (d->userArea.getWidth() <= 1440)
            {
                setBounds (d->userArea);
                setVisible (true);
                return;
            }
       #endif
        centreWithSize (getWidth(), getHeight());
        setVisible (true);
    }

    void closeButtonPressed() override
    {
        main->saveAndQuit();
        juce::JUCEApplication::getInstance()->systemRequestedQuit();
    }

private:
    MainComponent* main = nullptr;
};

class CarrageenanApplication : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override { return "Carrageenan"; }
    const juce::String getApplicationVersion() override { return "0.4.0"; }
    bool moreThanOneInstanceAllowed() override { return false; }

    void initialise (const juce::String& commandLine) override
    {
        engine = std::make_unique<Engine>();
        engine->initialise();

        // Opening a .carrageenan file by double-clicking it
        const auto arg = commandLine.unquoted().trim();
        juce::File toOpen;
        if ((arg.endsWithIgnoreCase (".carrageenan") || arg.endsWithIgnoreCase (".carryon")) && juce::File (arg).existsAsFile())
            toOpen = juce::File (arg);
        else
        {
            // Pick up where you left off
            auto last = engine->appDataFolder().getChildFile ("last-song.txt");
            if (last.existsAsFile())
            {
                juce::File f (last.loadFileAsString().trim());
                if (f.existsAsFile())
                    toOpen = f;
            }
        }
        if (toOpen.existsAsFile())
        {
            juce::String err;
            engine->loadProject (toOpen, err);
        }
        window = std::make_unique<MainWindow> (*engine);
    }

    void shutdown() override
    {
        window.reset();
        if (engine) engine->shutdown();
        engine.reset();
    }

    void systemRequestedQuit() override { quit(); }
    void anotherInstanceStarted (const juce::String&) override {}

private:
    std::unique_ptr<Engine> engine;
    std::unique_ptr<MainWindow> window;
};

} // namespace carrageenan

START_JUCE_APPLICATION (carrageenan::CarrageenanApplication)
