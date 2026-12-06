#pragma once
#include <juce_data_structures/juce_data_structures.h>
#include <memory>
#include "App/Navigation.h"

namespace amm
{
/** Small persistent key/value store for application state (not user projects).
    Values are written to disk immediately so a crash never loses them. */
class AppSettings
{
public:
    /** @param settingsDirectory folder that will hold settings.props (created if needed). */
    explicit AppSettings (const juce::File& settingsDirectory);

    /** Default per-user location, e.g. %APPDATA%\AllyCyberDev\AllyMagicMic on Windows. */
    static juce::File defaultDirectory();

    Page lastPage() const;
    void setLastPage (Page);

    /** Window state string produced by juce::TopLevelWindow::getWindowStateAsString(), or empty. */
    juce::String windowState() const;
    void setWindowState (const juce::String&);

    /** Where new recordings and saved results go: the open project's folder, otherwise the chosen folder, otherwise
        Documents/Ally Magic Mic/Recordings. */
    juce::File recordingsDirectory() const;
    void setRecordingsDirectory (const juce::File&);

    /** Where projects live. Default: Documents/Ally Magic Mic/Projects. */
    juce::File projectsRoot() const;
    void setProjectsRoot (const juce::File&);

    /** The open project. While one is open, `recordingsDirectory()` is that project's folder, so every studio saves into it.
        Pass an empty id to close the project (saves go back to the normal recordings folder). */
    juce::String activeProjectId() const;
    juce::File activeProjectFolder() const;
    void setActiveProject (const juce::String& id, const juce::File& folder);

    /** Which page opens at start-up. */
    enum class StartupMode { lastPage, dashboard };
    StartupMode startupMode() const;
    void setStartupMode (StartupMode);
    Page startupPage() const;                       // what the mode resolves to

    /** Seconds between automatic recovery copies in the Audio Editor; 0 switches them off. Default 10. */
    static constexpr int autosaveChoices[] { 0, 5, 10, 30, 60 };
    int autosaveSeconds() const;
    void setAutosaveSeconds (int);

    /** MP3 export bit rate in kbps (constant bit rate). Default 192. Anything not in the list is ignored. */
    static constexpr int mp3BitrateChoices[] { 96, 128, 160, 192, 256, 320 };
    int mp3Kbps() const;
    void setMp3Kbps (int);

    /** The audio device choice (driver, devices, sample rate, buffer) as XML, restored at the next start. Empty = defaults. */
    juce::String audioDeviceState() const;
    void setAudioDeviceState (const juce::String&);

    /** True when the settings file was readable (false when it was missing or damaged and defaults are used). */
    bool loadedFromDisk() const noexcept { return loaded; }

    juce::File file() const;

private:
    void write (const juce::String& key, const juce::String& value);

    std::unique_ptr<juce::PropertiesFile> props;
    bool loaded = false;
};
}
