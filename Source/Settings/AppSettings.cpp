#include "AppSettings.h"

namespace amm
{
namespace
{
constexpr auto kLastPage = "lastPage";
constexpr auto kWindowState = "windowState";
constexpr auto kRecordingsDir = "recordingsDir";
constexpr auto kProjectsRoot = "projectsRoot";
constexpr auto kStartupMode = "startupMode";
constexpr auto kAutosave = "autosaveSeconds";
constexpr auto kMp3Kbps = "mp3Kbps";
constexpr auto kAudioState = "audioDeviceState";
constexpr auto kActiveProjectId = "activeProjectId";
constexpr auto kActiveProjectFolder = "activeProjectFolder";
}

juce::File AppSettings::defaultDirectory()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
               .getChildFile ("AllyCyberDev")
               .getChildFile ("AllyMagicMic");
}

AppSettings::AppSettings (const juce::File& dir)
{
    dir.createDirectory();

    juce::PropertiesFile::Options options;
    options.filenameSuffix = ".props";
    options.osxLibrarySubFolder = "Application Support";
    options.storageFormat = juce::PropertiesFile::storeAsXML;
    options.millisecondsBeforeSaving = 0;  // write-through
    options.processLock = nullptr;

    const auto settingsFile = dir.getChildFile ("settings.props");
    props = std::make_unique<juce::PropertiesFile> (settingsFile, options);
    loaded = props->isValidFile();
}

juce::File AppSettings::file() const { return props->getFile(); }

Page AppSettings::lastPage() const
{
    return pageFromId (props->getValue (kLastPage)).value_or (Page::Dashboard);
}

void AppSettings::setLastPage (Page p) { write (kLastPage, infoFor (p).id); }

juce::String AppSettings::windowState() const { return props->getValue (kWindowState); }
void AppSettings::setWindowState (const juce::String& s) { write (kWindowState, s); }

juce::File AppSettings::recordingsDirectory() const
{
    if (const auto project = activeProjectFolder(); project != juce::File())
        return project;
    const auto saved = props->getValue (kRecordingsDir);
    if (saved.isNotEmpty() && juce::File::isAbsolutePath (saved))
        return juce::File (saved);
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
               .getChildFile ("Ally Magic Mic").getChildFile ("Recordings");
}

void AppSettings::setRecordingsDirectory (const juce::File& f) { write (kRecordingsDir, f.getFullPathName()); }

AppSettings::StartupMode AppSettings::startupMode() const
{
    return props->getValue (kStartupMode) == "dashboard" ? StartupMode::dashboard : StartupMode::lastPage;
}

void AppSettings::setStartupMode (StartupMode m) { write (kStartupMode, m == StartupMode::dashboard ? "dashboard" : "last"); }
Page AppSettings::startupPage() const { return startupMode() == StartupMode::dashboard ? Page::Dashboard : lastPage(); }

int AppSettings::autosaveSeconds() const
{
    const auto text = props->getValue (kAutosave);
    if (text.isEmpty() || ! text.containsOnly ("0123456789"))
        return 10;
    const int v = text.getIntValue();
    for (int c : autosaveChoices)
        if (c == v) return v;
    return 10;
}

void AppSettings::setAutosaveSeconds (int s)
{
    for (int c : autosaveChoices)
        if (c == s) { write (kAutosave, juce::String (s)); return; }
}

int AppSettings::mp3Kbps() const
{
    const auto text = props->getValue (kMp3Kbps);
    if (text.isEmpty() || ! text.containsOnly ("0123456789"))
        return 192;
    const int v = text.getIntValue();
    for (int c : mp3BitrateChoices)
        if (c == v) return v;
    return 192;
}

void AppSettings::setMp3Kbps (int k)
{
    for (int c : mp3BitrateChoices)
        if (c == k) { write (kMp3Kbps, juce::String (k)); return; }
}

juce::String AppSettings::audioDeviceState() const { return props->getValue (kAudioState); }
void AppSettings::setAudioDeviceState (const juce::String& s) { write (kAudioState, s); }

juce::File AppSettings::projectsRoot() const
{
    const auto saved = props->getValue (kProjectsRoot);
    if (saved.isNotEmpty() && juce::File::isAbsolutePath (saved))
        return juce::File (saved);
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
               .getChildFile ("Ally Magic Mic").getChildFile ("Projects");
}

void AppSettings::setProjectsRoot (const juce::File& f) { write (kProjectsRoot, f.getFullPathName()); }

juce::String AppSettings::activeProjectId() const { return props->getValue (kActiveProjectId); }

juce::File AppSettings::activeProjectFolder() const
{
    const auto saved = props->getValue (kActiveProjectFolder);
    if (activeProjectId().isNotEmpty() && saved.isNotEmpty() && juce::File::isAbsolutePath (saved))
        return juce::File (saved);
    return {};
}

void AppSettings::setActiveProject (const juce::String& id, const juce::File& folder)
{
    const bool open = id.isNotEmpty() && folder != juce::File();
    write (kActiveProjectId, open ? id : juce::String());
    write (kActiveProjectFolder, open ? folder.getFullPathName() : juce::String());
}

void AppSettings::write (const juce::String& key, const juce::String& value)
{
    props->setValue (key, value);
    props->saveIfNeeded();
}
}
