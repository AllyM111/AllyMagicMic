#pragma once
#include "Speech/PiperEngine.h"
#include "UI/Theme.h"
#include "UI/SidebarComponent.h"
#include "UI/TopBarComponent.h"
#include "UI/DashboardPage.h"
#include "UI/VoiceChangerPage.h"
#include "UI/LiveMicrophonePage.h"
#include "UI/TextToVoicePage.h"
#include "UI/AudioEditorPage.h"
#include "UI/VoiceLibraryPage.h"
#include "UI/ProjectsPage.h"
#include "UI/SettingsPage.h"
#include "Storage/Schema.h"
#include "Library/PresetStore.h"
#include "Projects/ProjectStore.h"
#include "Projects/Recovery.h"
#include "Settings/AppSettings.h"
#include "Audio/AudioDeviceService.h"

namespace amm
{
/** The whole window content: sidebar + top bar + the selected studio. */
class MainComponent : public juce::Component,
                      private juce::ChangeListener
{
public:
    MainComponent (AppSettings&, AudioDeviceService&);
    ~MainComponent() override;

    void showPage (Page);
    Page currentPage() const noexcept { return current; }
    bool isSidebarCollapsed() const noexcept { return sidebar.isCollapsed(); }
    VoiceChangerPage* voiceChangerPage() noexcept { return voiceChanger.get(); }
    LiveMicrophonePage* liveMicrophonePage() noexcept { return liveMic.get(); }
    TextToVoicePage* textToVoicePage() noexcept { return textToVoice.get(); }
    AudioEditorPage* audioEditorPage() noexcept { return audioEditor.get(); }
    VoiceLibraryPage* voiceLibraryPage() noexcept { return library.get(); }
    ProjectsPage* projectsPage() noexcept { return projectsView.get(); }
    SettingsPage* settingsPage() noexcept { return settingsView.get(); }
    PresetStore& presetStore() noexcept { return presets; }
    ProjectStore& projectStore() noexcept { return projectStoreObj; }
    RecoveryStore& recoveryStore() noexcept { return recoveryObj; }
    /** Empty when the application database opened; otherwise why it could not (Library and Projects then say so). */
    juce::String storageError() const { return dbError; }

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void refreshDeviceStatus();
    void updateProjectName();
    void applyAutosaveSetting();
    juce::String audioBusyReason() const;
    VoiceChangerPage& ensureVoiceChanger();
    LiveMicrophonePage& ensureLiveMic();
    AudioEditorPage& ensureEditor();

    AppSettings& settings;
    AudioDeviceService& audio;

    Database database;
    juce::String dbError;
    PresetStore presets { database };
    ProjectStore projectStoreObj;
    RecoveryStore recoveryObj;

    SidebarComponent sidebar;
    TopBarComponent topBar;
    DashboardPage dashboard;
    std::unique_ptr<juce::Component> studioPage;   // for pages that are not built yet
    PiperEngine speechEngine;       // the downloaded Piper voices are the only speech source
    std::unique_ptr<AudioEditorPage> audioEditor;
    std::unique_ptr<VoiceLibraryPage> library;
    std::unique_ptr<ProjectsPage> projectsView;
    std::unique_ptr<SettingsPage> settingsView;
    std::unique_ptr<TextToVoicePage> textToVoice;
    std::unique_ptr<LiveMicrophonePage> liveMic;       // kept alive so the chain settings survive navigation
    std::unique_ptr<VoiceChangerPage> voiceChanger;   // kept alive while the app runs so clips and recordings survive navigation
    Page current = Page::Dashboard;
    juce::TooltipWindow tooltips { this, 400 };
};
}
