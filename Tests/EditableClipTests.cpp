#include <juce_core/juce_core.h>
#include "Editor/EditableClip.h"

using namespace amm;

struct EditableClipTests : public juce::UnitTest
{
    EditableClipTests() : juce::UnitTest ("Editable clip", "AllyMagicMic") {}

    static juce::AudioBuffer<float> sine (int n, double rate = 44100.0, double hz = 440.0, float amp = 0.5f)
    {
        juce::AudioBuffer<float> b (1, n);
        for (int i = 0; i < n; ++i)
            b.setSample (0, i, amp * (float) std::sin (2.0 * juce::MathConstants<double>::pi * hz * i / rate));
        return b;
    }
    static juce::AudioBuffer<float> constant (int n, float v)
    {
        juce::AudioBuffer<float> b (1, n);
        for (int i = 0; i < n; ++i) b.setSample (0, i, v);
        return b;
    }
    static bool same (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b)
    {
        if (a.getNumSamples() != b.getNumSamples()) return false;
        return a.getNumSamples() == 0 || std::memcmp (a.getReadPointer (0), b.getReadPointer (0), sizeof (float) * (size_t) a.getNumSamples()) == 0;
    }
    static bool sameRegion (const juce::AudioBuffer<float>& a, int aStart, const juce::AudioBuffer<float>& b, int bStart, int n)
    {
        for (int i = 0; i < n; ++i)
            if (! juce::exactlyEqual (a.getSample (0, aStart + i), b.getSample (0, bStart + i))) return false;
        return true;
    }

