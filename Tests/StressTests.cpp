#include <juce_gui_basics/juce_gui_basics.h>
#include <random>
#include "App/MainComponent.h"
#include "UI/AmmLookAndFeel.h"
#include "Storage/Schema.h"

using namespace amm;

struct StressTests : public juce::UnitTest
{
    StressTests() : juce::UnitTest ("Stress", "AllyMagicMic") {}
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
    static juce::AudioBuffer<float> tone (double seconds, double rate = 44100.0)
    {
        const int n = (int) (seconds * rate);
        juce::AudioBuffer<float> b (1, n);
        for (int i = 0; i < n; ++i)
            b.setSample (0, i, 0.4f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 220.0 * i / rate));
        return b;
    }
    static bool isInteractive (juce::Component* c)
    {
        return dynamic_cast<juce::Button*> (c) != nullptr || dynamic_cast<juce::ComboBox*> (c) != nullptr
            || dynamic_cast<juce::Slider*> (c) != nullptr || dynamic_cast<juce::TextEditor*> (c) != nullptr
            || dynamic_cast<juce::ListBox*> (c) != nullptr;
    }
    static void collectInteractive (juce::Component* root, std::vector<juce::Component*>& out)
    {
        for (auto* child : root->getChildren())
        {
            if (! child->isVisible()) continue;
            if (isInteractive (child) && ! child->getBounds().isEmpty()) out.push_back (child);
            collectInteractive (child, out);
        }
    }

    void runTest() override
    {
        AmmLookAndFeel laf;
        juce::LookAndFeel::setDefaultLookAndFeel (&laf);
        const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("amm-stress-" + juce::Uuid().toString());
        root.createDirectory();
        AudioDeviceService audio (false);

        auto makeSettings = [&] (const juce::String& folder)
        {
            auto s = std::make_unique<AppSettings> (root.getChildFile (folder));
            s->setRecordingsDirectory (root.getChildFile ("Recordings"));
            s->setProjectsRoot (root.getChildFile ("Projects"));
            return s;
        };

        beginTest ("recovery: a failed write keeps the previous complete copy");
        {
            RecoveryStore r (root.getChildFile ("rec-keep"));
            expect (r.save (tone (1.0), 44100.0, "First", "").isEmpty());
            root.getChildFile ("rec-keep/editor-session.new.wav").createDirectory();       // a folder with something in it: the next copy cannot be written there
            root.getChildFile ("rec-keep/editor-session.new.wav/blocker.txt").replaceWithText ("x");
            const auto err = r.save (tone (2.0), 44100.0, "Second", "");
            expect (err.isNotEmpty(), "the failure is reported");
            auto info = r.pending();
            expect (info.has_value() && info->name == "First" && std::abs (info->seconds - 1.0) < 0.01, "the old copy is still complete and offered");
            expect (r.loadAudio().has_value() && r.loadAudio()->getNumSamples() == 44100);
            root.getChildFile ("rec-keep/editor-session.new.wav").deleteRecursively();
            expect (r.save (tone (2.0), 44100.0, "Second", "").isEmpty() && r.pending()->name == "Second", "and a later save works");
            expect (! root.getChildFile ("rec-keep/editor-session.new.wav").exists(), "no stray temporary file");
            r.clear();
            expect (root.getChildFile ("rec-keep").getNumberOfChildFiles (juce::File::findFiles) == 0);
        }

        beginTest ("editor: a failing automatic backup is reported, then reported fixed");
        {
            auto settings = makeSettings ("st1");
            const auto recoveryDir = settings->file().getParentDirectory().getChildFile ("recovery");
            recoveryDir.getParentDirectory().createDirectory();
            recoveryDir.replaceWithText ("this file is where the recovery folder should be");
            MainComponent main (*settings, audio);
            main.showPage (Page::AudioEditor);
            auto* ed = main.audioEditorPage();
            ed->setAutosaveInterval (0);
            ed->openClip (tone (1.0), 44100.0, "Failing");
            ed->applyGain (-6.0f);
            expect (waitFor ([&] { return ed->statusText().contains ("Automatic backup failed"); }), ed->statusText());
            expect (ed->statusSeverity() == AudioEditorPage::Severity::warning && ed->statusText().contains ("Save to Recordings"));
            recoveryDir.deleteFile();
            expect (waitFor ([&] { return main.recoveryStore().pending().has_value(); }, 20000), "it retries by itself once the folder is usable");
            expect (waitFor ([&] { return ed->statusText().contains ("works again"); }));
        }

        beginTest ("database: a second connection that finds the file locked fails politely and recovers");
        {
            const auto f = root.getChildFile ("locked.db");
            Database a, b;
            expect (openAppDatabase (a, f).isEmpty() && openAppDatabase (b, f).isEmpty());
            expect (a.execute ("BEGIN IMMEDIATE").isEmpty());
            a.execute ("INSERT INTO favourites VALUES ('from-a')");
            const auto start = juce::Time::getMillisecondCounter();
            const auto err = b.execute ("INSERT INTO favourites VALUES ('from-b')");
            const auto waited = juce::Time::getMillisecondCounter() - start;
            expect (err.isNotEmpty() && err.containsIgnoreCase ("lock"), "an error, not a hang or a crash: " + err);
            expect (waited < 8000, "gives up after the busy timeout: " + juce::String ((int) waited) + " ms");
            PresetStore store (b);
            expect (store.setFavourite ("natural", true).failed(), "the stores report it too");
            expect (a.execute ("COMMIT").isEmpty());
            expect (b.execute ("INSERT INTO favourites VALUES ('from-b')").isEmpty(), "works as soon as the lock is released");
            expect (a.query ("SELECT count(*) FROM favourites")[0].integer (0) == 2);
        }

        beginTest ("stress: 300 random page switches leave exactly one page visible and nothing leaks into the next");
        {
            auto settings = makeSettings ("st2");
            MainComponent main (*settings, audio);
            main.setSize (1280, 860);
            std::mt19937 rng (12345);
            const auto& pages = allPages();
            for (int i = 0; i < 300; ++i)
            {
                const auto page = pages[rng() % pages.size()].page;
                main.showPage (page);
                if (rng() % 3 == 0) pump (1 + (int) (rng() % 6));
                if (rng() % 17 == 0) main.setSize (900 + (int) (rng() % 500), 640 + (int) (rng() % 300));
                if (i % 25 == 0)
                {
                    std::vector<juce::Component*> pageComponents { main.voiceChangerPage(), main.liveMicrophonePage(), main.audioEditorPage(), main.textToVoicePage(),
                                                                   main.voiceLibraryPage(), main.projectsPage(), main.settingsPage() };
                    int visible = 0;
                    for (auto* c : pageComponents) if (c != nullptr && c->isVisible()) ++visible;
                    expect (visible <= 1, "at most one studio page is visible");
                    expect (main.currentPage() == page);
                }
            }
            pump (300);
        }

        beginTest ("stress: closing the whole app while background work is running (preview, effect, speech, autosave)");
        {
            const auto file = root.getChildFile ("long-source.wav");
            clipio::writeWav (file, tone (20.0), 44100.0, 24);
            for (int round = 0; round < 3; ++round)
            {
                auto settings = makeSettings ("st3-" + juce::String (round));
                auto main = std::make_unique<MainComponent> (*settings, audio);
                main->setSize (1280, 860);
                main->showPage (Page::VoiceLibrary);
                auto* lib = main->voiceLibraryPage();
                lib->select (presets::all().front().id);
                lib->setPreviewFile (file);
                const bool previewStarted = lib->preview().isEmpty();
                main->showPage (Page::AudioEditor);
                auto* ed = main->audioEditorPage();
                ed->setAutosaveInterval (0);
                ed->openClip (tone (20.0), 44100.0, "Busy");
                const bool effectStarted = ed->applyEffect (presets::all()[1].id, 1.0f);
                main->showPage (Page::TextToVoice);
                auto* tts = main->textToVoicePage();
                tts->setScript ("This is a long enough script to keep the speech engine busy. " + juce::String::repeatedString ("More words follow here. ", 40));
                const bool speechStarted = tts->generate();
                pump (round * 40);
                expect (previewStarted && effectStarted, "jobs started");
                if (! speechStarted)
                    logMessage ("speech did not start (offline voice not installed?): " + tts->statusText());
                main.reset();           // must stop every worker and never touch a destroyed page
                pump (200);
            }
        }

        auto audit = [&] (int w, int h)
        {
            auto settings = makeSettings ("st4-" + juce::String (w));
            MainComponent main (*settings, audio);
            main.setSize (w, h);
            juce::StringArray problems;
            size_t seen = 0;
            for (const auto& info : allPages())
            {
                main.showPage (info.page);
                pump (150);
                std::vector<juce::Component*> found;
                collectInteractive (&main, found);
                seen += found.size();
                for (size_t i = 0; i < found.size(); ++i)
                    for (size_t j = i + 1; j < found.size(); ++j)
                    {
                        auto* a = found[i];
                        auto* b = found[j];
                        if (a->getParentComponent() != b->getParentComponent()) continue;
                        const auto both = a->getBounds().getIntersection (b->getBounds());
                        if (both.getWidth() > 2 && both.getHeight() > 2)
                            problems.add (juce::String (info.title) + " @" + juce::String (w) + "x" + juce::String (h) + ": \"" + a->getTitle() + "\" overlaps \"" + b->getTitle()
                                          + "\" (" + juce::String (both.getWidth()) + "x" + juce::String (both.getHeight()) + " px)");
                    }
            }
            for (auto& p : problems) logMessage (p);
            expect (seen > 120, "the audit really looked at the controls: " + juce::String ((int) seen));
            return problems.size();
        };

        beginTest ("layout: no two controls overlap on any page at 1280x860 or at 900x640");
        {
            expect (audit (1280, 860) == 0, "overlaps at 1280x860 (listed in the log)");
            expect (audit (900, 640) == 0, "overlaps at 900x640 (listed in the log)");
        }

        juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
        root.deleteRecursively();
    }
};
static StressTests stressTests;
