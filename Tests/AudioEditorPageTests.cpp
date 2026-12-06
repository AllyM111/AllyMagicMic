#include <juce_gui_basics/juce_gui_basics.h>
#include <set>
#include "UI/AudioEditorPage.h"
#include "UI/AmmLookAndFeel.h"
#include "App/MainComponent.h"

using namespace amm;

struct AudioEditorPageTests : public juce::UnitTest
{
    AudioEditorPageTests() : juce::UnitTest ("Audio Editor page", "AllyMagicMic") {}

    void expectAt (int line, bool c, const juce::String& m = {}) { expect (c, "line " + juce::String (line) + " " + m); }
#define expect(...) expectAt (__LINE__, __VA_ARGS__)

    static void pump (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }
    static bool waitIdle (AudioEditorPage& p, int timeoutMs = 60000)
    {
        for (int waited = 0; waited < timeoutMs && p.isBusy(); waited += 20)
            pump (20);
        pump (40);
        return ! p.isBusy();
    }
    static juce::AudioBuffer<float> tone (double seconds, double rate = 44100.0, double hz = 220.0, float amp = 0.4f)
    {
        const int n = (int) (seconds * rate);
        juce::AudioBuffer<float> b (1, n);
        for (int i = 0; i < n; ++i)
            b.setSample (0, i, amp * (float) std::sin (2.0 * juce::MathConstants<double>::pi * hz * i / rate));
        return b;
    }
    static bool identical (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b)
    {
        return a.getNumSamples() == b.getNumSamples() && (a.getNumSamples() == 0 || std::memcmp (a.getReadPointer (0), b.getReadPointer (0), sizeof (float) * (size_t) a.getNumSamples()) == 0);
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
    static juce::MouseEvent mouse (juce::Component& c, juce::Point<float> pos, juce::Point<float> downPos, juce::ModifierKeys mods = {}, int clicks = 1, bool dragged = false)
    {
        auto source = juce::Desktop::getInstance().getMainMouseSource();
        return juce::MouseEvent (source, pos, mods, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &c, &c, juce::Time::getCurrentTime(), downPos, juce::Time::getCurrentTime(), clicks, dragged);
    }
    static void dragAcross (EditorWaveform& w, float x0, float x1, juce::ModifierKeys mods = {})
    {
        const juce::Point<float> a (x0, 100.0f), b (x1, 100.0f);
        w.mouseDown (mouse (w, a, a, mods));
        w.mouseDrag (mouse (w, juce::Point<float> ((x0 + x1) * 0.5f, 100.0f), a, mods, 1, true));
        w.mouseDrag (mouse (w, b, a, mods, 1, true));
        w.mouseUp (mouse (w, b, a, mods, 1, true));
    }
    static void clickAt (EditorWaveform& w, float x, juce::ModifierKeys mods = {})
    {
        const juce::Point<float> a (x, 100.0f);
        w.mouseDown (mouse (w, a, a, mods));
        w.mouseUp (mouse (w, a, a, mods));
    }

    void runTest() override
    {
        AmmLookAndFeel laf;
        juce::LookAndFeel::setDefaultLookAndFeel (&laf);
        const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("amm-editor-" + juce::Uuid().toString());
        const auto recDir = root.getChildFile ("Recordings");
        recDir.createDirectory();
        AppSettings settings (root.getChildFile ("settings"));
        settings.setRecordingsDirectory (recDir);
        AudioDeviceService audio (false);

        const auto original = tone (3.0);
        const auto sourceFile = root.getChildFile ("source.wav");
        expect (clipio::writeWav (sourceFile, original, 44100.0, 24).wasOk());
        juce::MemoryBlock sourceBytes; sourceFile.loadFileAsData (sourceBytes);

        beginTest ("nothing loaded: every edit is disabled and explains itself");
        {
            AudioEditorPage page (audio, settings);
            page.setSize (1100, 900);
            for (auto n : { "play", "undo", "redo", "cut", "copy", "paste", "delete", "trim", "silence", "reverse", "fadeIn", "fadeOut", "gain", "normalise", "insert", "effect", "save", "export", "exportSelection", "split" })
                expect (! page.isButtonEnabled (n), n);
            expect (page.isButtonEnabled ("open"));
            expect (page.deleteSelection().isNotEmpty() && page.applyGain (3.0f).isNotEmpty() && page.pasteAtCursor().isNotEmpty());
            expect (page.statusSeverity() == AudioEditorPage::Severity::problem);
            expect (! page.exportWav (root.getChildFile ("none.wav")).wasOk() && ! root.getChildFile ("none.wav").existsAsFile());
            expect (! page.applyEffect ("echo", 1.0f) && ! page.undo());
        }

        beginTest ("opening files: success, missing, garbage, empty; the old clip survives a failed open");
        {
            AudioEditorPage page (audio, settings);
            page.setSize (1100, 900);
            expect (page.openFile (sourceFile).isEmpty());
            expect (page.hasClip() && page.clip().numSamples() == original.getNumSamples());
            expect (std::abs (page.clip().sampleRate() - 44100.0) < 0.5);
            expect (page.readoutText().contains ("Length 0:03.00"), page.readoutText());
            const auto keep = page.clip().audio();
            const auto garbage = root.getChildFile ("garbage.wav");
            garbage.replaceWithText ("this is not audio");
            const auto empty = root.getChildFile ("empty.wav");
            empty.create();
            for (auto f : { root.getChildFile ("missing.wav"), garbage, empty })
            {
                expect (page.openFile (f).isNotEmpty(), f.getFileName());
                expect (page.statusSeverity() == AudioEditorPage::Severity::problem);
                expect (page.clip().audio() == keep, "a failed open changes nothing");
            }
            expect (page.isButtonEnabled ("delete") == false, "no selection yet");
        }

        beginTest ("selection rules: delete/cut/trim/silence need one; gain/fade/reverse default to the whole clip");
        {
            AudioEditorPage page (audio, settings);
            page.setSize (1100, 900);
            page.openFile (sourceFile);
            expect (page.deleteSelection().isNotEmpty() && page.cutSelection().isNotEmpty() && page.trimToSelection().isNotEmpty() && page.silenceSelection().isNotEmpty() && page.copySelection().isNotEmpty());
            expect (! page.clip().canUndo(), "refused edits leave no history");
            expect (! page.isButtonEnabled ("delete") && ! page.isButtonEnabled ("copy"));
            page.setSelection ({ 44100, 88200 });
            expect (page.isButtonEnabled ("delete") && page.isButtonEnabled ("cut") && page.isButtonEnabled ("trim") && page.isButtonEnabled ("silence") && page.isButtonEnabled ("copy") && page.isButtonEnabled ("exportSelection"));
            page.setSelection ({ 88200, 100 });                         // reversed or empty ranges clear the selection... or are normalised
            page.setSelection ({});
            expect (page.applyGain (-6.0f).isEmpty(), "no selection: the whole clip");
            expect (std::abs (page.clip().peak() - 0.4f * 0.5012f) < 0.003f);
            expect (page.fadeIn().isEmpty() && page.fadeOut().isEmpty() && page.reverseSelection().isEmpty());
            expect (std::abs (page.clip().audio()->getSample (0, 0)) < 1e-6f);
        }

        beginTest ("delete, undo, redo restore the audio exactly; cursor and selection follow");
        {
            AudioEditorPage page (audio, settings);
            page.setSize (1100, 900);
            page.openFile (sourceFile);
            const auto before = page.clip().audio();
            page.setSelection ({ 30000, 50000 });
            expect (page.deleteSelection().isEmpty());
            expect (page.clip().numSamples() == original.getNumSamples() - 20000);
            expect (page.selection().isEmpty() && page.cursor() == 30000);
            expect (page.statusText().startsWith ("Deleted"));
            expect (page.isButtonEnabled ("undo") && ! page.isButtonEnabled ("redo"));
            expect (page.undo() && identical (*page.clip().audio(), *before));
            expect (page.isButtonEnabled ("redo"));
            expect (page.redo() && page.clip().numSamples() == original.getNumSamples() - 20000);
            expect (! page.redo());
            expect (page.fileLabelText().contains ("edited"), page.fileLabelText());
        }

        beginTest ("copy, cut and paste");
        {
            AudioEditorPage page (audio, settings);
            page.setSize (1100, 900);
            page.openFile (sourceFile);
            const auto opened = page.clip().audio();
            expect (! page.isButtonEnabled ("paste") && page.pasteAtCursor().isNotEmpty());
            page.setSelection ({ 10000, 14410 });
            expect (page.copySelection().isEmpty() && page.hasClipboard() && page.clip().numSamples() == original.getNumSamples());
            page.setCursor (100000);
            expect (page.pasteAtCursor().isEmpty());
            expect (page.clip().numSamples() == original.getNumSamples() + 4410);
            expect (page.selection() == SampleRange { 100000, 104410 }, "the pasted part is selected");
            page.setSelection ({ 0, 4410 });
            expect (page.cutSelection().isEmpty() && page.clip().numSamples() == original.getNumSamples());
            expect (page.pasteAtCursor().isEmpty() && page.clip().numSamples() == original.getNumSamples() + 4410, "paste after cut");
            while (page.undo()) {}
            expect (identical (*page.clip().audio(), *opened), "undo everything returns exactly what was opened");
        }

        beginTest ("trim, silence, insert silence, normalise, going over 0 dB warns");
        {
            AudioEditorPage page (audio, settings);
            page.setSize (1100, 900);
            page.openFile (sourceFile);
            page.setSelection ({ 44100, 88200 });
            expect (page.silenceSelection().isEmpty() && juce::exactlyEqual (page.clip().audio()->getMagnitude (0, 44100, 44100), 0.0f));
            page.setSelection ({});
            page.setCursor (22050);
            expect (page.insertSilenceAtCursor (0.5).isEmpty() && page.clip().numSamples() == original.getNumSamples() + 22050);
            expect (page.insertSilenceAtCursor (0.0).isNotEmpty() && page.insertSilenceAtCursor (std::nan ("")).isNotEmpty());
            page.setSelection ({});
            expect (page.normalise (-1.0f).isEmpty());
            expect (std::abs (page.clip().peak() - 0.8913f) < 0.002f && page.statusSeverity() == AudioEditorPage::Severity::good);
            expect (page.applyGain (12.0f).isEmpty());
            expect (page.clip().peak() > 1.0f);
            expect (page.statusSeverity() == AudioEditorPage::Severity::warning && page.statusText().contains ("clip"), page.statusText());
            expect (page.peakText().contains ("clip"), page.peakText());
            expect (page.applyGain (99.0f).isNotEmpty(), "silly gain is refused");
            page.setSelection ({ 1000, 3000 });
            expect (page.trimToSelection().isEmpty() && page.clip().numSamples() == 2000);
            expect (page.trimToSelection().isNotEmpty() || page.selection().isEmpty());
        }

        beginTest ("voice effect on a selection: only that part changes, tails are cut, undo restores, cancel changes nothing");
        {
            AudioEditorPage page (audio, settings);
            page.setSize (1100, 900);
            page.openFile (sourceFile);
            const auto before = page.clip().audio();
            page.setSelection ({ 44100, 88200 });
            expect (page.applyEffect ("echo", 1.0f));
            expect (page.isBusy() && ! page.applyEffect ("echo", 1.0f), "one effect at a time");
            expect (! page.isButtonEnabled ("delete") && ! page.isButtonEnabled ("save") && ! page.isButtonEnabled ("open") && page.isButtonEnabled ("cancelEffect"));
            expect (page.deleteSelection().isNotEmpty(), "edits are refused while it runs");
            expect (waitIdle (page));
            expect (page.clip().numSamples() == before->getNumSamples(), "length is unchanged");
            const auto& a = *page.clip().audio();
            bool outsideSame = true;
            for (int i = 0; i < 44100 && outsideSame; ++i) outsideSame = juce::exactlyEqual (a.getSample (0, i), before->getSample (0, i));
            for (int i = 88200; i < a.getNumSamples() && outsideSame; ++i) outsideSame = juce::exactlyEqual (a.getSample (0, i), before->getSample (0, i));
            expect (outsideSame, "audio outside the selection is bit-identical");
            double diff = 0;
            for (int i = 44100; i < 88200; ++i) diff += std::abs (a.getSample (0, i) - before->getSample (0, i));
            expect (diff > 10.0, "the selection really changed: " + juce::String (diff));
            expect (page.clip().undoLabel().startsWith ("Effect") && page.statusText().contains ("tails"), page.statusText());
            expect (page.undo() && identical (*page.clip().audio(), *before));

            page.setSelection ({});
            expect (page.applyEffect ("deep", 1.0f));
            page.cancelEffect();
            expect (waitIdle (page));
            const bool changed = ! identical (*page.clip().audio(), *before);
            expect (changed == (page.clip().undoDepth() == 1), "either it finished or nothing changed");
            expect (! page.applyEffect ("no-such-preset", 1.0f));
            page.setSelection ({ 10, 20 });
            expect (! page.applyEffect ("echo", 1.0f), "too-short selections are refused");
        }

        beginTest ("closing the page while an effect runs is safe");
        {
            auto page = std::make_unique<AudioEditorPage> (audio, settings);
            page->setSize (1100, 900);
            page->openClip (tone (20.0), 44100.0, "long");
            page->applyEffect ("deep", 1.0f);
            pump (100);
            page.reset();
            pump (300);
            expect (true);
        }

        beginTest ("saving never touches the original; export, export selection, split");
        {
            AudioEditorPage page (audio, settings);
            page.setSize (1100, 900);
            page.openFile (sourceFile);
            page.setSelection ({ 0, 44100 });
            page.deleteSelection();
            expect (page.statusText().isNotEmpty());
            juce::File saved;
            expect (page.saveToRecordings (&saved).wasOk());
            expect (saved.getFileName().contains ("(edited)") && saved.getParentDirectory() == recDir, saved.getFileName());
            auto loaded = clipio::load (saved);
            expect (loaded.clip.has_value() && std::abs (loaded.clip->seconds() - 2.0) < 0.001);
            juce::MemoryBlock nowBytes; sourceFile.loadFileAsData (nowBytes);
            expect (nowBytes == sourceBytes, "the opened file is byte-for-byte unchanged");
            expect (! page.fileLabelText().contains ("edited, not saved"), "saving clears the unsaved marker");

            page.setSelection ({ 1000, 5000 });
            const auto sel = root.getChildFile ("out/selection.wav");
            expect (page.exportSelection (sel).wasOk());
            auto ls = clipio::load (sel);
            expect (ls.clip.has_value() && ls.clip->numSamples() == 4000);
            page.setSelection ({});
            expect (! page.exportSelection (root.getChildFile ("none2.wav")).wasOk() && ! root.getChildFile ("none2.wav").existsAsFile());
            expect (! page.exportWav (juce::File ("/proc/not/writable.wav")).wasOk());

            page.setCursor (0);
            expect (! page.splitAtCursor().wasOk() && ! page.isButtonEnabled ("split"), "splitting at the very start is refused");
            page.setCursor (50000);
            expect (page.isButtonEnabled ("split"));
            std::vector<juce::File> parts;
            expect (page.splitAtCursor (&parts).wasOk() && parts.size() == 2);
            if (parts.size() == 2)
            {
                auto p1 = clipio::load (parts[0]), p2 = clipio::load (parts[1]);
                expect (p1.clip.has_value() && p2.clip.has_value());
                if (p1.clip.has_value() && p2.clip.has_value())
                {
                    expect (p1.clip->numSamples() == 50000 && p1.clip->numSamples() + p2.clip->numSamples() == page.clip().numSamples());
                    expect (std::abs (p2.clip->audio.getSample (0, 0) - page.clip().audio()->getSample (0, 50000)) < 1e-4f);
                }
            }
            expect (page.clip().numSamples() == original.getNumSamples() - 44100, "splitting does not change the clip");
        }

        beginTest ("recent recordings are listed newest first and open");
        {
            AudioEditorPage page (audio, settings);
            const auto older = recDir.getChildFile ("older.wav");
            const auto newer = recDir.getChildFile ("newer.wav");
            clipio::writeWav (older, tone (0.2), 44100.0, 16);
            older.setLastModificationTime (juce::Time::getCurrentTime() - juce::RelativeTime::hours (5));
            clipio::writeWav (newer, tone (0.3), 44100.0, 16);
            const auto list = page.recentRecordings();
            expect (list.size() >= 2 && list.indexOf (newer) < list.indexOf (older));
            expect (page.openFile (newer).isEmpty() && std::abs (page.clip().seconds() - 0.3) < 0.01);
        }

        beginTest ("waveform: coordinates, zoom, scroll limits, selection by mouse");
        {
            AudioEditorPage page (audio, settings);
            page.setSize (1100, 900);
            page.openFile (sourceFile);
            auto& w = page.view();
            w.setSize (900, 200);
            expect (std::abs (w.viewStart()) < 0.5 && std::abs (w.viewLength() - original.getNumSamples()) < 1.0);
            const auto x = w.xForSample (66150.0);
            expect (std::abs ((double) w.sampleAtX (x) - 66150.0) < w.samplesPerPixel() + 1.0, "x and sample round-trip");
            w.zoom (4.0);
            expect (std::abs (w.viewLength() - original.getNumSamples() / 4.0) < 2.0);
            w.setView (-5000.0, 1.0e12);
            expect (w.viewStart() >= 0.0 && w.viewLength() <= original.getNumSamples());
            w.setView (1.0e12, 5000.0);
            expect (w.viewStart() + w.viewLength() <= original.getNumSamples() + 1.0);
            for (int i = 0; i < 40; ++i) w.zoom (2.0);
            expect (w.viewLength() >= 16.0, "zoom stops at sample level");
            w.zoom (std::nan (""));
            w.zoom (-1.0);
            w.zoomToFit();
            expect (std::abs (w.viewLength() - original.getNumSamples()) < 1.0);

            dragAcross (w, w.xForSample (20000.0), w.xForSample (40000.0));
            expect (std::abs ((double) w.selection().start - 20000.0) < w.samplesPerPixel() * 2 && std::abs ((double) w.selection().end - 40000.0) < w.samplesPerPixel() * 2);
            dragAcross (w, w.xForSample (60000.0), w.xForSample (50000.0));          // dragging backwards
            expect (w.selection().start < w.selection().end && w.selection().start < 52000);
            dragAcross (w, w.xForSample (60000.0), -500.0f);                          // dragging far outside the component clamps
            expect (w.selection().start == 0);
            clickAt (w, w.xForSample (70000.0));
            expect (! w.hasSelection() && std::abs ((double) w.cursor() - 70000.0) < w.samplesPerPixel() * 2);
            expect (std::abs (page.player().position() * 44100.0 - 70000.0) < w.samplesPerPixel() * 2 + 2, "clicking moves the play position");
            w.setSelection ({ 20000, 30000 });
            clickAt (w, w.xForSample (80000.0), juce::ModifierKeys (juce::ModifierKeys::shiftModifier));
            expect (w.selection().start == 20000 && w.selection().end > 70000, "shift-click extends");
            w.mouseDoubleClick (mouse (w, { 100.0f, 100.0f }, { 100.0f, 100.0f }, {}, 2));
            expect (w.selection() == SampleRange { 0, original.getNumSamples() }, "double-click selects all");
            w.mouseWheelMove (mouse (w, { 400.0f, 100.0f }, { 400.0f, 100.0f }, juce::ModifierKeys (juce::ModifierKeys::ctrlModifier)), juce::MouseWheelDetails { 0.0f, 0.5f, false, false, false });
            expect (w.viewLength() < original.getNumSamples(), "Ctrl+wheel zooms in");
        }

        beginTest ("keyboard shortcuts: space, delete, undo/redo, select all, copy/paste");
        {
            AudioEditorPage page (audio, settings);
            page.setSize (1100, 900);
            page.openFile (sourceFile);
            const auto ctrl = juce::ModifierKeys::ctrlModifier;
            expect (page.keyPressed (juce::KeyPress ('a', juce::ModifierKeys (ctrl), 'a')));
            expect (page.selection() == SampleRange { 0, original.getNumSamples() });
            page.setSelection ({ 1000, 2000 });
            expect (page.keyPressed (juce::KeyPress (juce::KeyPress::deleteKey)));
            expect (page.clip().numSamples() == original.getNumSamples() - 1000);
            expect (page.keyPressed (juce::KeyPress ('z', juce::ModifierKeys (ctrl), 'z')) && page.clip().numSamples() == original.getNumSamples());
            expect (page.keyPressed (juce::KeyPress ('y', juce::ModifierKeys (ctrl), 'y')) && page.clip().numSamples() == original.getNumSamples() - 1000);
            page.setSelection ({ 0, 500 });
            expect (page.keyPressed (juce::KeyPress ('c', juce::ModifierKeys (ctrl), 'c')) && page.hasClipboard());
            expect (page.keyPressed (juce::KeyPress ('v', juce::ModifierKeys (ctrl), 'v')));
            expect (! page.keyPressed (juce::KeyPress ('q')));
        }

        beginTest ("playback: play from the cursor, play selection stops at its end, hiding pauses");
        {
            AudioEditorPage page (audio, settings);
            page.setSize (1100, 900);
            page.setVisible (true);
            page.openFile (sourceFile);
            page.player().prepareWithoutDevice (44100.0, 512);
            auto pull = [&] (double seconds)
            {
                juce::AudioBuffer<float> out (2, 512);
                juce::AudioSourceChannelInfo info (&out, 0, 512);
                for (int i = 0; i < (int) (seconds * 44100.0 / 512.0); ++i) { page.player().source().getNextAudioBlock (info); }
            };
            page.setSelection ({ 44100, 66150 });                       // 0.5 s
            page.playSelection();
            expect (page.player().isPlaying());
            pull (0.8);
            pump (150);
            expect (! page.player().isPlaying(), "stopped at the end of the selection");
            expect (std::abs ((double) page.cursor() - 66150.0) < 44100.0 * 0.1, juce::String (page.cursor()));
            page.setSelection ({});
            page.setCursor (0);
            page.play();
            expect (page.player().isPlaying());
            page.setVisible (false);
            expect (! page.player().isPlaying());
            page.setVisible (true);
            page.play();
            page.deleteSelection();     // refused (no selection) but must not break playback state
            page.setSelection ({ 100, 200 });
            page.deleteSelection();
            expect (! page.player().isPlaying(), "editing pauses playback");
        }

        beginTest ("dropping a file opens it; two files are not accepted");
        {
            AudioEditorPage page (audio, settings);
            expect (page.isInterestedInFileDrag (juce::StringArray (sourceFile.getFullPathName())));
            expect (! page.isInterestedInFileDrag ({ "a.wav", "b.wav" }));
            page.filesDropped (juce::StringArray (sourceFile.getFullPathName()), 0, 0);
            expect (page.hasClip() && page.clip().numSamples() == original.getNumSamples());
        }

        beginTest ("long clips draw quickly at every zoom level");
        {
            AudioEditorPage page (audio, settings);
            page.setSize (1100, 900);
            page.openClip (tone (600.0, 44100.0), 44100.0, "ten minutes");
            auto& w = page.view();
            w.setSize (900, 200);
            const auto start = juce::Time::getMillisecondCounter();
            for (double z : { 1.0, 50.0, 5000.0, 100000.0 })
            {
                w.zoomToFit();
                w.zoom (z, 300.0 * 44100.0);
                const auto img = w.createComponentSnapshot (w.getLocalBounds(), true, 1.0f);
                expect (distinctColours (img, w.getLocalBounds()) > 5, "zoom " + juce::String (z));
            }
            expect (juce::Time::getMillisecondCounter() - start < 8000);
        }

        beginTest ("renders with audio, a selection and zoomed in; Ctrl+5 opens it inside the window");
        {
            AudioEditorPage page (audio, settings);
            page.setSize (1100, 1100);
            page.openFile (sourceFile);
            page.setSelection ({ 30000, 80000 });
            page.setCursor (30000);
            pump (100);
            auto img = page.createComponentSnapshot (page.getLocalBounds(), true, 1.0f);
            expect (distinctColours (img, page.getLocalBounds()) > 40);
            save (img, "audio-editor");

            AppSettings s2 (root.getChildFile ("settings2"));
            s2.setRecordingsDirectory (recDir);
            MainComponent main (s2, audio);
            main.setSize (1280, 900);
            expect (main.audioEditorPage() == nullptr);
            expect (main.keyPressed (juce::KeyPress ((int) '5', juce::ModifierKeys::commandModifier, '5')));
            expect (main.currentPage() == Page::AudioEditor);
            auto* ed = main.audioEditorPage();
            expect (ed != nullptr && ed->isVisible());
            if (ed != nullptr)
            {
                ed->openFile (sourceFile);
                ed->setSelection ({ 1000, 9000 });
                main.showPage (Page::Dashboard);
                expect (! ed->isVisible());
                main.showPage (Page::AudioEditor);
                expect (main.audioEditorPage() == ed && ed->hasClip() && ed->selection() == SampleRange { 1000, 9000 }, "the work survives navigation");
            }
            pump (200);
            save (main.createComponentSnapshot (main.getLocalBounds(), true, 1.0f), "window-audio-editor");
        }

        juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
        root.deleteRecursively();
    }
};
static AudioEditorPageTests audioEditorPageTests;
