#pragma once
#include "Theme.h"
#include <functional>
#include "Audio/AudioDeviceService.h"
#include "Library/PresetStore.h"
#include "Projects/ProjectStore.h"
#include "Settings/AppSettings.h"
#include "Speech/SpeechEngine.h"

namespace amm
{
/** Settings: audio device, sample rate and buffer size, where recordings and projects are kept, start-up page, automatic
    recovery copies, a live audio-load meter, voice backup, and facts about this installation. Every control changes real
    behaviour and is saved at once. Things that are not offered (theme, language) are not shown. */
class SettingsPage : public juce::Component,
                     private juce::Timer,
                     private juce::ChangeListener
{
public:
    enum class Severity { info, good, warning, problem };

    SettingsPage (AudioDeviceService&, AppSettings&, PresetStore&, ProjectStore&, const SpeechEngine&);
    ~SettingsPage() override;

    // ---- what the owner connects
    std::function<void()> onAutosaveChanged;
    /** Returns why the audio device must not be changed right now (a take is being recorded, the microphone is live), or empty. */
    std::function<juce::String()> audioBusyReason;
    std::function<void()> onFoldersChanged;

    // ---- actions
    void refresh();
    juce::String applyAudioDevice (const DeviceRequest&);
    juce::String setRecordingsFolder (const juce::File&);          // an empty File() restores the default
    juce::String setProjectsFolder (const juce::File&);
    void setStartupMode (AppSettings::StartupMode);
    void setAutosaveSeconds (int);
    juce::String backupVoices (const juce::File&);
    juce::String restoreVoices (const juce::File&);

    // ---- state
    juce::String deviceNote() const { return deviceNoteLabel.getText(); }
    juce::String cpuText() const { return cpuLabel.getText(); }
    juce::String recordingsText() const { return recordingsLabel.getText(); }
    juce::String projectsText() const { return projectsLabel.getText(); }
    juce::String aboutText() const { return aboutLabel.getText(); }
    juce::String statusText() const { return status; }
    Severity statusSeverity() const noexcept { return statusLevel; }
    bool isDeviceControlEnabled (const juce::String& name) const;   // "type", "input", "output", "rate", "buffer"
    int deviceOptionCount (const juce::String& name) const;
    juce::String startupText() const { return startupBox.getText(); }
    juce::String autosaveText() const { return autosaveBox.getText(); }
    juce::String mp3Text() const { return mp3Box.getText(); }
    bool isMp3ControlEnabled() const { return mp3Box.isEnabled(); }
    void setMp3Kbps (int);

    void paint (juce::Graphics&) override;
    void resized() override;
    void visibilityChanged() override;

private:
    class Content;
    void timerCallback() override;
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void layoutContent();
    void refreshDevices();
    void refreshFolders();
    void refreshAbout();
    void deviceBoxChanged (juce::ComboBox*);
    void setStatus (const juce::String&, Severity);
    juce::String fail (const juce::String&);
    juce::String ok (const juce::String&);

    AudioDeviceService& audio;
    AppSettings& settings;
    PresetStore& presets;
    ProjectStore& projects;
    const SpeechEngine& engine;

    std::unique_ptr<Content> content;
    juce::Viewport viewport;
    bool updating = false;
    juce::String status;
    Severity statusLevel = Severity::info;
    double loadValue = 0.0;
    int lastDropouts = 0;

    juce::ComboBox typeBox, inputBox, outputBox, rateBox, bufferBox, startupBox, autosaveBox, mp3Box;
    juce::Label deviceNoteLabel, recordingsLabel, projectsLabel, dataLabel, cpuLabel, aboutLabel, statusLabel, backupNote, autosaveNote, folderNote;
    juce::Label rowLabels[8];
    juce::ProgressBar loadBar { loadValue };
    juce::TextButton recordingsButton { "Choose..." }, recordingsReset { "Use the default" }, recordingsShow { "Show" },
                     projectsButton { "Choose..." }, projectsReset { "Use the default" }, projectsShow { "Show" }, dataShow { "Show" },
                     backupButton { "Back up my voices..." }, restoreButton { "Restore voices..." };
    std::unique_ptr<juce::FileChooser> chooser;
    std::vector<double> rateValues;
    std::vector<int> bufferValues;

    struct Card { juce::Rectangle<int> bounds; juce::String title; };
    std::vector<Card> cards;
    int contentHeight = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SettingsPage)
};
}
