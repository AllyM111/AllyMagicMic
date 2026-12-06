#include <juce_audio_formats/juce_audio_formats.h>
#include "Audio/ClipIO.h"

using namespace amm;

struct ClipIoTests : public juce::UnitTest
{
    ClipIoTests() : juce::UnitTest ("Clip import / export", "AllyMagicMic") {}

    static juce::AudioBuffer<float> sine (int n, double rate, double f = 440.0, float a = 0.5f)
    {
        juce::AudioBuffer<float> b (1, n);
        for (int i = 0; i < n; ++i)
            b.setSample (0, i, a * (float) std::sin (2.0 * juce::MathConstants<double>::pi * f * i / rate));
        return b;
    }

    void runTest() override
    {
        const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("amm-io-" + juce::Uuid().toString());
        dir.createDirectory();

        beginTest ("24-bit WAV round trip keeps rate, length and samples");
        {
            const auto in = sine (48000, 48000.0);
            const auto f = dir.getChildFile ("tone.wav");
            expect (clipio::writeWav (f, in, 48000.0, 24).wasOk());
            const auto r = clipio::load (f);
            expect (r.clip.has_value(), r.error);
            if (r.clip)
            {
                expectEquals (r.clip->sampleRate, 48000.0);
                expectEquals (r.clip->numSamples(), 48000);
                expectEquals (r.clip->name, juce::String ("tone"));
                float maxDiff = 0.0f;
                for (int i = 0; i < 48000; ++i)
                    maxDiff = juce::jmax (maxDiff, std::abs (in.getSample (0, i) - r.clip->audio.getSample (0, i)));
                expect (maxDiff < 1.0e-5f, "max difference " + juce::String (maxDiff));
            }
        }

        beginTest ("16-bit export is accurate to 16 bits");
        {
            const auto in = sine (22050, 22050.0);
            const auto f = dir.getChildFile ("tone16.wav");
            expect (clipio::writeWav (f, in, 22050.0, 16).wasOk());
            const auto r = clipio::load (f);
            expect (r.clip.has_value());
            if (r.clip)
            {
                expectEquals (r.clip->sampleRate, 22050.0);
                float maxDiff = 0.0f;
                for (int i = 0; i < 22050; ++i)
                    maxDiff = juce::jmax (maxDiff, std::abs (in.getSample (0, i) - r.clip->audio.getSample (0, i)));
                expect (maxDiff < 1.0e-4f);
            }
        }

        beginTest ("stereo files are mixed down to mono");
        {
            const auto f = dir.getChildFile ("stereo.wav");
            {
                juce::WavAudioFormat wav;
                std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (new juce::FileOutputStream (f), 44100.0, 2, 16, {}, 0));
                juce::AudioBuffer<float> st (2, 1000);
                for (int i = 0; i < 1000; ++i) { st.setSample (0, i, 0.5f); st.setSample (1, i, -0.1f); }
                w->writeFromAudioSampleBuffer (st, 0, 1000);
            }
            const auto r = clipio::load (f);
            expect (r.clip.has_value());
            if (r.clip)
            {
                expectEquals (r.clip->audio.getNumChannels(), 1);
                expectWithinAbsoluteError (r.clip->audio.getSample (0, 500), 0.2f, 0.001f);
            }
        }

        beginTest ("bad input gives a readable error, never a crash");
        {
            expect (! clipio::load (dir.getChildFile ("missing.wav")).clip.has_value());
            expect (clipio::load (dir.getChildFile ("missing.wav")).error.isNotEmpty());

            const auto junk = dir.getChildFile ("junk.wav");
            junk.replaceWithText ("this is not audio");
            const auto r = clipio::load (junk);
            expect (! r.clip.has_value());
            expect (r.error.contains ("junk.wav"));

            const auto empty = dir.getChildFile ("empty.wav");
            empty.create();
            expect (! clipio::load (empty).clip.has_value());

            const auto truncated = dir.getChildFile ("trunc.wav");
            expect (clipio::writeWav (truncated, sine (20000, 44100.0), 44100.0).wasOk());
            {
                juce::MemoryBlock mb;
                truncated.loadFileAsData (mb);
                truncated.replaceWithData (mb.getData(), mb.getSize() / 2);
            }
            const auto t = clipio::load (truncated);   // either a shorter clip or an error, but no crash
            expect (t.clip.has_value() || t.error.isNotEmpty());
        }

        beginTest ("export errors are reported and never leave stray files");
        {
            expect (clipio::writeWav (dir.getChildFile ("x.wav"), juce::AudioBuffer<float> (1, 0), 44100.0).failed());

            // parent "folder" is actually a file -> cannot be created
            const auto blocker = dir.getChildFile ("blocker");
            blocker.replaceWithText ("x");
            expect (clipio::writeWav (blocker.getChildFile ("out.wav"), sine (100, 44100.0), 44100.0).failed());

            for (const auto& f : dir.findChildFiles (juce::File::findFiles, false, "*.tmp"))
                expect (false, "stray temp file " + f.getFileName());
        }

        beginTest ("overwriting replaces the old file");
        {
            const auto f = dir.getChildFile ("over.wav");
            expect (clipio::writeWav (f, sine (1000, 44100.0), 44100.0).wasOk());
            expect (clipio::writeWav (f, sine (3000, 44100.0), 44100.0).wasOk());
            expectEquals (clipio::load (f).clip->numSamples(), 3000);
        }

        beginTest ("file names are made safe and unique");
        {
            expect (! clipio::safeName ("a/b:c*d?.wav").containsAnyOf ("/:*?\\"));
            expectEquals (clipio::safeName ("   "), juce::String ("audio"));
            const auto a = clipio::uniqueFile (dir, "take");
            a.create();
            const auto b = clipio::uniqueFile (dir, "take");
            expect (a != b);
            expect (! b.exists());
        }

        dir.deleteRecursively();
    }
};
static ClipIoTests clipIoTests;
