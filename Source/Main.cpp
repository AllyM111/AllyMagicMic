#include <juce_gui_basics/juce_gui_basics.h>
#include "App/MainWindow.h"

class AllyMagicMicApplication : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override    { return JUCE_APPLICATION_NAME_STRING; }
    const juce::String getApplicationVersion() override { return JUCE_APPLICATION_VERSION_STRING; }
    bool moreThanOneInstanceAllowed() override          { return false; }

    void initialise (const juce::String&) override
    {
        settings = std::make_unique<amm::AppSettings> (amm::AppSettings::defaultDirectory());
        audio = std::make_unique<amm::AudioDeviceService> (true, settings->audioDeviceState());
        window = std::make_unique<amm::MainWindow> (*settings, *audio);
    }

    void shutdown() override
    {
        window.reset();   // window first: it uses settings and audio
        audio.reset();
        settings.reset();
    }

    void systemRequestedQuit() override { quit(); }

    void anotherInstanceStarted (const juce::String&) override
    {
        if (window != nullptr)
            window->toFront (true);
    }

private:
    std::unique_ptr<amm::AppSettings> settings;
    std::unique_ptr<amm::AudioDeviceService> audio;
    std::unique_ptr<amm::MainWindow> window;
};

START_JUCE_APPLICATION (AllyMagicMicApplication)
