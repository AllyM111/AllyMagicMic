#include <juce_gui_basics/juce_gui_basics.h>
#include <set>
#include "UI/LiveMicrophonePage.h"
#include "UI/AmmLookAndFeel.h"
#include "App/MainComponent.h"

using namespace amm;

struct LiveMicrophonePageTests : public juce::UnitTest
{
    LiveMicrophonePageTests() : juce::UnitTest ("Live Microphone page", "AllyMagicMic") {}

    void expectAt (int line, bool c, const juce::String& m = {}) { expect (c, "line " + juce::String (line) + " " + m); }
    static void pump (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }
    static void click (juce::Button& b) { b.triggerClick(); pump (60); }

    // Feeds `seconds` of a quiet voice-like tone through the engine the way a sound card would.
    static void feed (LiveEngine& e, double seconds, float amp = 0.1f, double rate = 48000.0)
    {
        const int block = 480;
        const int blocks = (int) (seconds * rate / block);
        juce::AudioBuffer<float> in (1, block), out (2, block);
        static double phase = 0.0;
        for (int b = 0; b < blocks; ++b)
        {
            for (int i = 0; i < block; ++i, phase += 1.0)
                in.setSample (0, i, amp * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 220.0 * phase / rate));
            const float* inp[1] = { in.getReadPointer (0) };
            float* outp[2] = { out.getWritePointer (0), out.getWritePointer (1) };
            e.audioDeviceIOCallbackWithContext (inp, 1, outp, 2, block, {});
        }
    }

    int distinctColours (const juce::Image& img, juce::Rectangle<int> region)
    {
        std::set<juce::uint32> seen;
        region = region.getIntersection (img.getBounds());
        for (int y = region.getY(); y < region.getBottom(); y += 3)
            for (int x = region.getX(); x < region.getRight(); x += 3)
                seen.insert (img.getPixelAt (x, y).getARGB());
        return (int) seen.size();
    }

    void save (const juce::Image& img, const juce::String& fileName)
    {
        const auto dir = juce::SystemStats::getEnvironmentVariable ("AMM_SNAPSHOT_DIR", {});
        if (dir.isEmpty()) return;
        juce::File d (dir);
        d.createDirectory();
        auto out = d.getChildFile (fileName + ".png").createOutputStream();
        if (out != nullptr) { out->setPosition (0); out->truncate(); juce::PNGImageFormat().writeImageToStream (img, *out); }
    }

