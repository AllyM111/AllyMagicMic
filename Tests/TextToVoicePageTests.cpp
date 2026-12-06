#include <juce_gui_basics/juce_gui_basics.h>
#include <set>
#include "UI/TextToVoicePage.h"
#include "UI/AmmLookAndFeel.h"
#include "App/MainComponent.h"

using namespace amm;

namespace
{
struct PageFake : public SpeechEngine
{
    mutable juce::CriticalSection lock;
    mutable std::vector<juce::String> calls, voices_;
    mutable std::vector<SpeechSettings> settingsUsed;
    int delayMs = 0;
    juce::String engineName() const override { return "fake"; }
    bool isAvailable() const override { return true; }
    juce::String unavailableReason() const override { return {}; }
    std::vector<SpeechVoice> voices() const override
    { return { { "en-us", "English (America)", "en-us", SpeechVoice::Gender::male }, { "fr", "French", "fr", SpeechVoice::Gender::unknown }, { "de", "German", "de", SpeechVoice::Gender::unknown } }; }
    juce::String styledVoiceId (const juce::String& id, int style) const override { return style == 1 ? id + "+m" : style == 2 ? id + "+f" : id; }
    SynthResult synthesize (const juce::String& text, const juce::String& voice, const SpeechSettings& s, const std::atomic<bool>& cancel) const override
    {
        SynthResult r;
        for (int waited = 0; waited < delayMs; waited += 10)
        {
            if (cancel.load()) { r.cancelled = true; r.error = "Cancelled."; return r; }
            juce::Thread::sleep (10);
        }
        { const juce::ScopedLock sl (lock); calls.push_back (text); voices_.push_back (voice); settingsUsed.push_back (s); }
        const int n = (int) (22050.0 * 0.5 * s.speed / 160.0 > 0 ? 22050.0 * 0.5 * 160.0 / s.speed : 1);
        r.audio.setSize (1, n);
        for (int i = 0; i < n; ++i) r.audio.setSample (0, i, 0.25f * (float) std::sin (i * 0.05));
        r.sampleRate = 22050.0;
        return r;
    }
};
}

struct TextToVoicePageTests : public juce::UnitTest
{
    TextToVoicePageTests() : juce::UnitTest ("Text to Voice page", "AllyMagicMic") {}

    void expectAt (int line, bool c, const juce::String& m = {}) { expect (c, "line " + juce::String (line) + " " + m); }
    void eqAt (int line, int a, int b) { expect (a == b, "line " + juce::String (line) + ": expected " + juce::String (b) + ", got " + juce::String (a)); }

