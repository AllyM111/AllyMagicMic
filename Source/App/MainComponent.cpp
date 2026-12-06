#include "MainComponent.h"
#include "UI/StudioPage.h"

namespace amm
{
MainComponent::MainComponent (AppSettings& s, AudioDeviceService& a)
    : settings (s), audio (a),
      projectStoreObj (database, s.projectsRoot()),
      recoveryObj (s.file().getParentDirectory().getChildFile ("recovery"))
{
    dbError = openAppDatabase (database, settings.file().getParentDirectory().getChildFile ("ally-magic-mic.db"));
    if (dbError.isEmpty() && settings.activeProjectId().isNotEmpty())
    {
        // the open project must still exist and not be in the trash; otherwise saves would go to a stale folder
        Project p;
        if (projectStoreObj.open (settings.activeProjectId(), &p).failed() || p.trashed)
            settings.setActiveProject ({}, {});
        else
            settings.setActiveProject (p.id, p.folder);
    }

    setWantsKeyboardFocus (true);
    setTitle ("Ally Magic Mic");

    addAndMakeVisible (sidebar);
    addAndMakeVisible (topBar);
    addChildComponent (dashboard);

    sidebar.onPageSelected = [this] (Page p) { showPage (p); };
    topBar.onSettingsClicked = [this] { showPage (Page::Settings); };
    dashboard.onOpenPage = [this] (Page p) { showPage (p); };
    topBar.setSaveEnabled (false, "Each studio has its own Save button. Open a project in My Projects to save into its folder.");
    updateProjectName();

    audio.addChangeListener (this);
    refreshDeviceStatus();

    setSize (1280, 800);
    showPage (settings.startupPage());
}

MainComponent::~MainComponent()
{
    audio.removeChangeListener (this);
    settingsView.reset();
    projectsView.reset();
    library.reset();        // stops a running preview
    audioEditor.reset();    // stops playback, any running effect and the autosave
    textToVoice.reset();    // stops a running job and playback
    liveMic.reset();        // closes the microphone and finalises any take
    voiceChanger.reset();   // finalises any recording in progress before the audio device goes away
}

void MainComponent::changeListenerCallback (juce::ChangeBroadcaster*) { refreshDeviceStatus(); }

void MainComponent::refreshDeviceStatus()
{
    const auto status = audio.status();
    topBar.setDeviceStatus (status);
    dashboard.setDeviceStatus (status);
}

void MainComponent::applyAutosaveSetting()
{
    if (audioEditor == nullptr)
        return;
    const int seconds = settings.autosaveSeconds();
    audioEditor->setAutosaveEnabled (seconds > 0);
    if (seconds > 0)
        audioEditor->setAutosaveInterval (seconds * 1000);
}

juce::String MainComponent::audioBusyReason() const
{
    if (liveMic != nullptr && liveMic->engine().isRecording())
        return "the Live Microphone is recording a take. Stop the recording first.";
    if (liveMic != nullptr && liveMic->engine().running())
        return "the Live Microphone is on. Turn it off first.";
    if (voiceChanger != nullptr && voiceChanger->recorder().isRecording())
        return "the Voice Changer is recording. Stop the recording first.";
    return {};
}

void MainComponent::updateProjectName()
{
    juce::String name;
    if (const auto id = settings.activeProjectId(); id.isNotEmpty())
        if (const auto p = projectStoreObj.find (id))
            name = p->name;
    topBar.setProjectName (name);
}

VoiceChangerPage& MainComponent::ensureVoiceChanger()
{
    if (voiceChanger == nullptr)
    {
        voiceChanger = std::make_unique<VoiceChangerPage> (audio, settings);
        addChildComponent (*voiceChanger);
        resized();
    }
    return *voiceChanger;
}

LiveMicrophonePage& MainComponent::ensureLiveMic()
{
    if (liveMic == nullptr)
    {
        liveMic = std::make_unique<LiveMicrophonePage> (audio, settings);
        addChildComponent (*liveMic);
        resized();
    }
    return *liveMic;
}

AudioEditorPage& MainComponent::ensureEditor()
{
    if (audioEditor == nullptr)
    {
        audioEditor = std::make_unique<AudioEditorPage> (audio, settings);
        audioEditor->setRecoveryStore (&recoveryObj);
        applyAutosaveSetting();
        addChildComponent (*audioEditor);
        resized();
    }
    return *audioEditor;
}

void MainComponent::showPage (Page p)
{
    current = p;
    settings.setLastPage (p);
    sidebar.setSelectedPage (p, false);

    studioPage.reset();
    dashboard.setVisible (p == Page::Dashboard);
    if (voiceChanger != nullptr)
        voiceChanger->setVisible (p == Page::VoiceChanger);
    if (liveMic != nullptr)
        liveMic->setVisible (p == Page::LiveMicrophone);
    if (textToVoice != nullptr)
        textToVoice->setVisible (p == Page::TextToVoice);
    if (audioEditor != nullptr)
        audioEditor->setVisible (p == Page::AudioEditor);
    if (library != nullptr)
        library->setVisible (p == Page::VoiceLibrary);
    if (settingsView != nullptr)
        settingsView->setVisible (p == Page::Settings);
    if (projectsView != nullptr)
        projectsView->setVisible (p == Page::Projects);

    if (p == Page::VoiceChanger)
        ensureVoiceChanger().setVisible (true);
    else if (p == Page::AudioEditor)
        ensureEditor().setVisible (true);
    else if (p == Page::VoiceLibrary)
    {
        if (library == nullptr)
        {
            library = std::make_unique<VoiceLibraryPage> (audio, settings, presets, speechEngine);
            library->currentChain = [this] { return ensureVoiceChanger().effects(); };
            library->onUseInVoiceChanger = [this] (const EffectsSettings& fx, const juce::String& name)
            {
                ensureVoiceChanger().applyExternalEffects (fx, name);
                showPage (Page::VoiceChanger);
            };
            library->onUseInLiveMicrophone = [this] (const EffectsSettings& fx, const juce::String& name)
            {
                ensureLiveMic().applyExternalEffects (fx, name);
                showPage (Page::LiveMicrophone);
            };
            if (dbError.isNotEmpty())
                library->notify ("Your saved voices and favourites are unavailable: " + dbError, true);
            addChildComponent (*library);
        }
        library->refresh();
        library->setVisible (true);
    }
    else if (p == Page::Settings)
    {
        if (settingsView == nullptr)
        {
            settingsView = std::make_unique<SettingsPage> (audio, settings, presets, projectStoreObj, speechEngine);
            settingsView->onAutosaveChanged = [this] { applyAutosaveSetting(); };
            settingsView->audioBusyReason = [this] { return audioBusyReason(); };
            settingsView->onFoldersChanged = [this] { if (projectsView != nullptr) projectsView->refresh(); };
            addChildComponent (*settingsView);
        }
        settingsView->setVisible (true);
    }
    else if (p == Page::Projects)
    {
        if (projectsView == nullptr)
        {
            projectsView = std::make_unique<ProjectsPage> (settings, projectStoreObj, recoveryObj);
            projectsView->onActiveProjectChanged = [this] { updateProjectName(); };
            projectsView->onOpenInEditor = [this] (const juce::File& f) -> juce::String
            {
                auto& editor = ensureEditor();
                if (editor.hasUnsavedWork())
                    return "The Audio Editor has unsaved edits. Save them, or open the Audio Editor and discard them, first.";
                if (auto e = editor.openFile (f); e.isNotEmpty())
                    return e;
                showPage (Page::AudioEditor);
                return {};
            };
            projectsView->onRestoreSession = [this] () -> juce::String
            {
                auto& editor = ensureEditor();
                if (editor.hasUnsavedWork())
                    return "The Audio Editor has unsaved edits. Save them, or open the Audio Editor and discard them, first.";
                const auto info = recoveryObj.pending();
                auto audioData = recoveryObj.loadAudio();
                if (! info.has_value() || ! audioData.has_value())
                    return "The recovered session could not be read.";
                editor.openRecovered (std::move (*audioData), info->sampleRate, info->name);
                showPage (Page::AudioEditor);
                return {};
            };
            if (dbError.isNotEmpty())
                projectsView->notify ("Projects are unavailable: " + dbError, true);
            addChildComponent (*projectsView);
        }
        projectsView->setVisible (true);
    }
    else if (p == Page::TextToVoice)
    {
        if (textToVoice == nullptr)
        {
            textToVoice = std::make_unique<TextToVoicePage> (audio, settings, speechEngine);
            addChildComponent (*textToVoice);
        }
        textToVoice->setVisible (true);
    }
    else if (p == Page::LiveMicrophone)
    {
        if (liveMic == nullptr)
        {
            liveMic = std::make_unique<LiveMicrophonePage> (audio, settings);
            addChildComponent (*liveMic);
        }
        liveMic->setVisible (true);
    }
    else if (p != Page::Dashboard)
    {
        studioPage = std::make_unique<StudioPage> (p);
        addAndMakeVisible (*studioPage);
    }
    resized();

    juce::Component* visiblePtr = p == Page::VoiceChanger ? static_cast<juce::Component*> (voiceChanger.get())
                                  : p == Page::AudioEditor ? static_cast<juce::Component*> (audioEditor.get())
                                  : p == Page::VoiceLibrary ? static_cast<juce::Component*> (library.get())
                                  : p == Page::Projects ? static_cast<juce::Component*> (projectsView.get())
                                  : p == Page::Settings ? static_cast<juce::Component*> (settingsView.get())
                                  : p == Page::TextToVoice ? static_cast<juce::Component*> (textToVoice.get())
                                  : p == Page::LiveMicrophone ? static_cast<juce::Component*> (liveMic.get())
                                  : studioPage ? studioPage.get() : static_cast<juce::Component*> (&dashboard);
    auto& visible = *visiblePtr;
    visible.setAlpha (0.0f);
    juce::Desktop::getInstance().getAnimator().animateComponent (&visible, visible.getBounds(), 1.0f, 160, false, 1.0, 1.0);
}

void MainComponent::paint (juce::Graphics& g) { g.fillAll (theme::background); }

void MainComponent::resized()
{
    auto r = getLocalBounds();
    const bool narrow = getWidth() < 1000;
    sidebar.setCollapsed (narrow);
    sidebar.setBounds (r.removeFromLeft (narrow ? SidebarComponent::collapsedWidth : SidebarComponent::expandedWidth));
    topBar.setBounds (r.removeFromTop (TopBarComponent::height));
    dashboard.setBounds (r);
    if (studioPage != nullptr)
        studioPage->setBounds (r);
    if (voiceChanger != nullptr)
        voiceChanger->setBounds (r);
    if (liveMic != nullptr)
        liveMic->setBounds (r);
    if (textToVoice != nullptr)
        textToVoice->setBounds (r);
    if (audioEditor != nullptr)
        audioEditor->setBounds (r);
    if (library != nullptr)
        library->setBounds (r);
    if (projectsView != nullptr)
        projectsView->setBounds (r);
    if (settingsView != nullptr)
        settingsView->setBounds (r);
}

bool MainComponent::keyPressed (const juce::KeyPress& key)
{
    // Ctrl+1 ... Ctrl+8 jump straight to a page.
    if (key.getModifiers().isCommandDown())
    {
        const int n = key.getTextCharacter() - '1';
        if (n >= 0 && n < (int) allPages().size())
        {
            showPage (allPages()[(size_t) n].page);
            return true;
        }
    }
    return false;
}
}
