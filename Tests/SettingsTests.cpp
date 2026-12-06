#include <juce_gui_basics/juce_gui_basics.h>
#include <set>
#include "UI/SettingsPage.h"
#include "UI/AmmLookAndFeel.h"
#include "Settings/FolderCheck.h"
#include "App/MainComponent.h"

using namespace amm;

struct SettingsTests : public juce::UnitTest
{
    SettingsTests() : juce::UnitTest ("Settings", "AllyMagicMic") {}
    void expectAt (int line, bool c, const juce::String& m = {}) { expect (c, "line " + juce::String (line) + " " + m); }
#define expect(...) expectAt (__LINE__, __VA_ARGS__)

    static void pump (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }
    template <typename Fn>
    static bool waitFor (Fn&& done, int timeoutMs = 15000)
    {
        for (int waited = 0; waited < timeoutMs && ! done(); waited += 20)
            pump (20);
        pump (40);
        return done();
    }
    static int distinctColours (const juce::Image& img)
    {
        std::set<juce::uint32> seen;
        for (int y = 0; y < img.getHeight(); y += 3)
            for (int x = 0; x < img.getWidth(); x += 3)
                seen.insert (img.getPixelAt (x, y).getARGB());
        return (int) seen.size();
    }
    static void save (const juce::Image& img, const juce::String& name)
    {
        const auto dir = juce::SystemStats::getEnvironmentVariable ("AMM_SNAPSHOT_DIR", {});
        if (dir.isEmpty()) return;
        juce::File d (dir);
        d.createDirectory();
        auto out = d.getChildFile (name + ".png").createOutputStream();
        if (out != nullptr) { out->setPosition (0); out->truncate(); juce::PNGImageFormat().writeImageToStream (img, *out); }
    }