    static void pump (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }
    static bool waitIdle (TextToVoicePage& p, int timeoutMs = 60000)
    {
        for (int waited = 0; waited < timeoutMs && p.isBusy(); waited += 20)
            pump (20);
        pump (30);
        return ! p.isBusy();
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

#define expect(...) expectAt (__LINE__, __VA_ARGS__)
#define expectEquals(a, b) eqAt (__LINE__, (int) (a), (int) (b))

    void runTest() override
    {
        AmmLookAndFeel laf;
        juce::LookAndFeel::setDefaultLookAndFeel (&laf);
        const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("amm-page-tts-" + juce::Uuid().toString());
        const auto recDir = root.getChildFile ("Recordings");
        AppSettings settings (root.getChildFile ("settings"));
        settings.setRecordingsDirectory (recDir);
        AudioDeviceService audio (false);

        beginTest ("no speech engine: controls disabled with the reason, nothing is faked");
        {
            EspeakEngine none (root.getChildFile ("does-not-exist"));
            expect (! none.isAvailable());
            TextToVoicePage page (audio, settings, none);
            page.setSize (1100, 800);
            page.setScript ("Hello there.");
            expect (! page.isButtonEnabled ("generate") && ! page.isButtonEnabled ("preview"));
            expect (! page.generate() && ! page.hasResult());
            expect (page.statusSeverity() == TextToVoicePage::Severity::problem);
            expect (page.statusText().contains ("eSpeak"), page.statusText());
            expect (! page.exportWav (root.getChildFile ("x.wav")).wasOk());
            expect (! recDir.exists());
        }

        beginTest ("script counts and empty-script handling");
        {
            PageFake fake;
            TextToVoicePage page (audio, settings, fake);
            page.setSize (1100, 800);
            expect (! page.isButtonEnabled ("generate"), "empty script cannot be generated");
            expect (! page.generate());
            expect (page.statusText().containsIgnoreCase ("empty"));
            page.setScript ("One two three. Four five.\n\nSix.");
            expect (page.countsText().contains ("6 words") && page.countsText().contains ("3 sentences") && page.countsText().contains ("2 paragraphs"), page.countsText());
            expect (page.isButtonEnabled ("generate"));
            page.setScript ("   \n  ");
            expect (! page.isButtonEnabled ("generate"));
        }

        beginTest ("generate: result, waveform clip, honest staleness, save and export");
        {
            PageFake fake;
            TextToVoicePage page (audio, settings, fake);
            page.setSize (1100, 800);
            page.setScript ("First sentence. Second sentence.\n\nThird sentence.");
            page.setPauses (0.5f, 1.0f);
            expect (page.generate());
            expect (page.isBusy() && ! page.generate(), "a second job cannot start while one runs");
            expect (waitIdle (page));
            expect (page.hasResult() && page.resultIsCurrent());
            expect (page.statusSeverity() == TextToVoicePage::Severity::good, page.statusText());
            const double expected = 3 * 0.5 + 0.5 + 1.0;
            expect (std::abs (page.resultAudio()->getNumSamples() / page.resultRate() - expected) < 0.01);
            expect (page.isButtonEnabled ("save") && page.isButtonEnabled ("export") && page.isButtonEnabled ("play"));

            juce::File saved;
            expect (page.saveToRecordings (&saved).wasOk());
            expect (saved.existsAsFile() && saved.getFileName().startsWith ("Narration "), saved.getFileName());
            auto loaded = clipio::load (saved);
            expect (loaded.clip.has_value() && std::abs (loaded.clip->seconds() - expected) < 0.01);
            expect (loaded.clip.has_value() && loaded.clip->audio.getMagnitude (0, loaded.clip->numSamples()) > 0.2f);

            page.setSpeed (200.0f);            // any change makes the old narration stale
            expect (! page.resultIsCurrent());
            expect (! page.isButtonEnabled ("save") && ! page.isButtonEnabled ("export"));
            const auto before = recDir.findChildFiles (juce::File::findFiles, false, "*.wav").size();
            expect (! page.exportWav (root.getChildFile ("stale.wav")).wasOk());
            expect (! root.getChildFile ("stale.wav").existsAsFile());
            expectEquals (recDir.findChildFiles (juce::File::findFiles, false, "*.wav").size(), before);

            expect (page.generate() && waitIdle (page));
            expect (page.resultIsCurrent());
            expect (page.resultAudio()->getNumSamples() / page.resultRate() < expected, "faster speech is shorter");
            const auto bad = page.exportWav (root.getChildFile ("missing-dir-is-created/ok.wav"));
            expect (bad.wasOk());
            expect (! page.exportWav (juce::File ("/proc/definitely/not/writable.wav")).wasOk());
        }

        beginTest ("settings reach the engine: voice, style, speed, pitch, volume, per-paragraph voice");
        {
            PageFake fake;
            TextToVoicePage page (audio, settings, fake);
            page.setSize (1100, 800);
            page.setScript ("Alpha one.\n\nBravo two.\n\nCharlie three.");
            page.setVoice ("fr");
            page.setVoiceStyle (2);
            page.setSpeed (250.0f); page.setPitch (20.0f); page.setVolume (130.0f);
            page.setParagraphVoice (1, "de");
            expect (page.paragraphVoice (1) == "de");
            expect (page.generate() && waitIdle (page));
            expectEquals ((int) fake.calls.size(), 3);
            expect (fake.voices_[0] == "fr+f" && fake.voices_[1] == "de+f" && fake.voices_[2] == "fr+f", fake.voices_.empty() ? juce::String() : fake.voices_[0] + " " + fake.voices_[1]);
            expect (juce::approximatelyEqual (fake.settingsUsed[0].speed, 250.0f) && juce::approximatelyEqual (fake.settingsUsed[0].pitch, 20.0f)
                    && juce::approximatelyEqual (fake.settingsUsed[0].volume, 130.0f));

            page.setSpeed (1.0e6f); expect (juce::approximatelyEqual (page.speech().speed, 400.0f), "clamped");
            page.setPitch (std::nanf ("")); expect (juce::approximatelyEqual (page.speech().pitch, 50.0f), "NaN falls back");
            page.setPauses (-3.0f, 99.0f); expect (juce::approximatelyEqual (page.pauses().sentence, 0.0f) && juce::approximatelyEqual (page.pauses().paragraph, 10.0f));
            page.setVoice ("no-such-voice");
            expect (page.effectiveVoice().startsWith ("fr"), "an unknown voice is ignored");

            page.setScript ("Only one paragraph now.");
            expect (page.paragraphVoice (1).isEmpty(), "overrides for paragraphs that no longer exist are dropped");
            page.resetSettings();
            expect (juce::approximatelyEqual (page.speech().speed, 160.0f) && page.paragraphVoice (0).isEmpty());
        }

        beginTest ("regenerating reuses sentences; pause-only changes speak nothing");
        {
            PageFake fake;
            TextToVoicePage page (audio, settings, fake);
            page.setSize (1100, 800);
            page.setScript ("One here. Two here. Three here.");
            page.generate(); waitIdle (page);
            expectEquals (page.lastSynthesisedCount(), 3);
            page.setPauses (1.0f, 2.0f);
            page.generate(); waitIdle (page);
            expectEquals (page.lastSynthesisedCount(), 0);
            expectEquals (page.lastReusedCount(), 3);
            page.setScript ("One here. Two changed. Three here.");
            page.generate(); waitIdle (page);
            expectEquals (page.lastSynthesisedCount(), 1);
            expect (fake.calls.back() == "Two changed.");
        }

        beginTest ("speak one sentence: only that sentence, whole result untouched");
        {
            PageFake fake;
            TextToVoicePage page (audio, settings, fake);
            page.setSize (1100, 800);
            page.setScript ("Alpha one. Bravo two. Charlie three.");
            page.generate(); waitIdle (page);
            const auto full = page.resultAudio();
            fake.calls.clear();
            expect (page.previewSentence (15));
            waitIdle (page);
            expect (fake.calls.empty() || fake.calls.back() == "Bravo two.", fake.calls.empty() ? juce::String() : fake.calls.back());
            expect (page.resultAudio() == full, "a preview never replaces the narration");
            expect (page.resultIsCurrent());
            expect (page.player().length() > 0.0 && page.player().length() < 1.0 * full->getNumSamples() / page.resultRate());
        }

        beginTest ("cancel stops a long job quickly and changes nothing");
        {
            PageFake fake; fake.delayMs = 300;
            TextToVoicePage page (audio, settings, fake);
            page.setSize (1100, 800);
            juce::String t;
            for (int i = 0; i < 30; ++i) t << "Sentence number " << i << ". ";
            page.setScript (t);
            expect (page.generate());
            expect (page.isButtonEnabled ("cancel"));
            pump (400);
            const auto start = juce::Time::getMillisecondCounter();
            page.cancel();
            expect (waitIdle (page, 5000));
            expect (juce::Time::getMillisecondCounter() - start < 2000);
            expect (! page.hasResult());
            expect (page.statusText().containsIgnoreCase ("cancel"), page.statusText());
            expect ((int) fake.calls.size() < 5);
            expect (page.generate());                  // and the page is usable again
            page.cancel(); waitIdle (page, 5000);
        }

        beginTest ("closing the page while a job is running is safe");
        {
            PageFake fake; fake.delayMs = 200;
            auto page = std::make_unique<TextToVoicePage> (audio, settings, fake);
            page->setSize (1100, 800);
            page->setScript ("A long enough sentence here. Another sentence follows it. And a third.");
            page->generate();
            pump (100);
            page.reset();
            pump (500);
            expect (true);
        }

        beginTest ("hiding the page pauses playback");
        {
            PageFake fake;
            TextToVoicePage page (audio, settings, fake);
            page.setSize (1100, 800);
            page.setVisible (true);
            page.setScript ("Hello there friend.");
            page.generate(); waitIdle (page);
            page.player().prepareWithoutDevice (48000.0, 512);
            page.player().play();
            expect (page.player().isPlaying());
            page.setVisible (false);
            expect (! page.player().isPlaying());
        }

        EspeakEngine real;
        if (real.isAvailable())
        {
            beginTest ("with real eSpeak NG: script to WAV file, including Arabic");
            {
                TextToVoicePage page (audio, settings, real);
                page.setSize (1100, 900);
                page.setScript ("Welcome to the studio. This narration is spoken offline.\n\nA second paragraph follows.");
                page.setSpeed (150.0f);
                expect (page.generate());
                expect (waitIdle (page));
                expect (page.hasResult(), page.statusText());
                juce::File f;
                expect (page.saveToRecordings (&f).wasOk());
                auto loaded = clipio::load (f);
                expect (loaded.clip.has_value());
                if (loaded.clip.has_value())
                {
                    expect (loaded.clip->seconds() > 4.0 && loaded.clip->seconds() < 20.0, juce::String (loaded.clip->seconds()));
                    expect (loaded.clip->audio.getMagnitude (0, loaded.clip->numSamples()) > 0.1f);
                }
                const auto img = page.createComponentSnapshot (page.getLocalBounds(), true, 1.0f);
                expect (distinctColours (img, page.getLocalBounds()) > 40);
                save (img, "text-to-voice-generated");

                page.setScript (juce::String (juce::CharPointer_UTF8 ("\xd9\x85\xd8\xb1\xd8\xad\xd8\xa8\xd8\xa7 \xd8\xa8\xd9\x83\xd9\x85 \xd9\x81\xd9\x8a \xd8\xa7\xd9\x84\xd8\xa7\xd8\xb3\xd8\xaa\xd9\x88\xd8\xaf\xd9\x8a\xd9\x88.")));
                page.setVoice ("ar");
                expect (page.parsedScript().counts.sentences == 1);
                expect (page.generate() && waitIdle (page));
                expect (page.hasResult() && page.resultIsCurrent(), page.statusText());
            }
        }
        else
            logMessage ("SKIPPED real-engine page test: eSpeak NG is not installed");

        beginTest ("inside the main window: Ctrl+2 opens it, state survives navigation, it renders");
        {
            AppSettings s2 (root.getChildFile ("settings2"));
            s2.setRecordingsDirectory (recDir);
            MainComponent main (s2, audio);
            main.setSize (1280, 900);
            main.showPage (Page::Dashboard);
            expect (main.textToVoicePage() == nullptr);
            expect (main.keyPressed (juce::KeyPress ((int) '2', juce::ModifierKeys::commandModifier, '2')));
            expect (main.currentPage() == Page::TextToVoice);
            auto* page = main.textToVoicePage();
            expect (page != nullptr && page->isVisible());
            if (page != nullptr)
            {
                page->setScript ("Kept across navigation.");
                main.showPage (Page::VoiceChanger);
                expect (! page->isVisible());
                main.showPage (Page::TextToVoice);
                expect (main.textToVoicePage() == page && page->script() == "Kept across navigation.");
            }
            pump (200);
            const auto img = main.createComponentSnapshot (main.getLocalBounds(), true, 1.0f);
            expect (distinctColours (img, main.getLocalBounds().withTrimmedLeft (240).withTrimmedTop (64)) > 40);
            save (img, "window-text-to-voice");
        }

        juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
        root.deleteRecursively();
    }
};
static TextToVoicePageTests textToVoicePageTests;