    void expectAt (int line, bool c, const juce::String& m = {}) { expect (c, "line " + juce::String (line) + " " + m); }
#define expect(...) expectAt (__LINE__, __VA_ARGS__)
    void runTest() override
    {
        const int N = 44100;

        beginTest ("empty editor and invalid ranges change nothing");
        {
            EditableClip c;
            expect (! c.hasClip() && c.numSamples() == 0 && ! c.canUndo());
            expect (c.deleteRange ({ 0, 10 }).failed());
            expect (c.insertSilence (0, 10).failed());
            expect (c.paste (0, sine (10), 44100.0).failed());
            c.load (sine (N), 44100.0, "tone");
            const auto before = c.audio();
            for (auto r : { SampleRange { -1, 10 }, SampleRange { 0, N + 1 }, SampleRange { 20, 10 }, SampleRange { 5, 5 } })
            {
                expect (c.deleteRange (r).failed());
                expect (c.silence (r).failed());
                expect (c.keepOnly (r).failed());
                expect (c.gain (r, 3.0f).failed());
                expect (c.reverse (r).failed());
                expect (c.fade (r, true, FadeShape::linear).failed());
            }
            expect (c.deleteRange ({ 0, N }).failed(), "deleting everything is refused");
            expect (c.keepOnly ({ 0, N }).failed());
            expect (c.audio() == before && ! c.canUndo() && ! c.isModified(), "a refused edit leaves no trace");
            expect (c.deleteRange ({ 0, N }).getErrorMessage().isNotEmpty());
        }

        beginTest ("delete closes the gap; trim keeps exactly the selection");
        {
            EditableClip c;
            const auto src = sine (N);
            c.load (src, 44100.0, "tone");
            expect (c.deleteRange ({ 10000, 20000 }).wasOk());
            expect (c.numSamples() == N - 10000);
            expect (sameRegion (*c.audio(), 0, src, 0, 10000 - 100), "before the join is untouched");
            expect (sameRegion (*c.audio(), 10000 + 100, src, 20000 + 100, N - 20000 - 100), "after the join is untouched");
            expect (c.isModified() && c.canUndo());

            EditableClip t;
            t.load (src, 44100.0, "tone");
            expect (t.keepOnly ({ 5000, 9000 }).wasOk());
            expect (t.numSamples() == 4000 && sameRegion (*t.audio(), 0, src, 5000, 4000), "trim is exact, no smoothing");
        }

        beginTest ("joins never click: a hard jump is removed, a continuous join is untouched");
        {
            EditableClip c;
            auto b = constant (20000, 0.5f);
            for (int i = 10000; i < 20000; ++i) b.setSample (0, i, -0.5f);
            c.load (b, 44100.0, "step");
            expect (c.deleteRange ({ 5000, 10000 }).wasOk());      // 0.5 joins -0.5 ... a full-scale jump
            const auto& a = *c.audio();
            float maxStep = 0.0f;
            for (int i = 1; i < a.getNumSamples(); ++i) maxStep = juce::jmax (maxStep, std::abs (a.getSample (0, i) - a.getSample (0, i - 1)));
            expect (maxStep < 0.02f, "largest sample-to-sample step: " + juce::String (maxStep));
            expect (a.getMagnitude (0, 0, 4000) > 0.49f && a.getMagnitude (0, 8000, 5000) > 0.49f, "the correction is local");

            EditableClip s;
            s.load (sine (N), 44100.0, "tone");
            const int period = 100;                                  // 44100 / 441 is not integral for 440 Hz; use a 441 Hz tone
            auto exact = sine (N, 44100.0, 441.0);
            s.load (exact, 44100.0, "tone");
            expect (s.deleteRange ({ 1000, 1000 + period * 5 }).wasOk());
            {
                float worst = 0.0f;
                for (int i = 0; i < 3000; ++i)
                    worst = juce::jmax (worst, std::abs (s.audio()->getSample (0, i) - exact.getSample (0, i < 1000 ? i : i + period * 5)));
                expect (worst < 1.0e-4f, "deleting whole periods leaves a continuous wave unchanged, worst difference " + juce::String (worst));
            }
        }

        beginTest ("silence, insert silence, paste (same and different sample rate)");
        {
            EditableClip c;
            const auto src = sine (N);
            c.load (src, 44100.0, "tone");
            expect (c.silence ({ 100, 200 }).wasOk());
            expect (juce::exactlyEqual (c.audio()->getMagnitude (0, 100, 100), 0.0f) && sameRegion (*c.audio(), 0, src, 0, 100) && sameRegion (*c.audio(), 200, src, 200, N - 200));
            c.load (src, 44100.0, "tone");
            expect (c.insertSilence (1000, 500).wasOk());
            expect (c.numSamples() == N + 500 && juce::exactlyEqual (c.audio()->getMagnitude (0, 1000, 500), 0.0f));
            expect (sameRegion (*c.audio(), 1500, src, 1000, N - 1000));
            expect (c.insertSilence (0, 0).failed() && c.insertSilence (-5, 10).failed() && c.insertSilence (N + 501, 10).failed());
            expect (c.insertSilence (c.numSamples(), 100).wasOk(), "inserting at the very end is allowed");

            c.load (src, 44100.0, "tone");
            const auto piece = c.copy ({ 2000, 3000 });
            expect (piece.getNumSamples() == 1000);
            expect (c.paste (5000, piece, 44100.0).wasOk());
            expect (c.numSamples() == N + 1000);
            expect (sameRegion (*c.audio(), 5000 + 100, piece, 100, 800), "pasted audio is in place");

            c.load (src, 44100.0, "tone");
            expect (c.paste (0, sine (22050, 22050.0), 22050.0).wasOk());
            expect (c.numSamples() == N + 44100, "audio at half the sample rate is converted, so it lasts the same time");
            expect (c.paste (0, juce::AudioBuffer<float>(), 44100.0).failed());
        }

        beginTest ("fades: shape, range, and only inside the range");
        {
            EditableClip c;
            c.load (constant (10000, 1.0f), 44100.0, "ones");
            expect (c.fade ({ 1000, 3000 }, true, FadeShape::linear).wasOk());
            const auto& a = *c.audio();
            expect (juce::exactlyEqual (a.getSample (0, 999), 1.0f) && juce::exactlyEqual (a.getSample (0, 3000), 1.0f));
            expect (juce::exactlyEqual (a.getSample (0, 1000), 0.0f) && std::abs (a.getSample (0, 2999) - 1.0f) < 1e-6f);
            expect (std::abs (a.getSample (0, 2000) - 0.5f) < 0.01f);
            for (int i = 1001; i < 3000; ++i) expect (a.getSample (0, i) >= a.getSample (0, i - 1));
            expect (c.fade ({ 5000, 7000 }, false, FadeShape::smooth).wasOk());
            expect (juce::exactlyEqual (c.audio()->getSample (0, 5000), 1.0f) && std::abs (c.audio()->getSample (0, 6999)) < 1e-6f);
            expect (std::abs (c.audio()->getSample (0, 6000) - 0.5f) < 0.01f);
            expect (c.fade ({ 100, 101 }, true, FadeShape::linear).wasOk(), "a one-sample fade is harmless");
        }

        beginTest ("gain, normalise, reverse");
        {
            EditableClip c;
            const auto src = sine (N, 44100.0, 440.0, 0.25f);
            c.load (src, 44100.0, "quiet");
            expect (c.gain ({ 0, N }, 6.0206f).wasOk());
            expect (std::abs (c.peak() - 0.5f) < 0.002f);
            expect (c.gain ({ 0, N }, 100.0f).failed() && c.gain ({ 0, N }, std::nanf ("")).failed() && c.gain ({ 0, N }, -80.0f).failed());
            expect (c.gain ({ 0, 100 }, 36.0f).wasOk());
            expect (c.peak() > 1.0f, "gain may exceed full scale; the page warns about it");

            c.load (src, 44100.0, "quiet");
            expect (c.normalize ({}, -1.0f).wasOk());
            expect (std::abs (c.peak() - juce::Decibels::decibelsToGain (-1.0f)) < 1e-4f);
            c.load (src, 44100.0, "quiet");
            expect (c.normalize ({ 0, 1000 }, 0.0f).wasOk());
            expect (c.peak ({ 1000, N }) <= 0.2501f, "outside the range is untouched");
            expect (c.normalize ({}, 3.0f).failed() && c.normalize ({}, -90.0f).failed());
            c.load (constant (1000, 0.0f), 44100.0, "silent");
            expect (c.normalize ({}, -1.0f).failed(), "silence cannot be normalised");
            auto bad = constant (1000, 0.1f); bad.setSample (0, 5, std::nanf (""));
            c.load (bad, 44100.0, "nan");
            expect (c.normalize ({}, -1.0f).failed(), "invalid audio is refused");

            c.load (src, 44100.0, "tone");
            expect (c.reverse ({ 1000, 2000 }).wasOk());
            expect (juce::exactlyEqual (c.audio()->getSample (0, 1000), src.getSample (0, 1999)));
            expect (sameRegion (*c.audio(), 0, src, 0, 1000) && sameRegion (*c.audio(), 2000, src, 2000, N - 2000));
            expect (c.reverse ({ 1000, 2000 }).wasOk());
            expect (same (*c.audio(), src), "reversing twice restores the audio exactly");
        }

        beginTest ("replace requires the same length");
        {
            EditableClip c;
            c.load (sine (N), 44100.0, "tone");
            expect (c.replace ({ 0, 100 }, sine (99), "x").failed());
            expect (c.replace ({ 0, 100 }, constant (100, 0.25f), "Effect").wasOk());
            expect (c.undoLabel() == "Effect");
        }

        beginTest ("undo/redo: exact, ordered, labelled, redo is cleared by a new edit");
        {
            EditableClip c;
            const auto src = sine (N);
            c.load (src, 44100.0, "tone");
            expect (! c.undo() && ! c.redo());
            c.deleteRange ({ 100, 200 });
            c.gain ({ 0, 1000 }, -6.0f);
            c.reverse ({ 500, 900 });
            const auto finalAudio = c.audio();
            expect (c.undoDepth() == 3 && c.undoLabel() == "Reverse");
            expect (c.historyLabels()[0] == "Delete");
            expect (c.undo() && c.undoLabel().startsWith ("Gain") && c.redoLabel() == "Reverse");
            expect (c.undo() && c.undo() && ! c.undo());
            expect (same (*c.audio(), src), "undo all returns the original exactly");
            expect (! c.isModified());
            expect (c.redo() && c.redo() && c.redo() && ! c.redo());
            expect (c.audio() == finalAudio, "redo all returns the very same audio");
            c.undo();
            c.silence ({ 0, 10 });
            expect (! c.canRedo(), "a new edit clears redo");
        }

        beginTest ("modified flag follows saves and undo");
        {
            EditableClip c;
            c.load (sine (1000), 44100.0, "tone");
            expect (! c.isModified());
            c.silence ({ 0, 10 });
            expect (c.isModified());
            c.markSaved();
            expect (! c.isModified());
            c.silence ({ 20, 30 });
            expect (c.isModified());
            c.undo();
            expect (! c.isModified(), "back at the saved state");
            c.undo();
            expect (c.isModified(), "before the saved state is modified again");
            c.redo();
            expect (! c.isModified());
        }

        beginTest ("history is limited by memory and says so");
        {
            EditableClip c;
            c.load (sine (100000), 44100.0, "tone");
            c.setMaxHistoryBytes (100000 * 4 * 3 + 10);      // three steps of this clip
            for (int i = 0; i < 10; ++i) c.silence ({ i * 10, i * 10 + 5 });
            expect (c.undoDepth() <= 3 && c.undoDepth() >= 2, juce::String (c.undoDepth()));
            expect (c.historyTrimmed());
            expect (c.historyBytes() <= 100000 * 4 * 3 + 10);
            int n = 0; while (c.undo()) ++n;
            expect (n == c.undoDepth() + n && n <= 3);
            expect (c.audio() != nullptr);
        }

        beginTest ("random edits then undo everything restores the original exactly");
        {
            juce::Random rnd (1234);
            for (int round = 0; round < 20; ++round)
            {
                EditableClip c;
                const auto src = sine (20000 + rnd.nextInt (20000), 44100.0, 200.0 + rnd.nextInt (800));
                c.load (src, 44100.0, "tone");
                int applied = 0;
                for (int step = 0; step < 25; ++step)
                {
                    const int n = (int) c.numSamples();
                    int a = rnd.nextInt (n), b = rnd.nextInt (n);
                    if (a > b) std::swap (a, b);
                    SampleRange r { a, b };
                    juce::Result res = juce::Result::ok();
                    switch (rnd.nextInt (9))
                    {
                        case 0: res = c.deleteRange (r); break;
                        case 1: res = c.silence (r); break;
                        case 2: res = c.fade (r, rnd.nextBool(), rnd.nextBool() ? FadeShape::linear : FadeShape::smooth); break;
                        case 3: res = c.gain (r, (float) rnd.nextInt (20) - 10.0f); break;
                        case 4: res = c.reverse (r); break;
                        case 5: res = c.keepOnly (r); break;
                        case 6: res = c.insertSilence (a, 1 + rnd.nextInt (3000)); break;
                        case 7: res = c.paste (a, c.copy (r), 44100.0); break;
                        default: res = c.normalize (r, -3.0f); break;
                    }
                    applied += res.wasOk() ? 1 : 0;
                    if (c.numSamples() < 50) break;
                }
                expect (c.undoDepth() == applied);
                while (c.undo()) {}
                expect (same (*c.audio(), src), "round " + juce::String (round));
            }
        }

        beginTest ("copy returns the exact range; peak of a range");
        {
            EditableClip c;
            const auto src = sine (N);
            c.load (src, 44100.0, "tone");
            expect (same (c.copy ({ 10, 20 }), [&] { juce::AudioBuffer<float> b (1, 10); b.copyFrom (0, 0, src, 0, 10, 10); return b; }()));
            expect (c.copy ({ 20, 10 }).getNumSamples() == 0 && c.copy ({ 0, N + 5 }).getNumSamples() == 0);
            expect (c.peak ({ 0, 0 }) > 0.4f, "an empty range means the whole clip");
            expect (c.peak ({ 5, 5 + 1 }) <= 0.5f);
            expect (c.secondsToSample (0.5) == 22050 && c.secondsToSample (-3.0) == 0 && c.secondsToSample (1.0e9) == N && c.secondsToSample (std::nan ("")) == 0);
        }

        beginTest ("a ten-minute clip edits and undoes quickly");
        {
            EditableClip c;
            c.load (sine (44100 * 600), 44100.0, "long");
            const auto start = juce::Time::getMillisecondCounter();
            for (int i = 0; i < 5; ++i)
                expect (c.deleteRange ({ 44100 * 10 * (i + 1), 44100 * 10 * (i + 1) + 44100 }).wasOk());
            while (c.undo()) {}
            const auto took = juce::Time::getMillisecondCounter() - start;
            expect (took < 5000, juce::String ((int) took) + " ms");
        }
    }
};
static EditableClipTests editableClipTests;