    void runTest() override
    {
        AmmLookAndFeel laf;
        juce::LookAndFeel::setDefaultLookAndFeel (&laf);
        const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("amm-settings-" + juce::Uuid().toString());
        root.createDirectory();
        AudioDeviceService audio (false);
        EspeakEngine espeak;

        beginTest ("settings: defaults, persistence, and damaged values fall back");
        {
            const auto dir = root.getChildFile ("a1");
            {
                AppSettings s (dir);
                expect (s.startupMode() == AppSettings::StartupMode::lastPage && s.autosaveSeconds() == 10 && s.audioDeviceState().isEmpty());
                s.setLastPage (Page::AudioEditor);
                expect (s.startupPage() == Page::AudioEditor);
                s.setStartupMode (AppSettings::StartupMode::dashboard);
                expect (s.startupPage() == Page::Dashboard && s.lastPage() == Page::AudioEditor, "the last page is still remembered");
                s.setAutosaveSeconds (30);
                s.setAudioDeviceState ("<DEVICESETUP deviceType=\"ALSA\"/>");
            }
            AppSettings s (dir);
            expect (s.startupMode() == AppSettings::StartupMode::dashboard && s.autosaveSeconds() == 30 && s.audioDeviceState().contains ("ALSA"), "after reopening");
            s.setAutosaveSeconds (0);
            expect (s.autosaveSeconds() == 0, "zero means off, not 'default'");
            s.setAutosaveSeconds (7);
            expect (s.autosaveSeconds() == 0, "a value that is not one of the choices is ignored");
            for (auto bad : { "abc", "-5", "999", "1e3", " " })
            {
                juce::PropertiesFile::Options o;
                o.filenameSuffix = ".props";
                auto f = dir.getChildFile ("settings.props");
                f.replaceWithText ("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<PROPERTIES><VALUE name=\"autosaveSeconds\" val=\"" + juce::String (bad) + "\"/><VALUE name=\"startupMode\" val=\"nonsense\"/></PROPERTIES>");
                AppSettings d (dir);
                expect (d.autosaveSeconds() == 10 && d.startupMode() == AppSettings::StartupMode::lastPage, juce::String ("bad value: ") + bad);
            }
        }

        beginTest ("folder check: usable folders pass, unusable ones are explained and nothing is left behind");
        {
            const auto good = root.getChildFile ("f1/nested/deeper");
            expect (checkWritableFolder (good).isEmpty() && good.isDirectory());
            expect (good.findChildFiles (juce::File::findFilesAndDirectories, false).isEmpty(), "the write probe is removed");
            const auto file = root.getChildFile ("afile.txt"); file.replaceWithText ("x");
            expect (checkWritableFolder (file).contains ("file, not a folder"));
            expect (checkWritableFolder (juce::File()).isNotEmpty());
            expect (checkWritableFolder (juce::File ("/proc/amm-nope/x")).isNotEmpty());
            expect (checkWritableFolder (file.getChildFile ("below")).isNotEmpty(), "a folder below a file");
        }

        beginTest ("audio service: choices and a damaged saved state never crash");
        {
            const auto c = audio.choices();
            expect (! c.open && c.sampleRates.isEmpty() && c.bufferSizes.isEmpty() && audio.stateXml().isEmpty());
            expect (audio.dropouts() == 0 && audio.cpuLoad() >= 0.0);
            const auto plain = AudioDeviceService (true).status().initialised;
            for (auto junk : { "<<<not xml", "<DEVICESETUP deviceType=\"NoSuchDriver\" audioOutputDeviceName=\"nothing\"/>", "<WRONG/>", "   " })
            {
                AudioDeviceService restored (true, junk);
                expect (restored.status().initialised == plain, juce::String ("falls back like a normal start: ") + junk);
            }
        }

        auto makeSettings = [&] (const juce::String& folder)
        {
            auto s = std::make_unique<AppSettings> (root.getChildFile (folder));
            s->setRecordingsDirectory (root.getChildFile ("Recordings"));
            s->setProjectsRoot (root.getChildFile ("Projects"));
            return s;
        };

        beginTest ("page without a sound card: device pickers are disabled and say why; nothing is faked");
        {
            auto settings = makeSettings ("s1");
            Database db; openAppDatabase (db, root.getChildFile ("s1.db"));
            PresetStore presets (db);
            ProjectStore projects (db, settings->projectsRoot());
            SettingsPage page (audio, *settings, presets, projects, espeak);
            page.setSize (1100, 800);
            expect (! page.isDeviceControlEnabled ("rate") && ! page.isDeviceControlEnabled ("buffer"));
            expect (page.deviceNote().contains ("No audio device"), page.deviceNote());
            expect (page.aboutText().contains (Database::sqliteVersion()) && page.aboutText().contains (JUCE_APPLICATION_VERSION_STRING) && page.aboutText().contains ("offline"));
            expect (page.aboutText().contains (espeak.isAvailable() ? espeak.engineName() : "not installed"));
            expect (page.recordingsText().contains (root.getChildFile ("Recordings").getFullPathName()));
            page.setVisible (true);
            pump (600);
            expect (page.cpuText().contains ("no audio device"), page.cpuText());
            auto img = page.createComponentSnapshot (page.getLocalBounds(), true, 1.0f);
            expect (distinctColours (img) > 40);
            save (img, "settings");
            page.setSize (760, 560);
            auto small = page.createComponentSnapshot (page.getLocalBounds(), true, 1.0f);
            expect (distinctColours (small) > 20, "still drawn at the smallest window size (it scrolls)");
            save (small, "settings-small");
        }

        beginTest ("page: changing the audio device is refused while a take is recording; a refused change saves nothing");
        {
            auto settings = makeSettings ("s2");
            Database db; openAppDatabase (db, root.getChildFile ("s2.db"));
            PresetStore presets (db);
            ProjectStore projects (db, settings->projectsRoot());
            SettingsPage page (audio, *settings, presets, projects, espeak);
            page.audioBusyReason = [] { return juce::String ("the Live Microphone is recording a take. Stop the recording first."); };
            DeviceRequest r; r.sampleRate = 48000.0;
            const auto err = page.applyAudioDevice (r);
            expect (err.contains ("recording a take") && page.statusSeverity() == SettingsPage::Severity::problem);
            expect (settings->audioDeviceState().isEmpty(), "nothing was remembered");
            page.audioBusyReason = nullptr;
            const auto err2 = page.applyAudioDevice (r);
            expect (err2.isEmpty() ? settings->audioDeviceState().isEmpty() == audio.stateXml().isEmpty()
                                   : settings->audioDeviceState().isEmpty() && err2.contains ("previous one was kept"), "all or nothing: " + err2);
        }

        beginTest ("page: recordings and projects folders - validated, saved, reset to default");
        {
            auto settings = makeSettings ("s3");
            Database db; openAppDatabase (db, root.getChildFile ("s3.db"));
            PresetStore presets (db);
            ProjectStore projects (db, settings->projectsRoot());
            SettingsPage page (audio, *settings, presets, projects, espeak);
            int notified = 0;
            page.onFoldersChanged = [&] { ++notified; };
            const auto before = settings->recordingsDirectory();
            const auto file = root.getChildFile ("not-a-folder.txt"); file.replaceWithText ("x");
            expect (page.setRecordingsFolder (file).isNotEmpty() && page.setRecordingsFolder (juce::File ("/proc/amm-nope")).isNotEmpty());
            expect (settings->recordingsDirectory() == before && notified == 0 && page.statusSeverity() == SettingsPage::Severity::problem, "a bad folder changes nothing");
            const auto newRec = root.getChildFile ("MyRecordings/deep");
            expect (page.setRecordingsFolder (newRec).isEmpty() && settings->recordingsDirectory() == newRec && newRec.isDirectory() && notified == 1);
            expect (page.recordingsText().contains (newRec.getFullPathName()));
            expect (page.setRecordingsFolder ({}).isEmpty() && settings->recordingsDirectory().getFileName() == "Recordings" && settings->recordingsDirectory().getParentDirectory().getFileName() == "Ally Magic Mic", "default restored");

            juce::String oldId, newId;
            expect (projects.create ("Old project", &oldId).wasOk());
            const auto oldFolder = projects.find (oldId)->folder;
            const auto newRoot = root.getChildFile ("OtherProjects");
            expect (page.setProjectsFolder (newRoot).isEmpty() && settings->projectsRoot() == newRoot);
            expect (projects.create ("New project", &newId).wasOk() && projects.find (newId)->folder.getParentDirectory() == newRoot, "new projects go to the new folder");
            expect (projects.find (oldId)->folder == oldFolder && oldFolder.isDirectory() && projects.list().size() == 2, "existing projects stay where they are");
            expect (page.setProjectsFolder (file).isNotEmpty() && settings->projectsRoot() == newRoot);
            expect (page.setProjectsFolder ({}).isEmpty() && settings->projectsRoot().getFileName() == "Projects");

            settings->setActiveProject (oldId, oldFolder);
            page.refresh();
            expect (! page.recordingsText().contains (oldFolder.getFullPathName()) && settings->recordingsDirectory() == oldFolder, "an open project still wins");
        }

        beginTest ("page: start-up page, recovery copies, voice backup");
        {
            auto settings = makeSettings ("s4");
            Database db; openAppDatabase (db, root.getChildFile ("s4.db"));
            PresetStore presets (db);
            ProjectStore projects (db, settings->projectsRoot());
            SettingsPage page (audio, *settings, presets, projects, espeak);
            int autosaveCalls = 0;
            page.onAutosaveChanged = [&] { ++autosaveCalls; };
            expect (page.startupText().contains ("page I was on") && page.autosaveText().contains ("10"));
            page.setStartupMode (AppSettings::StartupMode::dashboard);
            expect (settings->startupMode() == AppSettings::StartupMode::dashboard && page.startupText().contains ("Dashboard"));
            page.setAutosaveSeconds (0);
            expect (settings->autosaveSeconds() == 0 && autosaveCalls == 1 && page.autosaveText() == "Off");
            expect (page.statusSeverity() == SettingsPage::Severity::warning && page.statusText().contains ("lost"), "switching it off is a warning");
            page.setAutosaveSeconds (60);
            expect (settings->autosaveSeconds() == 60 && autosaveCalls == 2 && page.autosaveText().contains ("60") && page.statusSeverity() == SettingsPage::Severity::good);
            page.setAutosaveSeconds (13);
            expect (settings->autosaveSeconds() == 60, "an invalid choice changes nothing");

            const auto backup = root.getChildFile ("settings-backup.json");
            expect (page.backupVoices (backup).isNotEmpty() && ! backup.exists(), "nothing to back up yet");
            presets.create ("Mine", "", EffectsSettings());
            expect (page.backupVoices (backup).isEmpty() && backup.existsAsFile());
            expect (page.restoreVoices (backup).isEmpty() && presets.userPresetCount() == 2 && page.statusText().contains ("Added 1 voice"));
            expect (page.restoreVoices (root.getChildFile ("missing.json")).isNotEmpty() && presets.userPresetCount() == 2);
        }

        beginTest ("in the app: Ctrl+8, start-up page, recovery interval reaches the editor, off means no recovery copy");
        {
            const auto source = root.getChildFile ("settings-source.wav");
            {
                juce::AudioBuffer<float> b (1, 44100);
                for (int i = 0; i < b.getNumSamples(); ++i) b.setSample (0, i, 0.4f * (float) std::sin (i * 0.05));
                clipio::writeWav (source, b, 44100.0, 24);
            }
            {
                auto settings = makeSettings ("s5");
                settings->setLastPage (Page::AudioEditor);
                settings->setStartupMode (AppSettings::StartupMode::dashboard);
                MainComponent main (*settings, audio);
                main.setSize (1280, 860);
                expect (main.currentPage() == Page::Dashboard, "start on the Dashboard even though the editor was last");
                expect (main.settingsPage() == nullptr);
                expect (main.keyPressed (juce::KeyPress ((int) '8', juce::ModifierKeys::commandModifier, '8')));
                auto* page = main.settingsPage();
                expect (main.currentPage() == Page::Settings && page != nullptr && page->isVisible());
                settings->setAutosaveSeconds (30);
                main.showPage (Page::AudioEditor);
                auto* ed = main.audioEditorPage();
                expect (ed != nullptr && ed->autosaveEnabled() && ed->autosaveInterval() == 30000, "a new editor starts with the saved setting");
                main.showPage (Page::Settings);
                page->setAutosaveSeconds (5);
                expect (ed->autosaveInterval() == 5000 && ed->autosaveEnabled(), "changing it reaches an editor that already exists");
                page->setAutosaveSeconds (0);
                expect (! ed->autosaveEnabled());
                ed->openFile (source);
                ed->applyGain (-6.0f);
                pump (1200);
                expect (! main.recoveryStore().pending().has_value(), "with recovery copies off, none is written");
                page->setAutosaveSeconds (5);
                ed->setAutosaveInterval (0);
                expect (waitFor ([&] { return main.recoveryStore().pending().has_value(); }), "switching it back on writes one");
                main.showPage (Page::Settings);
                pump (400);
                save (main.createComponentSnapshot (main.getLocalBounds(), true, 1.0f), "window-settings");
                ed->saveToRecordings();
                waitFor ([&] { return ! main.recoveryStore().pending().has_value(); });
            }
            {
                auto settings = makeSettings ("s5");
                settings->setStartupMode (AppSettings::StartupMode::lastPage);
                settings->setLastPage (Page::VoiceLibrary);
                MainComponent main (*settings, audio);
                expect (main.currentPage() == Page::VoiceLibrary, "start where you were");
            }
        }

        beginTest ("in the app: the audio device is protected while recording; folder changes refresh My Projects");
        {
            auto settings = makeSettings ("s6");
            MainComponent main (*settings, audio);
            main.setSize (1280, 860);
            main.showPage (Page::Projects);
            main.showPage (Page::Settings);
            auto* page = main.settingsPage();
            DeviceRequest r; r.sampleRate = 44100.0;
            expect (page->audioBusyReason && page->audioBusyReason().isEmpty(), "nothing is recording");
            main.showPage (Page::LiveMicrophone);
            expect (main.liveMicrophonePage() != nullptr && page->audioBusyReason().isEmpty(), "the page exists but the microphone is off");
            const auto other = root.getChildFile ("Elsewhere");
            main.showPage (Page::Settings);
            expect (page->setProjectsFolder (other).isEmpty() && main.projectStore().projectsRoot() == other, "the store follows the setting");
            juce::String id;
            expect (main.projectStore().create ("In the new place", &id).wasOk() && main.projectStore().find (id)->folder.getParentDirectory() == other);
        }

        juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
        root.deleteRecursively();
    }
};
static SettingsTests settingsTests;
