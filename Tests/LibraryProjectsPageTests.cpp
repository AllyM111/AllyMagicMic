#include <juce_gui_basics/juce_gui_basics.h>
#include <set>
#include "UI/VoiceLibraryPage.h"
#include "UI/ProjectsPage.h"
#include "UI/AmmLookAndFeel.h"
#include "App/MainComponent.h"

using namespace amm;

struct LibraryProjectsPageTests : public juce::UnitTest
{
    LibraryProjectsPageTests() : juce::UnitTest ("Voice Library and Projects pages", "AllyMagicMic") {}

    void expectAt (int line, bool c, const juce::String& m = {}) { expect (c, "line " + juce::String (line) + " " + m); }
#define expect(...) expectAt (__LINE__, __VA_ARGS__)

    static void pump (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }
    template <typename Fn>
    static bool waitFor (Fn&& done, int timeoutMs = 30000)
    {
        for (int waited = 0; waited < timeoutMs && ! done(); waited += 20)
            pump (20);
        pump (40);
        return done();
    }
    static juce::AudioBuffer<float> tone (double seconds, double rate = 44100.0, double hz = 220.0, float amp = 0.4f)
    {
        const int n = (int) (seconds * rate);
        juce::AudioBuffer<float> b (1, n);
        for (int i = 0; i < n; ++i)
            b.setSample (0, i, amp * (float) std::sin (2.0 * juce::MathConstants<double>::pi * hz * i / rate));
        return b;
    }
    static int distinctColours (const juce::Image& img, juce::Rectangle<int> region)
    {
        std::set<juce::uint32> seen;
        region = region.getIntersection (img.getBounds());
        for (int y = region.getY(); y < region.getBottom(); y += 3)
            for (int x = region.getX(); x < region.getRight(); x += 3)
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
        const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("amm-page-libproj-" + juce::Uuid().toString());
        const auto recDir = root.getChildFile ("Recordings");
        recDir.createDirectory();
        AudioDeviceService audio (false);
        EspeakEngine espeak;

        auto makeSettings = [&] (const juce::String& folder)
        {
            auto s = std::make_unique<AppSettings> (root.getChildFile (folder));
            s->setRecordingsDirectory (recDir);
            s->setProjectsRoot (root.getChildFile ("Projects"));
            return s;
        };

        // =================================================================================================== library
        beginTest ("library: lists every built-in voice, nothing selected, actions disabled and explained");
        {
            auto settings = makeSettings ("s1");
            Database db; openAppDatabase (db, root.getChildFile ("lib1.db"));
            PresetStore store (db);
            VoiceLibraryPage page (audio, *settings, store, espeak);
            page.setSize (1100, 760);
            expect (page.totalCount() == (int) presets::all().size() && page.visibleIds().size() == (int) presets::all().size());
            expect (page.selectedId().isEmpty());
            for (auto n : { "favourite", "useChanger", "useLive", "duplicate", "rename", "describe", "delete", "preview", "saveChain", "export" })
                expect (! page.isButtonEnabled (n), n);
            expect (page.isButtonEnabled ("import") && page.isButtonEnabled ("chooseSource"));
            expect (page.duplicateSelected().isNotEmpty() && page.renameSelected ("x").isNotEmpty() && page.deleteSelected().isNotEmpty() && page.preview().isNotEmpty());
            expect (page.statusSeverity() == VoiceLibraryPage::Severity::problem);
            auto img = page.createComponentSnapshot (page.getLocalBounds(), true, 1.0f);
            expect (distinctColours (img, page.getLocalBounds()) > 40);
            save (img, "voice-library-empty");
        }

        beginTest ("library: search and filters narrow the list; a voice that no longer matches is deselected");
        {
            auto settings = makeSettings ("s2");
            Database db; openAppDatabase (db, root.getChildFile ("lib2.db"));
            PresetStore store (db);
            VoiceLibraryPage page (audio, *settings, store, espeak);
            page.setSize (1100, 760);
            const auto first = presets::all().front();
            page.select (first.id);
            expect (page.selectedId() == first.id && page.selected()->builtIn);
            page.setSearch ("  " + first.name.toUpperCase() + " ");
            expect (page.visibleIds().contains (first.id) && page.visibleIds().size() >= 1 && page.visibleIds().size() < (int) presets::all().size());
            page.setSearch ("zzzz-no-such-voice");
            expect (page.visibleIds().isEmpty());
            page.setSearch ({});
            expect (page.visibleIds().size() == (int) presets::all().size());
            page.setFilter (VoiceLibraryPage::Filter::favourites);
            expect (page.visibleIds().isEmpty(), "no favourites yet");
            page.setFilter (VoiceLibraryPage::Filter::all);
            expect (page.toggleFavourite (first.id).isEmpty() && store.find (first.id)->favourite);
            page.setFilter (VoiceLibraryPage::Filter::favourites);
            expect (page.visibleIds() == juce::StringArray (first.id));
            page.setFilter (VoiceLibraryPage::Filter::mine);
            expect (page.visibleIds().isEmpty(), "no voices of your own yet");
            page.setFilter (VoiceLibraryPage::Filter::all);
            expect (page.toggleFavourite (first.id).isEmpty() && ! store.find (first.id)->favourite);
            expect (page.toggleFavourite ("no-such-id").isNotEmpty());
        }

        beginTest ("library: duplicate a built-in, rename, describe, favourite, delete; built-ins are protected");
        {
            auto settings = makeSettings ("s3");
            Database db; openAppDatabase (db, root.getChildFile ("lib3.db"));
            PresetStore store (db);
            VoiceLibraryPage page (audio, *settings, store, espeak);
            page.setSize (1100, 760);
            const auto builtIn = presets::all().front();
            page.select (builtIn.id);
            expect (page.isButtonEnabled ("duplicate") && ! page.isButtonEnabled ("rename") && ! page.isButtonEnabled ("describe") && ! page.isButtonEnabled ("delete"));
            expect (page.renameSelected ("Mine").isNotEmpty() && page.describeSelected ("x").isNotEmpty() && page.deleteSelected().isNotEmpty(), "built-ins refuse");
            expect (store.find (builtIn.id).has_value() && page.totalCount() == (int) presets::all().size());
            expect (page.duplicateSelected().isEmpty());
            expect (page.totalCount() == (int) presets::all().size() + 1 && page.selected().has_value() && ! page.selected()->builtIn && page.selected()->fx == builtIn.toEffects());
            expect (page.isButtonEnabled ("rename") && page.isButtonEnabled ("describe") && page.isButtonEnabled ("delete"));
            expect (page.renameSelected ("   ").isNotEmpty() && page.renameSelected (builtIn.name).isNotEmpty(), "empty and clashing names are refused");
            expect (page.renameSelected ("My narrator").isEmpty() && page.selected()->name == "My narrator");
            expect (page.describeSelected ("Warm and calm").isEmpty() && page.detailText().isNotEmpty() && page.selected()->description == "Warm and calm");
            expect (page.toggleFavourite (page.selectedId()).isEmpty() && page.selected()->favourite);
            page.setFilter (VoiceLibraryPage::Filter::mine);
            expect (page.visibleIds().size() == 1);
            const auto id = page.selectedId();
            expect (page.deleteSelected().isEmpty() && page.selectedId().isEmpty() && ! store.find (id).has_value());
            expect (page.visibleIds().isEmpty() && page.statusSeverity() == VoiceLibraryPage::Severity::good);
        }

        beginTest ("library: backup and restore through the page");
        {
            auto settings = makeSettings ("s4");
            Database db; openAppDatabase (db, root.getChildFile ("lib4.db"));
            PresetStore store (db);
            VoiceLibraryPage page (audio, *settings, store, espeak);
            page.setSize (1100, 760);
            expect (! page.isButtonEnabled ("export") && page.exportBackup (root.getChildFile ("b.json")).isNotEmpty() && ! root.getChildFile ("b.json").exists());
            page.select (presets::all().front().id);
            page.duplicateSelected();
            expect (page.isButtonEnabled ("export"));
            const auto backup = root.getChildFile ("backup-page.json");
            expect (page.exportBackup (backup).isEmpty() && backup.existsAsFile());
            expect (page.importBackup (backup).isEmpty() && page.totalCount() == (int) presets::all().size() + 2, "restoring adds, never replaces");
            expect (page.importBackup (root.getChildFile ("nope.json")).isNotEmpty() && page.statusSeverity() == VoiceLibraryPage::Severity::problem);
            const auto junk = root.getChildFile ("junk-backup.json");
            junk.replaceWithText ("this is not json");
            expect (page.importBackup (junk).isNotEmpty() && page.totalCount() == (int) presets::all().size() + 2);
        }

        beginTest ("library: preview with a chosen file plays the processed audio; stop and hide stop it; silence is reported");
        {
            auto settings = makeSettings ("s5");
            Database db; openAppDatabase (db, root.getChildFile ("lib5.db"));
            PresetStore store (db);
            EspeakEngine none (juce::File ("/nonexistent/espeak-ng"));
            VoiceLibraryPage page (audio, *settings, store, none);
            page.setSize (1100, 760);
            expect (! none.isAvailable());
            page.select (presets::all().front().id);
            expect (! page.isButtonEnabled ("preview") && page.preview().isNotEmpty(), "no offline voice and no file: nothing to preview with");
            expect (page.previewSourceText().contains ("No offline voice"));
            const auto file = root.getChildFile ("preview-source.wav");
            clipio::writeWav (file, tone (2.0), 44100.0, 24);
            expect (page.setPreviewFile (file).isEmpty() && page.previewSourceText().contains ("preview-source.wav"));
            expect (page.setPreviewFile (root.getChildFile ("missing.wav")).isNotEmpty() && page.previewSourceText().contains ("preview-source.wav"), "a bad file keeps the old source");
            expect (page.isButtonEnabled ("preview"));
            expect (page.preview().isEmpty() && page.isPreviewing());
            expect (waitFor ([&] { return page.player().length() > 0.0; }), "the processed clip reaches the player");
            expect (page.player().length() >= 1.9 && ! page.lastPreviewWasSilent() && page.lastPreviewPeak() > 0.01f, "length " + juce::String (page.player().length()));
            expect (page.statusSeverity() == VoiceLibraryPage::Severity::good);
            page.stopPreview();
            expect (! page.player().isPlaying());
            // a second preview replaces a running one without a crash or a stale result
            page.preview();
            page.select (presets::all()[1].id);
            page.preview();
            expect (waitFor ([&] { return page.player().length() > 0.0; }));
            page.setVisible (true);
            page.setVisible (false);
            expect (! page.isPreviewing() && ! page.player().isPlaying(), "leaving the page stops the preview");
            page.setVisible (true);
            expect (page.setPreviewFile ({}).isEmpty() && page.previewSourceText().contains ("No offline voice"));
            expect (! page.isButtonEnabled ("preview"));
        }

        if (espeak.isAvailable())
        {
            beginTest ("library: preview with the offline spoken sentence (eSpeak NG is installed here)");
            auto settings = makeSettings ("s6");
            Database db; openAppDatabase (db, root.getChildFile ("lib6.db"));
            PresetStore store (db);
            VoiceLibraryPage page (audio, *settings, store, espeak);
            page.setSize (1100, 760);
            page.select (presets::all().front().id);
            expect (page.isButtonEnabled ("preview") && page.previewSourceText().contains ("eSpeak"));
            expect (page.preview().isEmpty());
            expect (waitFor ([&] { return page.player().length() > 0.0 || page.statusSeverity() == VoiceLibraryPage::Severity::problem; }, 60000));
            expect (page.player().length() > 0.5 && page.lastPreviewPeak() > 0.01f && ! page.lastPreviewWasSilent(), page.statusText());
            page.stopPreview();
        }
        else
            logMessage ("eSpeak NG is not installed on this machine: the spoken-sentence preview was not tested.");

        // ============================================================================================== integration
        beginTest ("library in the app: save the Voice Changer's chain, send voices to the Voice Changer and to the Live Microphone");
        {
            auto settings = makeSettings ("s7");
            MainComponent main (*settings, audio);
            main.setSize (1280, 860);
            expect (main.storageError().isEmpty() && main.voiceLibraryPage() == nullptr);
            expect (main.keyPressed (juce::KeyPress ((int) '6', juce::ModifierKeys::commandModifier, '6')));
            auto* lib = main.voiceLibraryPage();
            expect (main.currentPage() == Page::VoiceLibrary && lib != nullptr && lib->isVisible());
            if (lib != nullptr)
            {
                expect (main.voiceChangerPage() == nullptr);
                expect (lib->saveCurrentChainAs ("Plain").isEmpty() && lib->selected()->fx == EffectsSettings(), "the untouched chain is saved as it is");
                expect (main.voiceChangerPage() != nullptr, "asking for the current chain creates the Voice Changer in the background");
                auto& vc = *main.voiceChangerPage();
                expect (! vc.isVisible());
                vc.setEffectEnabled (EffectId::reverb, true);
                vc.setEffectParam (EffectId::reverb, fxp::revSize, 0.9f);
                vc.setEffectEnabled (EffectId::noiseReduction, true);
                vc.setEffectEnabled (EffectId::eq, true);
                const auto chain = vc.effects();
                expect (lib->isButtonEnabled ("saveChain"));
                expect (lib->saveCurrentChainAs ("Cathedral").isEmpty() && lib->selected().has_value() && lib->selected()->name == "Cathedral" && lib->selected()->fx == chain);
                expect (lib->saveCurrentChainAs ("cathedral").isNotEmpty() && lib->saveCurrentChainAs ("").isNotEmpty(), "clashing and empty names are refused");
                expect (main.presetStore().userPresetCount() == 2);

                vc.resetChain();
                expect (! (vc.effects() == chain));
                expect (lib->useInVoiceChanger().isEmpty());
                expect (main.currentPage() == Page::VoiceChanger && vc.isVisible() && vc.effects() == chain, "the library voice is now the Voice Changer's chain");
                expect (juce::approximatelyEqual (vc.intensity(), 1.0f));
                vc.setEffectParam (EffectId::reverb, fxp::revSize, 0.2f);
                expect (! (vc.effects() == chain), "and it can be edited from there");

                main.showPage (Page::VoiceLibrary);
                expect (lib->selectedId().isNotEmpty() && lib->selected()->name == "Cathedral", "the selection is kept when returning");
                expect (main.liveMicrophonePage() == nullptr);
                expect (lib->useInLiveMicrophone().isEmpty() && main.currentPage() == Page::LiveMicrophone);
                auto* live = main.liveMicrophonePage();
                expect (live != nullptr);
                if (live != nullptr)
                {
                    auto expected = chain;
                    expected.setEnabled (EffectId::noiseReduction, false);
                    expect (live->effects() == expected, "same voice, with the offline-only noise reduction switched off");
                }
                lib->onUseInVoiceChanger = nullptr;
                expect (lib->useInVoiceChanger().isNotEmpty());
            }
            main.showPage (Page::VoiceLibrary);
            lib->setFilter (VoiceLibraryPage::Filter::all);
            lib->select (presets::all()[2].id);
            lib->toggleFavourite (presets::all()[2].id);
            pump (300);
            save (main.createComponentSnapshot (main.getLocalBounds(), true, 1.0f), "window-voice-library");
        }

        beginTest ("library: voices and favourites survive closing and reopening the application");
        {
            juce::String id;
            {
                auto settings = makeSettings ("s8");
                MainComponent main (*settings, audio);
                main.showPage (Page::VoiceLibrary);
                auto* lib = main.voiceLibraryPage();
                lib->select (presets::all().front().id);
                lib->duplicateSelected();
                id = lib->selectedId();
                lib->renameSelected ("Kept across restarts");
                lib->toggleFavourite (id);
            }
            auto settings = makeSettings ("s8");
            MainComponent main (*settings, audio);
            main.showPage (Page::VoiceLibrary);
            auto* lib = main.voiceLibraryPage();
            lib->select (id);
            expect (lib->selected().has_value() && lib->selected()->name == "Kept across restarts" && lib->selected()->favourite);
        }

        // =================================================================================================== projects
        beginTest ("projects: create, rules for names, open makes the project the place everything saves");
        {
            auto settings = makeSettings ("s9");
            Database db; openAppDatabase (db, root.getChildFile ("pr1.db"));
            ProjectStore store (db, root.getChildFile ("Projects"));
            RecoveryStore rec (root.getChildFile ("rec9"));
            ProjectsPage page (*settings, store, rec);
            page.setSize (1100, 760);
            int changed = 0;
            page.onActiveProjectChanged = [&] { ++changed; };
            for (auto n : { "open", "close", "rename", "trash", "restore", "deletePermanently", "saveNotes", "editor", "removeItem", "import", "folder", "recover", "discard" })
                expect (! page.isButtonEnabled (n), n);
            expect (page.isButtonEnabled ("new"));
            expect (page.visibleIds().isEmpty());
            auto img = page.createComponentSnapshot (page.getLocalBounds(), true, 1.0f);
            expect (distinctColours (img, page.getLocalBounds()) > 30);
            save (img, "projects-empty");
            expect (page.createProject ("").isNotEmpty() && page.createProject ("!!!").isNotEmpty() && page.createProject (juce::String::repeatedString ("x", 81)).isNotEmpty());
            expect (page.statusSeverity() == ProjectsPage::Severity::problem && page.visibleIds().isEmpty());
            expect (page.createProject ("  Podcast ep 1 ").isEmpty());
            expect (page.visibleIds().size() == 1 && page.selected()->name == "Podcast ep 1" && page.selected()->folder.isDirectory());
            expect (page.createProject ("podcast EP 1").isNotEmpty(), "names are unique");
            expect (page.isButtonEnabled ("open") && ! page.isButtonEnabled ("close"));
            expect (settings->recordingsDirectory() == recDir, "nothing is open yet");
            expect (page.openSelected().isEmpty() && changed == 1);
            expect (settings->activeProjectId() == page.selectedId() && settings->recordingsDirectory() == page.selected()->folder, "saves now go to the project folder");
            expect (! page.isButtonEnabled ("open") && page.isButtonEnabled ("close"), "already open");
            expect (page.createProject ("Second").isEmpty() && page.openSelected().isEmpty() && changed == 2);
            expect (settings->recordingsDirectory() == page.selected()->folder);
            expect (page.closeActive().isEmpty() && changed == 3 && settings->recordingsDirectory() == recDir && settings->activeProjectId().isEmpty());
            expect (page.closeActive().isNotEmpty(), "closing twice is an error message, not a crash");
            expect (page.visibleIds().size() == 2);
        }

        beginTest ("projects: notes, rename, trash closes an open project, restore, permanent delete");
        {
            auto settings = makeSettings ("s10");
            Database db; openAppDatabase (db, root.getChildFile ("pr2.db"));
            ProjectStore store (db, root.getChildFile ("Projects"));
            RecoveryStore rec (root.getChildFile ("rec10"));
            ProjectsPage page (*settings, store, rec);
            page.setSize (1100, 760);
            int changed = 0;
            page.onActiveProjectChanged = [&] { ++changed; };
            page.createProject ("Audiobook");
            const auto id = page.selectedId();
            expect (page.saveNotes ("Chapter 1 to 4").isEmpty() && page.notesText() == "Chapter 1 to 4" && store.find (id)->notes == "Chapter 1 to 4");
            expect (page.saveNotes (juce::String::repeatedString ("n", 2001)).isNotEmpty() && store.find (id)->notes == "Chapter 1 to 4");
            expect (page.renameSelected ("Audiobook v2").isEmpty() && page.selected()->name == "Audiobook v2" && page.selected()->folder.getFileName().contains ("Audiobook"), "the folder keeps its name");
            page.openSelected();
            const auto folder = page.selected()->folder;
            folder.getChildFile ("take.wav").replaceWithText ("x");
            changed = 0;
            expect (page.trashSelected().isEmpty() && changed == 1, "trashing the open project closes it");
            expect (settings->activeProjectId().isEmpty() && settings->recordingsDirectory() == recDir && page.visibleIds().isEmpty() && folder.getChildFile ("take.wav").existsAsFile(), "files are untouched");
            expect (page.openSelected().isNotEmpty());
            page.showTrash (true);
            expect (page.isTrashView() && page.visibleIds() == juce::StringArray (id));
            page.select (id);
            expect (page.isButtonEnabled ("restore") && page.isButtonEnabled ("deletePermanently") && ! page.isButtonEnabled ("open") && ! page.isButtonEnabled ("new"));
            expect (page.restoreSelected().isEmpty() && page.visibleIds().isEmpty());
            page.showTrash (false);
            expect (page.visibleIds() == juce::StringArray (id));
            page.select (id);
            page.trashSelected();
            page.showTrash (true);
            page.select (id);
            const auto err = page.deleteSelectedPermanently();
            logMessage ("permanent delete on this machine: " + (err.isEmpty() ? juce::String ("folder moved to the recycle bin") : err));
            expect (err.isEmpty() ? (! store.find (id).has_value() && ! folder.exists()) : (store.find (id).has_value() && folder.isDirectory()), "all or nothing");
        }

        beginTest ("projects: files in a project: add, list, remove, open in the editor");
        {
            auto settings = makeSettings ("s11");
            MainComponent main (*settings, audio);
            main.setSize (1280, 860);
            expect (main.keyPressed (juce::KeyPress ((int) '7', juce::ModifierKeys::commandModifier, '7')));
            auto* page = main.projectsPage();
            expect (main.currentPage() == Page::Projects && page != nullptr && page->isVisible());
            if (page == nullptr) return;
            page->createProject ("Session");
            page->openSelected();
            const auto folder = page->selected()->folder;
            const auto source = root.getChildFile ("source-for-project.wav");
            clipio::writeWav (source, tone (1.0), 44100.0, 24);
            expect (page->importAudio (source).isEmpty() && page->itemCount() == 1 && source.existsAsFile());
            expect (page->importAudio (source).isEmpty() && page->itemCount() == 2, "no overwrite");
            const auto text = root.getChildFile ("notes.txt"); text.replaceWithText ("x");
            expect (page->importAudio (text).isNotEmpty() && page->itemCount() == 2);
            expect (! page->isButtonEnabled ("editor") && ! page->isButtonEnabled ("removeItem"));
            page->selectItem (0);
            expect (page->isButtonEnabled ("editor") && page->isButtonEnabled ("removeItem"));
            expect (main.audioEditorPage() == nullptr);
            expect (page->openSelectedItemInEditor().isEmpty());
            auto* ed = main.audioEditorPage();
            expect (ed != nullptr && main.currentPage() == Page::AudioEditor && ed->hasClip() && std::abs (ed->clip().seconds() - 1.0) < 0.01);
            // the editor now saves into the project folder
            expect (ed->applyGain (-6.0f).isEmpty());
            juce::File saved;
            expect (ed->saveToRecordings (&saved).wasOk() && saved.getParentDirectory() == folder, saved.getFullPathName());
            main.showPage (Page::Projects);
            pump (50);
            expect (page->itemCount() == 3, "the saved file shows up in the project: " + juce::String (page->itemCount()));
            // unsaved edits in the editor are protected
            ed->applyGain (-3.0f);
            expect (ed->hasUnsavedWork());
            page->selectItem (0);
            expect (page->openSelectedItemInEditor().contains ("unsaved") && ed->hasUnsavedWork(), "a click cannot throw edits away");
            const auto before = page->itemCount();
            page->selectItem (0);
            const auto rr = page->removeSelectedItem();
            expect (rr.isEmpty() ? page->itemCount() == before - 1 : page->itemCount() == before, "removed, or untouched when the recycle bin is unavailable");
            main.setSize (1280, 860);
            pump (200);
            save (main.createComponentSnapshot (main.getLocalBounds(), true, 1.0f), "window-projects");
        }

        beginTest ("projects: the open project is remembered; a missing or trashed one is closed at start-up; the top bar shows it");
        {
            juce::String id;
            {
                auto settings = makeSettings ("s12");
                MainComponent main (*settings, audio);
                main.showPage (Page::Projects);
                main.projectsPage()->createProject ("Remembered");
                id = main.projectsPage()->selectedId();
                main.projectsPage()->openSelected();
            }
            {
                auto settings = makeSettings ("s12");
                MainComponent main (*settings, audio);
                expect (settings->activeProjectId() == id && settings->recordingsDirectory() == main.projectStore().find (id)->folder, "still open after a restart");
            }
            {
                auto settings = makeSettings ("s12");
                { MainComponent main (*settings, audio); main.projectStore().moveToTrash (id); }
                MainComponent main (*settings, audio);
                expect (settings->activeProjectId().isEmpty() && settings->recordingsDirectory() == recDir, "a trashed project is not kept open");
            }
            {
                auto settings = makeSettings ("s12");
                settings->setActiveProject ("ghost-id", root.getChildFile ("nowhere"));
                MainComponent main (*settings, audio);
                expect (settings->activeProjectId().isEmpty(), "an unknown project is closed");
            }
        }

        beginTest ("recovery: unsaved edits are written in the background, cleared by a save, and offered again after an abrupt exit");
        {
            const auto source = root.getChildFile ("recovery-source.wav");
            clipio::writeWav (source, tone (2.0), 44100.0, 24);
            juce::AudioBuffer<float> editedCopy;
            {
                auto settings = makeSettings ("s13");
                MainComponent main (*settings, audio);
                main.showPage (Page::AudioEditor);
                auto* ed = main.audioEditorPage();
                ed->setAutosaveInterval (0);
                ed->openFile (source);
                pump (300);
                expect (! main.recoveryStore().pending().has_value(), "an untouched file creates no recovery copy");
                ed->applyGain (-6.0f);
                expect (waitFor ([&] { return main.recoveryStore().pending().has_value(); }, 10000), "a recovery copy appears");
                expect (main.recoveryStore().pending()->name == ed->clip().name());
                juce::File saved;
                expect (ed->saveToRecordings (&saved).wasOk());
                expect (waitFor ([&] { return ! main.recoveryStore().pending().has_value(); }, 10000), "saving clears the copy");
                ed->applyGain (-3.0f);
                ed->reverseSelection();
                expect (waitFor ([&] { return main.recoveryStore().pending().has_value(); }, 10000));
                expect (waitFor ([&] { return ! ed->isAutosaving(); }, 10000));
                editedCopy = ed->clip().copy ({ 0, ed->clip().numSamples() });
                // the application ends here without saving (as in a crash or power loss)
            }
            auto settings = makeSettings ("s13");
            MainComponent main (*settings, audio);
            main.showPage (Page::Projects);
            auto* page = main.projectsPage();
            expect (page->recoveryOffered() && page->isButtonEnabled ("recover") && page->isButtonEnabled ("discard"));
            save (page->createComponentSnapshot (page->getLocalBounds().withSize (1100, 760), true, 1.0f), "projects-recovery");
            expect (page->restoreSession().isEmpty());
            auto* ed = main.audioEditorPage();
            expect (main.currentPage() == Page::AudioEditor && ed != nullptr && ed->hasClip() && ed->hasUnsavedWork());
            if (ed != nullptr && ed->hasClip())
            {
                expect (ed->clip().numSamples() == editedCopy.getNumSamples());
                float worst = 0.0f;
                const auto n = juce::jmin ((int) ed->clip().numSamples(), editedCopy.getNumSamples());
                const auto audioNow = ed->clip().audio();
                for (int i = 0; i < n; ++i) worst = juce::jmax (worst, std::abs (audioNow->getSample (0, i) - editedCopy.getSample (0, i)));
                expect (worst < 2.0e-4f, "the recovered audio matches the edited audio (16-bit): " + juce::String (worst));
                expect (ed->statusSeverity() == AudioEditorPage::Severity::warning);
                expect (main.recoveryStore().pending().has_value(), "the copy stays until the work is saved");
                juce::File saved;
                expect (ed->saveToRecordings (&saved).wasOk() && ! ed->hasUnsavedWork());
                expect (waitFor ([&] { return ! main.recoveryStore().pending().has_value(); }, 10000), "saving the recovered session clears it");
            }
        }

        beginTest ("recovery: discarding, and the guard against replacing unsaved work");
        {
            auto settings = makeSettings ("s14");
            MainComponent main (*settings, audio);
            main.showPage (Page::Projects);
            auto* page = main.projectsPage();
            expect (page->restoreSession().isNotEmpty() && page->discardSession().isNotEmpty() && ! page->recoveryOffered(), "nothing to recover");
            juce::AudioBuffer<float> b = tone (1.0);
            expect (main.recoveryStore().save (b, 44100.0, "Offered", "").isEmpty());
            page->refresh();
            expect (page->recoveryOffered());
            expect (main.audioEditorPage() == nullptr);
            main.showPage (Page::AudioEditor);
            main.showPage (Page::Projects);
            auto& ed = *main.audioEditorPage();
            ed.openClip (tone (1.0), 44100.0, "Working");
            ed.setAutosaveInterval (0);
            ed.applyGain (-6.0f);
            pump (400);
            expect (main.recoveryStore().pending().has_value() && main.recoveryStore().pending()->name == "Offered", "an older recovered session is never overwritten by autosave");
            expect (ed.statusSeverity() == AudioEditorPage::Severity::warning && ed.statusText().contains ("paused"));
            expect (page->restoreSession().contains ("unsaved") && ed.clip().name() == "Working", "unsaved edits are not replaced");
            expect (page->discardSession().isEmpty() && ! page->recoveryOffered() && ! main.recoveryStore().pending().has_value());
        }

        beginTest ("storage failure: the pages say so instead of pretending to work");
        {
            auto settings = makeSettings ("s15");
            settings->file().getParentDirectory().getChildFile ("ally-magic-mic.db").createDirectory();    // a folder where the database should be
            MainComponent main (*settings, audio);
            main.setSize (1280, 860);
            expect (main.storageError().isNotEmpty(), main.storageError());
            main.showPage (Page::VoiceLibrary);
            main.showPage (Page::Projects);
            auto* lib = main.voiceLibraryPage();
            auto* pr = main.projectsPage();
            expect (lib != nullptr && pr != nullptr);
            if (lib != nullptr && pr != nullptr)
            {
                expect (lib->statusSeverity() == VoiceLibraryPage::Severity::problem && lib->statusText().contains ("unavailable"));
                expect (pr->statusSeverity() == ProjectsPage::Severity::problem && pr->statusText().contains ("unavailable"));
                expect (pr->createProject ("Anything").isNotEmpty() && pr->visibleIds().isEmpty());
                expect (lib->totalCount() == (int) presets::all().size(), "the built-in voices still work");
                expect (lib->saveCurrentChainAs ("x").isNotEmpty() && lib->toggleFavourite (presets::all().front().id).isNotEmpty());
            }
        }

        juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
        root.deleteRecursively();
    }
};
static LibraryProjectsPageTests libraryProjectsPageTests;