#define expect(...) expectAt (__LINE__, __VA_ARGS__)
    void runTest() override
    {
        AmmLookAndFeel laf;
        juce::LookAndFeel::setDefaultLookAndFeel (&laf);
        const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("amm-live-" + juce::Uuid().toString());
        const auto recDir = root.getChildFile ("Recordings");
        AppSettings settings (root.getChildFile ("settings"));
        settings.setRecordingsDirectory (recDir);
        AudioDeviceService audio (false);   // headless: no microphone, no speakers

        beginTest ("with no microphone: disabled controls, a reason, and nothing is created");
        {
            LiveMicrophonePage page (audio, settings);
            page.setSize (1100, 700);
            expect (! page.isButtonEnabled ("live"));
            expect (! page.isButtonEnabled ("monitor") && ! page.isButtonEnabled ("mute") && ! page.isButtonEnabled ("record"));
            const auto err = page.startLive();
            expect (err.containsIgnoreCase ("microphone"), err);
            expect (page.statusSeverity() == LiveMicrophonePage::Severity::problem);
            expect (! page.engine().running());
            expect (page.toggleRecording().isNotEmpty(), "cannot record while not live");
            expect (! recDir.exists(), "a failed take must not create files or folders");
        }

        beginTest ("start, meters, monitor guard, mute, stop");
        {
            LiveMicrophonePage page (audio, settings);
            page.setSize (1100, 700);
            page.engine().prepareWithoutDevice (48000.0, true);
            pump (120);       // the page notices a microphone appearing
            expect (page.isButtonEnabled ("live"));
            expect (page.startLive().isEmpty());
            expect (page.engine().running());
            expect (page.statusSeverity() == LiveMicrophonePage::Severity::good);
            expect (! page.engine().monitorEnabled(), "monitoring must start OFF");
            page.setMonitor (true);
            expect (! page.engine().monitorEnabled(), "no output device: monitoring refused");
            feed (page.engine(), 0.5);
            pump (120);
            expect (page.engine().takeOutputPeak() >= 0.0f);
            page.setMuted (true);
            pump (120);
            expect (page.engine().muted());
            expect (page.warningText().containsIgnoreCase ("muted"), page.warningText());
            page.setMuted (false);
            page.stopLive();
            expect (! page.engine().running());
        }

        beginTest ("presets and effect edits reach the engine; noise reduction is never live");
        {
            LiveMicrophonePage page (audio, settings);
            page.setSize (1100, 700);
            page.engine().prepareWithoutDevice (48000.0, true);
            page.startLive();
            expect (page.effectPanel (EffectId::noiseReduction) == nullptr);
            expect (page.effectPanel (EffectId::reverb) != nullptr);

            page.selectPreset ("echo");
            expect (page.presetId() == "echo" && ! page.isModifiedPreset());
            pump (200);
            auto ref = presets::findById ("echo")->toEffects();
            expect (page.engine().settings().state (EffectId::delay).enabled == ref.state (EffectId::delay).enabled);
            expect (! page.engine().settings().state (EffectId::noiseReduction).enabled);

            page.setEffectEnabled (EffectId::reverb, true);
            page.setEffectParam (EffectId::reverb, fxp::revWet, 0.5f);
            expect (page.isModifiedPreset());
            pump (200);
            expect (page.engine().settings().state (EffectId::reverb).enabled);
            expectWithinAbsoluteError (page.engine().settings().get (EffectId::reverb, fxp::revWet), 0.5f, 1e-4f);

            page.setEffectBypassed (EffectId::reverb, true);
            pump (200);
            expect (! page.engine().settings().state (EffectId::reverb).active());

            page.setSolo (EffectId::delay);
            pump (200);
            expect (! page.engine().settings().state (EffectId::reverb).active(), "solo isolates one effect");
            page.setSolo (std::nullopt);

            page.resetChain();
            pump (200);
            for (int i = 0; i < numEffects; ++i)
                expect (! page.engine().settings().state ((EffectId) i).enabled, "reset switches every effect off");
            feed (page.engine(), 0.3);     // the audio side must accept every swap without trouble
            page.stopLive();
        }

        beginTest ("recording: processed and unprocessed files, correct names, honest status");
        {
            LiveMicrophonePage page (audio, settings);
            page.setSize (1100, 700);
            page.engine().prepareWithoutDevice (48000.0, true);
            page.startLive();
            expect (page.isButtonEnabled ("record"));
            expect (page.toggleRecording().isEmpty());
            expect (page.engine().isRecording());
            expect (! page.isButtonEnabled ("record") == false);
            feed (page.engine(), 1.0);
            pump (100);
            expect (page.toggleRecording().isEmpty());
            expect (! page.engine().isRecording());
            expect (page.recordStatusText().contains ("Saved"), page.recordStatusText());
            const auto files = recDir.findChildFiles (juce::File::findFiles, false, "Live *.wav");
            expectEquals (files.size(), 2);
            int dry = 0;
            for (const auto& f : files)
            {
                dry += f.getFileName().contains ("(unprocessed)") ? 1 : 0;
                expect (f.getSize() > 48000 * 3, f.getFileName());
            }
            expectEquals (dry, 1);

            page.setKeepDryTake (false);
            page.toggleRecording();
            feed (page.engine(), 0.3);
            page.toggleRecording();
            expectEquals (recDir.findChildFiles (juce::File::findFiles, false, "Live *.wav").size(), 3);
            page.stopLive();
        }

        beginTest ("leaving the page switches monitoring off and closes the microphone");
        {
            LiveMicrophonePage page (audio, settings);
            page.setSize (1100, 700);
            page.setVisible (true);       // components start hidden: make the hide below a real change
            page.engine().prepareWithoutDevice (48000.0, true);
            page.startLive();
            page.engine().setMonitorEnabled (true);
            page.setVisible (false);
            expect (! page.engine().monitorEnabled() && ! page.engine().running());
            page.setVisible (true);
            page.startLive();
            page.toggleRecording();
            page.setVisible (false);
            expect (page.engine().isRecording() && page.engine().running() && ! page.engine().monitorEnabled(), "a take in progress is not thrown away");
            page.setVisible (true);
            page.toggleRecording();
        }

        beginTest ("feedback banner appears when the engine suspects a loop");
        {
            LiveMicrophonePage page (audio, settings);
            page.setSize (1100, 700);
            page.engine().prepareWithoutDevice (48000.0, true);
            page.startLive();
            page.engine().setMonitorEnabled (true);
            // a steady loud tone with monitoring on is what a howl looks like to the guard
            feed (page.engine(), 2.0, 0.5f);
            pump (150);
            expect (page.engine().feedbackSuspected());
            expect (page.warningText().containsIgnoreCase ("feedback"), page.warningText());
            expect (! page.engine().monitorEnabled(), "monitor was switched off automatically");
            page.stopLive();
        }

        beginTest ("inside the main window: lazy, persistent, Ctrl+4 opens it");
        {
            AppSettings s2 (root.getChildFile ("settings2"));
            s2.setRecordingsDirectory (recDir);
            MainComponent main (s2, audio);
            main.setSize (1280, 800);
            main.showPage (Page::Dashboard);
            expect (main.liveMicrophonePage() == nullptr);
            expect (main.keyPressed (juce::KeyPress ((int) '4', juce::ModifierKeys::commandModifier, '4')));
            expect (main.currentPage() == Page::LiveMicrophone);
            auto* page = main.liveMicrophonePage();
            expect (page != nullptr && page->isVisible());
            if (page != nullptr)
            {
                page->selectPreset ("echo");
                main.showPage (Page::AudioEditor);
                expect (! page->isVisible());
                main.showPage (Page::LiveMicrophone);
                expect (main.liveMicrophonePage() == page && page->presetId() == "echo", "settings survive navigation");
            }
            pump (300);
            const auto img = main.createComponentSnapshot (main.getLocalBounds(), true, 1.0f);
            expect (distinctColours (img, main.getLocalBounds().withTrimmedLeft (240).withTrimmedTop (64)) > 40);
            save (img, "window-live-microphone");
        }

        beginTest ("running state renders (meters, scope) at wide and narrow sizes");
        {
            LiveMicrophonePage page (audio, settings);
            page.engine().prepareWithoutDevice (48000.0, true);
            for (auto size : { juce::Point<int> (1100, 900), juce::Point<int> (640, 900) })
            {
                page.setSize (size.x, size.y);
                page.startLive();
                feed (page.engine(), 1.5, 0.3f);
                pump (200);
                const auto img = page.createComponentSnapshot (page.getLocalBounds(), true, 1.0f);
                expect (distinctColours (img, page.getLocalBounds()) > 30);
                save (img, "live-microphone-" + juce::String (size.x));
                page.stopLive();
            }
        }

        juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
        root.deleteRecursively();
    }
};
static LiveMicrophonePageTests liveMicrophonePageTests;
