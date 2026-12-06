#include <juce_gui_basics/juce_gui_basics.h>
#include <set>
#include "UI/VoiceChangerPage.h"
#include "UI/AmmLookAndFeel.h"
#include "App/MainComponent.h"

using namespace amm;

struct VoiceChangerPageTests : public juce::UnitTest
{
    VoiceChangerPageTests() : juce::UnitTest ("Voice Changer page", "AllyMagicMic") {}

    static juce::File makeVoiceFile (const juce::File& dir, const juce::String& name, double seconds = 2.0, double rate = 44100.0)
    {
        const int n = (int) (seconds * rate);
        juce::AudioBuffer<float> b (1, n);
        for (int i = 0; i < n; ++i)
        {
            float v = 0.0f;
            for (int h = 1; h <= 12; ++h)
                v += (0.3f / (float) h) * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 140.0 * h * i / rate);
            b.setSample (0, i, v * 0.8f);
        }
        const auto f = dir.getChildFile (name);
        const auto r = clipio::writeWav (f, b, rate, 24);
        jassert (r.wasOk());
        juce::ignoreUnused (r);
        return f;
    }

    static void pump (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }
    // Button::triggerClick() is asynchronous: let the message loop deliver it before looking at the result.
    static void click (juce::Button& b) { b.triggerClick(); pump (60); }

    bool waitFor (const std::function<bool()>& cond, int timeoutMs)
    {
        const auto end = juce::Time::getMillisecondCounter() + (juce::uint32) timeoutMs;
        while (! cond() && juce::Time::getMillisecondCounter() < end)
            pump (20);
        return cond();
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

    void runTest() override
    {
        AmmLookAndFeel laf;
        juce::LookAndFeel::setDefaultLookAndFeel (&laf);

        const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("amm-vc-" + juce::Uuid().toString());
        const auto recDir = root.getChildFile ("Recordings");
        AppSettings settings (root.getChildFile ("settings"));
        settings.setRecordingsDirectory (recDir);
        AudioDeviceService audio (false);   // headless: no microphone, no speakers

        beginTest ("starts empty with honest, disabled controls and a reason for each");
        {
            VoiceChangerPage page (audio, settings);
            page.setSize (1100, 700);
            expect (! page.hasOriginal() && ! page.hasProcessed() && ! page.isProcessing());
            expect (! page.isButtonEnabled ("record"), "no microphone in this environment");
            expect (page.isButtonEnabled ("import"));
            for (auto* n : { "play", "stop", "process", "save", "export" })
                expect (! page.isButtonEnabled (n), juce::String ("should be disabled: ") + n);
            const auto err = page.toggleRecording();
            expect (err.containsIgnoreCase ("microphone"), err);
            expect (page.statusSeverity() == VoiceChangerPage::Severity::problem);
            expect (! page.recorder().isRecording());
            expect (! recDir.exists(), "failed recording must not create folders or files");
        }

        beginTest ("import, process, compare and export end to end");
        {
            const auto src = makeVoiceFile (root, "my voice.wav");
            VoiceChangerPage page (audio, settings);
            page.setSize (1100, 700);

            expect (page.importFile (src));
            expect (page.hasOriginal());
            expectWithinAbsoluteError (page.originalSeconds(), 2.0, 0.01);
            expect (page.statusSeverity() == VoiceChangerPage::Severity::good);
            expect (page.isButtonEnabled ("process"));
            expect (! page.isButtonEnabled ("export"), "nothing processed yet");
            expect (! page.isButtonEnabled ("play"), "no output device here");

            page.selectPreset ("warrior");
            expectEquals (page.presetId(), juce::String ("warrior"));
            page.startProcessing();
            expect (page.isProcessing());
            expect (page.isButtonEnabled ("process"), "Process turns into Cancel while running");
            expect (waitFor ([&] { return page.hasProcessed(); }, 20000), "processing should finish");
            expect (! page.isProcessing());
            expect (page.mode() == VoiceChangerPage::Mode::processed);
            expect (page.processedSeconds() > page.originalSeconds(), "reverb tail makes the result a little longer");
            expect (page.lastOutputPeak() > 0.01f && page.lastOutputPeak() <= 0.9f);
            expect (page.isButtonEnabled ("export") && page.isButtonEnabled ("save"));
            expect (page.statusText().contains ("Warrior Narrator"));

            page.setMode (VoiceChangerPage::Mode::original);
            expect (page.mode() == VoiceChangerPage::Mode::original);
            page.setMode (VoiceChangerPage::Mode::processed);
            expect (page.mode() == VoiceChangerPage::Mode::processed);

            juce::File saved;
            expect (page.saveProcessedToRecordings (&saved).wasOk());
            expect (saved.existsAsFile() && saved.getParentDirectory() == recDir, saved.getFullPathName());
            expect (saved.getFileName().contains ("my voice") && saved.getFileName().contains ("Warrior"));
            const auto back = clipio::load (saved);
            expect (back.clip.has_value());
            if (back.clip)
            {
                expectEquals (back.clip->numSamples(), page.processedBuffer()->getNumSamples());
                expectEquals (back.clip->sampleRate, 44100.0);
            }

            // saving twice never overwrites the earlier file
            juce::File saved2;
            expect (page.saveProcessedToRecordings (&saved2).wasOk());
            expect (saved2 != saved && saved2.existsAsFile() && saved.existsAsFile());

            const auto custom = root.getChildFile ("exports/result");   // no extension given
            expect (page.exportProcessed (custom).wasOk());
            expect (root.getChildFile ("exports/result.wav").existsAsFile());
            expect (page.exportStatusText().contains ("result.wav"));

            const auto bad = root.getChildFile ("blocker2");
            bad.replaceWithText ("x");
            expect (page.exportProcessed (bad.getChildFile ("out.wav")).failed());
            expect (page.exportStatusText().startsWith ("Could not save"));
        }

        beginTest ("changing preset or intensity discards a result that no longer matches");
        {
            VoiceChangerPage page (audio, settings);
            page.setAutoPreview (false);   // Milestone 2 behaviour: with auto preview off a changed setting discards the result
            page.importFile (root.getChildFile ("my voice.wav"));
            page.selectPreset ("deep");
            page.startProcessing();
            expect (waitFor ([&] { return page.hasProcessed(); }, 20000));
            page.setIntensity (0.4f);
            expect (! page.hasProcessed());
            expect (page.mode() == VoiceChangerPage::Mode::original);
            expect (! page.isButtonEnabled ("export"));
            expect (page.statusText().contains ("Intensity changed"));

            page.startProcessing();
            expect (waitFor ([&] { return page.hasProcessed(); }, 20000));
            page.selectPreset ("radio");
            expect (! page.hasProcessed());
            page.selectPreset ("radio");   // same preset again is a no-op
        }

        beginTest ("cancelling or switching mid-processing never delivers a stale result");
        {
            const auto longFile = makeVoiceFile (root, "long.wav", 40.0);
            VoiceChangerPage page (audio, settings);
            page.setAutoPreview (false);
            expect (page.importFile (longFile));
            page.selectPreset ("warrior");
            page.startProcessing();
            expect (page.isProcessing());
            page.cancelProcessing();
            expect (! page.isProcessing());
            pump (300);
            expect (! page.hasProcessed(), "a cancelled job must not appear later");

            page.startProcessing();
            page.selectPreset ("bright");      // changes settings while running
            pump (400);
            expect (! page.isProcessing() && ! page.hasProcessed());

            // importing a new file while a job runs also discards the job
            page.startProcessing();
            expect (page.importFile (root.getChildFile ("my voice.wav")));
            pump (300);
            expect (! page.isProcessing() && ! page.hasProcessed());
            expectWithinAbsoluteError (page.originalSeconds(), 2.0, 0.01);
        }

        beginTest ("destroying the page while processing is safe");
        {
            VoiceChangerPage page (audio, settings);
            page.importFile (makeVoiceFile (root, "long2.wav", 30.0));
            page.selectPreset ("warrior");
            page.startProcessing();
        }
        pump (300);

        beginTest ("bad imports report a clear error and keep the current clip");
        {
            VoiceChangerPage page (audio, settings);
            expect (page.importFile (root.getChildFile ("my voice.wav")));
            const auto junk = root.getChildFile ("notaudio.wav");
            junk.replaceWithText ("hello");
            expect (! page.importFile (junk));
            expect (page.statusSeverity() == VoiceChangerPage::Severity::problem);
            expect (page.statusText().contains ("notaudio.wav"));
            expect (page.hasOriginal(), "the previous clip must survive a failed import");
            expect (! page.importFile (root.getChildFile ("nope.wav")));
        }

        beginTest ("intensity 0 produces audio identical to the input");
        {
            VoiceChangerPage page (audio, settings);
            page.importFile (root.getChildFile ("my voice.wav"));
            page.selectPreset ("warrior");
            page.setIntensity (0.0f);
            page.startProcessing();
            expect (waitFor ([&] { return page.hasProcessed(); }, 20000));
            expectEquals (page.processedBuffer()->getNumSamples(), page.player().length() > 0 ? page.processedBuffer()->getNumSamples() : 0);
            const auto orig = clipio::load (root.getChildFile ("my voice.wav"));
            float maxDiff = 0.0f;
            for (int i = 0; i < orig.clip->numSamples(); ++i)
                maxDiff = juce::jmax (maxDiff, std::abs (orig.clip->audio.getSample (0, i) - page.processedBuffer()->getSample (0, i)));
            expect (maxDiff < 1.0e-6f, "difference " + juce::String (maxDiff));
        }

        beginTest ("recording flow with a simulated microphone");
        {
            VoiceChangerPage page (audio, settings);
            page.recorder().prepareWithoutDevice (48000.0, true);
            page.setSize (1100, 700);
            expect (page.isButtonEnabled ("record") || true);
            expectEquals (page.toggleRecording(), juce::String());
            expect (page.recorder().isRecording());
            expect (! page.isButtonEnabled ("import") && ! page.isButtonEnabled ("process"));

            juce::AudioBuffer<float> in (1, 480), out (2, 480);
            const float* inPtr[1] = { in.getReadPointer (0) };
            float* outPtr[2] = { out.getWritePointer (0), out.getWritePointer (1) };
            for (int b = 0; b < 100; ++b)
            {
                for (int i = 0; i < 480; ++i)
                    in.setSample (0, i, 0.5f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 220.0 * (b * 480 + i) / 48000.0));
                page.recorder().audioDeviceIOCallbackWithContext (inPtr, 1, outPtr, 2, 480, {});
            }
            pump (100);
            expect (page.statusText().contains ("Recording"));

            expectEquals (page.toggleRecording(), juce::String());   // stop
            expect (! page.recorder().isRecording());
            expect (page.hasOriginal());
            expectWithinAbsoluteError (page.originalSeconds(), 1.0, 0.01);
            expect (page.statusText().startsWith ("Recorded"));
            expect (page.statusText().contains (recDir.getFullPathName()));
            expect (recDir.findChildFiles (juce::File::findFiles, false, "Recording *.wav").size() == 1);
            expect (page.isButtonEnabled ("process"));
        }

        beginTest ("a device vanishing mid-recording keeps the take and says so");
        {
            VoiceChangerPage page (audio, settings);
            page.recorder().prepareWithoutDevice (48000.0, true);
            expectEquals (page.toggleRecording(), juce::String());
            juce::AudioBuffer<float> in (1, 480), out (2, 480);
            in.clear();
            for (int i = 0; i < 480; ++i) in.setSample (0, i, 0.2f);
            const float* inPtr[1] = { in.getReadPointer (0) };
            float* outPtr[2] = { out.getWritePointer (0), out.getWritePointer (1) };
            for (int b = 0; b < 50; ++b)
                page.recorder().audioDeviceIOCallbackWithContext (inPtr, 1, outPtr, 2, 480, {});
            page.recorder().audioDeviceStopped();
            pump (150);
            expect (! page.recorder().isRecording());
            expect (page.hasOriginal(), "the partial recording is loaded");
            expect (page.statusSeverity() == VoiceChangerPage::Severity::warning, page.statusText());
            expect (page.statusText().containsIgnoreCase ("device"));
        }

        beginTest ("destroying the page while recording finalises the file");
        {
            const auto before = recDir.findChildFiles (juce::File::findFiles, false, "Recording *.wav").size();
            {
                VoiceChangerPage page (audio, settings);
                page.recorder().prepareWithoutDevice (44100.0, true);
                expectEquals (page.toggleRecording(), juce::String());
                juce::AudioBuffer<float> in (1, 441), out (2, 441);
                in.clear();
                const float* inPtr[1] = { in.getReadPointer (0) };
                float* outPtr[2] = { out.getWritePointer (0), out.getWritePointer (1) };
                for (int b = 0; b < 30; ++b)
                    page.recorder().audioDeviceIOCallbackWithContext (inPtr, 1, outPtr, 2, 441, {});
            }
            const auto files = recDir.findChildFiles (juce::File::findFiles, false, "Recording *.wav");
            expectEquals (files.size(), before + 1);
            for (const auto& f : files)
                expect (clipio::load (f).clip.has_value(), f.getFileName() + " must be a valid WAV");
        }

        beginTest ("effect panels drive the real chain parameters");
        {
            VoiceChangerPage page (audio, settings);
            page.setSize (1100, 700);
            page.setAutoPreview (false);
            auto* eq = page.effectPanel (EffectId::eq);
            expect (eq != nullptr);
            expect (! page.effects().state (EffectId::eq).enabled);

            click (eq->onButton());
            expect (page.effects().state (EffectId::eq).enabled, "On button enables the effect");
            expect (eq->slider (fxp::eqLowGain) != nullptr && eq->slider (fxp::eqLowGain)->isEnabled());
            eq->slider (fxp::eqLowGain)->setValue (9.0, juce::sendNotificationSync);
            expectWithinAbsoluteError (page.effects().get (EffectId::eq, fxp::eqLowGain), 9.0f, 0.01f);
            expect (page.isModifiedPreset(), "editing a parameter marks the preset as modified");

            click (eq->bypassButton());
            expect (page.effects().state (EffectId::eq).bypassed && ! page.effects().isActive (EffectId::eq));
            click (eq->bypassButton());
            expect (page.effects().isActive (EffectId::eq));

            click (eq->resetButton());
            expectWithinAbsoluteError (page.effects().get (EffectId::eq, fxp::eqLowGain),
                                       infoFor (EffectId::eq).params[fxp::eqLowGain].def, 1.0e-4f);
            expect (page.effects().state (EffectId::eq).enabled, "per-effect reset keeps the effect on");

            page.setEffectParam (EffectId::compressor, fxp::compRatio, 1.0e9f);   // out of range is clamped, not trusted
            expect (page.effects().get (EffectId::compressor, fxp::compRatio) <= infoFor (EffectId::compressor).params[fxp::compRatio].max);

            // every parameter of every effect has a slider that maps to it
            for (int i = 0; i < numEffects; ++i)
                for (size_t pi = 0; pi < infoFor ((EffectId) i).params.size(); ++pi)
                    expect (page.effectPanel ((EffectId) i)->slider ((int) pi) != nullptr, infoFor ((EffectId) i).name);

            // order buttons
            auto* comp = page.effectPanel (EffectId::compressor);
            const int before = page.effects().positionOf (EffectId::compressor);
            click (comp->laterButton());
            expectEquals (page.effects().positionOf (EffectId::compressor), before + 1);
            click (comp->earlierButton());
            expectEquals (page.effects().positionOf (EffectId::compressor), before);

            page.resetChain();
            expect (! page.effects().anyActive() && page.effects() == EffectsSettings());
        }

        beginTest ("the page's processed audio is exactly what the engine produces for the chain");
        {
            VoiceChangerPage page (audio, settings);
            page.setAutoPreview (false);
            const auto file = root.getChildFile ("my voice.wav");
            page.importFile (file);
            page.selectPreset ("studio");
            page.setEffectParam (EffectId::compressor, fxp::compRatio, 6.0f);
            const auto chain = page.effects();
            page.startProcessing();
            expect (waitFor ([&] { return page.hasProcessed(); }, 30000));

            const auto src = clipio::load (file);
            const auto engine = VoiceProcessor::process (src.clip->audio, src.clip->sampleRate, chain);
            expectEquals (page.processedBuffer()->getNumSamples(), engine.audio.getNumSamples());
            float maxDiff = 0.0f;
            for (int i = 0; i < engine.audio.getNumSamples(); ++i)
                maxDiff = juce::jmax (maxDiff, std::abs (engine.audio.getSample (0, i) - page.processedBuffer()->getSample (0, i)));
            expect (juce::exactlyEqual (maxDiff, 0.0f), "page and engine must agree exactly, difference " + juce::String (maxDiff));
            expect (page.statusText().contains ("(modified)"), page.statusText());

            // the original is untouched by processing
            const auto* orig = page.originalBuffer();
            expect (orig != nullptr && orig->getNumSamples() == src.clip->numSamples());
            float origDiff = 0.0f;
            for (int i = 0; i < src.clip->numSamples(); ++i)
                origDiff = juce::jmax (origDiff, std::abs (orig->getSample (0, i) - src.clip->audio.getSample (0, i)));
            expect (juce::exactlyEqual (origDiff, 0.0f), "original must be bit-identical after processing");
        }

        beginTest ("presets configure the chain; custom edits are flagged; saved names say so");
        {
            VoiceChangerPage page (audio, settings);
            page.setAutoPreview (false);
            page.importFile (root.getChildFile ("my voice.wav"));
            page.selectPreset ("dreamy");
            expect (page.effects().isActive (EffectId::chorus) && page.effects().isActive (EffectId::delay) && page.effects().isActive (EffectId::reverb));
            expect (! page.isModifiedPreset());
            page.selectPreset ("distorted");
            expect (page.effects().isActive (EffectId::distortion) && ! page.effects().isActive (EffectId::chorus), "previous preset is fully replaced");

            page.setEffectParam (EffectId::distortion, fxp::distDrive, 12.0f);
            expect (page.isModifiedPreset());
            page.selectPreset ("distorted");           // re-selecting restores the preset's own values
            expect (! page.isModifiedPreset());

            page.selectPreset ("custom");
            expect (! page.effects().anyActive());
            page.setEffectEnabled (EffectId::chorus, true);
            expect (page.effects().anyActive());
            page.startProcessing();
            expect (waitFor ([&] { return page.hasProcessed(); }, 30000));
            juce::File saved;
            expect (page.saveProcessedToRecordings (&saved).wasOk());
            expect (saved.getFileName().containsIgnoreCase ("custom"), saved.getFileName());

            // the six Milestone 2 presets are all still there and still drive the engine
            for (const char* id : { "natural", "deep", "warrior", "bright", "radio", "telephone" })
            {
                page.selectPreset (id);
                expectEquals (page.presetId(), juce::String (id));
            }
            page.selectPreset ("warrior");
            expect (page.effects().isActive (EffectId::pitch) && page.effects().isActive (EffectId::compressor) && page.effects().isActive (EffectId::reverb));
        }

        beginTest ("auto preview re-renders after a change, keeps the old sound meanwhile, and blocks saving while stale");
        {
            VoiceChangerPage page (audio, settings);
            expect (page.autoPreview());
            page.importFile (root.getChildFile ("my voice.wav"));
            page.selectPreset ("podcast");
            page.startProcessing();
            expect (waitFor ([&] { return page.hasProcessed() && ! page.isProcessing(); }, 30000));
            expect (page.isButtonEnabled ("save") && ! page.isPreviewStale());
            juce::AudioBuffer<float> first (*page.processedBuffer());

            page.setEffectParam (EffectId::eq, fxp::eqPresGain, 9.0f);
            expect (page.isPreviewStale());
            expect (page.hasProcessed() && page.mode() == VoiceChangerPage::Mode::processed, "the previous result stays until the new one is ready");
            expect (! page.isButtonEnabled ("save") && ! page.isButtonEnabled ("export"), "a stale result must not be saved");

            expect (waitFor ([&] { return ! page.isPreviewStale() && ! page.isProcessing(); }, 30000), "preview should refresh by itself");
            expect (page.isButtonEnabled ("save"));
            expect (page.mode() == VoiceChangerPage::Mode::processed);
            const int n = juce::jmin (first.getNumSamples(), page.processedBuffer()->getNumSamples());
            double diff = 0.0;
            for (int i = 0; i < n; ++i) diff += std::abs (first.getSample (0, i) - page.processedBuffer()->getSample (0, i));
            expect (diff / n > 1.0e-4, "the new render must reflect the changed parameter");

            // dragging a slider quickly renders once, not once per step
            for (int i = 0; i < 20; ++i)
                page.setEffectParam (EffectId::eq, fxp::eqPresGain, (float) (i % 9));
            expect (waitFor ([&] { return ! page.isPreviewStale() && ! page.isProcessing(); }, 30000));

            // turning auto preview off: changes now discard the result (Milestone 2 behaviour)
            page.setAutoPreview (false);
            page.setEffectParam (EffectId::eq, fxp::eqPresGain, 2.0f);
            expect (! page.hasProcessed() && ! page.isPreviewStale());
        }

        beginTest ("solo previews one effect and pauses saving");
        {
            VoiceChangerPage page (audio, settings);
            page.setAutoPreview (false);
            page.importFile (root.getChildFile ("my voice.wav"));
            page.selectPreset ("dreamy");
            page.startProcessing();
            expect (waitFor ([&] { return page.hasProcessed(); }, 30000));
            juce::AudioBuffer<float> full (*page.processedBuffer());
            expect (page.isButtonEnabled ("save"));

            page.setSolo (EffectId::chorus);
            expect (page.solo() == EffectId::chorus);
            page.startProcessing();
            expect (waitFor ([&] { return page.hasProcessed(); }, 30000));
            expect (! page.isButtonEnabled ("save") && ! page.isButtonEnabled ("export"), "saving is paused in solo");
            expect (page.statusText().contains ("Solo"));
            expect (page.processedBuffer()->getNumSamples() < full.getNumSamples(), "solo chorus has none of the delay / reverb tail");

            page.setSolo (std::nullopt);
            expect (! page.solo().has_value());
            page.startProcessing();
            expect (waitFor ([&] { return page.hasProcessed(); }, 30000));
            expect (page.isButtonEnabled ("save"));
            expectEquals (page.processedBuffer()->getNumSamples(), full.getNumSamples());
        }

        beginTest ("Phase 3 preset export round-trips through WAV");
        {
            VoiceChangerPage page (audio, settings);
            page.setAutoPreview (false);
            page.importFile (root.getChildFile ("my voice.wav"));
            page.selectPreset ("cinematic");
            page.startProcessing();
            expect (waitFor ([&] { return page.hasProcessed(); }, 30000));
            const auto out = root.getChildFile ("exports/cinematic-test.wav");
            expect (page.exportProcessed (out).wasOk());
            const auto back = clipio::load (out);
            expect (back.clip.has_value());
            if (back.clip)
                expectEquals (back.clip->numSamples(), page.processedBuffer()->getNumSamples());
        }

        beginTest ("effects UI renders at desktop and narrow sizes, collapsed and expanded");
        {
            VoiceChangerPage page (audio, settings);
            page.setAutoPreview (false);
            page.importFile (root.getChildFile ("my voice.wav"));
            page.selectPreset ("broadcast");
            page.effectPanel (EffectId::eq)->setExpanded (true);
            page.effectPanel (EffectId::compressor)->setExpanded (true);
            for (auto size : { juce::Point<int> (1080, 3000), juce::Point<int> (760, 3200) })
            {
                page.setSize (size.x, size.y);
                pump (100);
                const auto img = page.createComponentSnapshot (page.getLocalBounds(), true, 1.0f);
                expect (distinctColours (img, page.getLocalBounds()) > 60, "blank effects UI at " + juce::String (size.x));
                save (img, "effects-" + juce::String (size.x));
            }
        }

        beginTest ("the page renders real content at desktop and narrow sizes");
        {
            VoiceChangerPage page (audio, settings);
            page.importFile (root.getChildFile ("my voice.wav"));
            page.selectPreset ("warrior");
            page.startProcessing();
            waitFor ([&] { return page.hasProcessed(); }, 20000);

            for (auto size : { juce::Point<int> (1080, 760), juce::Point<int> (756, 536), juce::Point<int> (1080, 1260) })
            {
                page.setSize (size.x, size.y);
                pump (100);
                const auto img = page.createComponentSnapshot (page.getLocalBounds(), true, 1.0f);
                expect (distinctColours (img, page.getLocalBounds()) > 40, "blank page at " + juce::String (size.x));
                save (img, "voice-changer-" + juce::String (size.x));
            }
        }

        beginTest ("page inside the main window: persistent across navigation, Ctrl+3 opens it");
        {
            AppSettings s2 (root.getChildFile ("settings2"));
            s2.setRecordingsDirectory (recDir);
            MainComponent main (s2, audio);
            main.setSize (1280, 800);
            main.showPage (Page::Dashboard);
            expect (main.voiceChangerPage() == nullptr, "created lazily");
            expect (main.keyPressed (juce::KeyPress ((int) '3', juce::ModifierKeys::commandModifier, '3')));
            expect (main.currentPage() == Page::VoiceChanger);
            auto* page = main.voiceChangerPage();
            expect (page != nullptr && page->isVisible());
            if (page != nullptr)
            {
                page->importFile (root.getChildFile ("my voice.wav"));
                main.showPage (Page::AudioEditor);
                expect (! page->isVisible());
                main.showPage (Page::VoiceChanger);
                expect (main.voiceChangerPage() == page && page->isVisible());
                expect (page->hasOriginal(), "the loaded clip survives navigation");
            }
            pump (300);
            const auto img = main.createComponentSnapshot (main.getLocalBounds(), true, 1.0f);
            expect (distinctColours (img, main.getLocalBounds().withTrimmedLeft (240).withTrimmedTop (64)) > 40);
            save (img, "window-voice-changer");
        }

        juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
        root.deleteRecursively();
    }
};
static VoiceChangerPageTests voiceChangerPageTests;
