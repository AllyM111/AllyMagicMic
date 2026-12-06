#include "Recording/Recorder.h"
#include "Playback/ClipPlayer.h"
#include "Audio/ClipIO.h"

using namespace amm;

struct RecorderPlayerTests : public juce::UnitTest
{
    RecorderPlayerTests() : juce::UnitTest ("Recorder and player", "AllyMagicMic") {}

    // Feeds `blocks` blocks of a sine to the recorder's real audio callback.
    static int feed (Recorder& rec, int blocks, int blockSize, float amp, int channels = 1)
    {
        juce::AudioBuffer<float> in (channels, blockSize), out (2, blockSize);
        std::vector<const float*> inPtrs ((size_t) channels);
        float* outPtrs[2] = { out.getWritePointer (0), out.getWritePointer (1) };
        int written = 0;
        for (int b = 0; b < blocks; ++b)
        {
            for (int c = 0; c < channels; ++c)
                for (int i = 0; i < blockSize; ++i)
                    in.setSample (c, i, amp * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 300.0 * (written + i) / 48000.0));
            for (int c = 0; c < channels; ++c) inPtrs[(size_t) c] = in.getReadPointer (c);
            out.applyGain (0.0f);
            out.setSample (0, 0, 9.0f);   // garbage the recorder must clear
            rec.audioDeviceIOCallbackWithContext (inPtrs.data(), channels, outPtrs, 2, blockSize, {});
            if (out.getMagnitude (0, 0, blockSize) > 0.0f)
                return -1;
            written += blockSize;
        }
        return written;
    }

    void runTest() override
    {
        const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("amm-rec-" + juce::Uuid().toString());

        beginTest ("recording writes exactly the samples it was given");
        {
            Recorder rec;
            rec.prepareWithoutDevice (48000.0, true);
            expect (! rec.isRecording());
            const auto file = dir.getChildFile ("take.wav");
            expectEquals (rec.start (file), juce::String());
            expect (rec.isRecording());
            expect (rec.start (file).isNotEmpty(), "second start must be refused");

            const int fed = feed (rec, 200, 480, 0.4f);
            expectEquals (fed, 96000, "recorder must clear the output buffers");
            expectWithinAbsoluteError (rec.elapsedSeconds(), 2.0, 0.001);
            expectWithinAbsoluteError (rec.takePeak(), 0.4f, 0.01f);
            expectEquals (rec.takePeak(), 0.0f, "peak is reset after reading");

            expectEquals ((int) rec.droppedSamples(), 0);
            const auto done = rec.stop();
            expect (done == file);
            expect (! rec.isRecording());
            expect (rec.stop() == juce::File(), "stop is idempotent");

            const auto r = clipio::load (file);
            expect (r.clip.has_value(), r.error);
            if (r.clip)
            {
                expectEquals (r.clip->numSamples(), 96000);
                expectEquals (r.clip->sampleRate, 48000.0);
                expectWithinAbsoluteError (r.clip->audio.getMagnitude (0, 0, 96000), 0.4f, 0.01f);
            }
        }

        beginTest ("only the first channel of a multi-channel input is recorded");
        {
            Recorder rec;
            rec.prepareWithoutDevice (48000.0, true);
            const auto file = dir.getChildFile ("multi.wav");
            expectEquals (rec.start (file), juce::String());
            feed (rec, 10, 480, 0.3f, 2);
            rec.stop();
            const auto r = clipio::load (file);
            expect (r.clip.has_value() && r.clip->numSamples() == 4800);
        }

        beginTest ("no microphone: start is refused with a clear message");
        {
            Recorder rec;
            rec.prepareWithoutDevice (48000.0, false);
            const auto msg = rec.start (dir.getChildFile ("never.wav"));
            expect (msg.containsIgnoreCase ("microphone"), msg);
            expect (! rec.isRecording());
            expect (! dir.getChildFile ("never.wav").exists());
            expectEquals (feed (rec, 3, 256, 0.5f), 768);   // callback with no recording is harmless
        }

        beginTest ("unwritable location is refused");
        {
            Recorder rec;
            rec.prepareWithoutDevice (48000.0, true);
            const auto blocker = dir.getChildFile ("blocker");
            blocker.replaceWithText ("x");
            expect (rec.start (blocker.getChildFile ("sub/take.wav")).isNotEmpty());
            expect (! rec.isRecording());
        }

        beginTest ("device disappearing mid-recording keeps what was captured");
        {
            Recorder rec;
            rec.prepareWithoutDevice (48000.0, true);
            const auto file = dir.getChildFile ("interrupted.wav");
            expectEquals (rec.start (file), juce::String());
            feed (rec, 20, 480, 0.3f);
            rec.audioDeviceStopped();
            expect (! rec.isRecording());
            expect (rec.wasInterrupted());
            expect (! rec.hasInput());
            const auto r = clipio::load (file);
            expect (r.clip.has_value() && r.clip->numSamples() == 9600);
            // a later normal recording clears the flag
            rec.prepareWithoutDevice (48000.0, true);
            expectEquals (rec.start (dir.getChildFile ("again.wav")), juce::String());
            expect (! rec.wasInterrupted());
            rec.stop();
        }

        beginTest ("destroying the recorder while recording still finalises the file");
        {
            const auto file = dir.getChildFile ("destroyed.wav");
            {
                Recorder rec;
                rec.prepareWithoutDevice (44100.0, true);
                expectEquals (rec.start (file), juce::String());
                feed (rec, 10, 441, 0.3f);
            }
            const auto r = clipio::load (file);
            expect (r.clip.has_value() && r.clip->numSamples() == 4410);
        }

        beginTest ("player renders the clip, resamples to the device rate, then finishes");
        {
            ClipPlayer player;
            player.prepareWithoutDevice (48000.0, 512);

            auto mono = std::make_shared<juce::AudioBuffer<float>> (1, 22050);   // 1 s at 22.05 kHz
            for (int i = 0; i < 22050; ++i)
                mono->setSample (0, i, 0.5f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 440.0 * i / 22050.0));
            player.setClip (mono, 22050.0);
            expectWithinAbsoluteError (player.length(), 1.0, 1.0e-6);
            expect (! player.isPlaying());

            juce::AudioBuffer<float> out (2, 512);
            const juce::AudioSourceChannelInfo info (&out, 0, 512);

            // not playing -> silence
            out.setSize (2, 512); out.clear();
            player.source().getNextAudioBlock (info);
            expectEquals (out.getMagnitude (0, 512), 0.0f);

            player.play();
            expect (player.isPlaying());
            int total = 0; float peak = 0.0f; bool channelsEqual = true;
            for (int i = 0; i < 200 && ! player.hasFinished(); ++i)
            {
                out.clear();
                player.source().getNextAudioBlock (info);
                peak = juce::jmax (peak, out.getMagnitude (0, 512));
                for (int s = 0; s < 512; ++s)
                    channelsEqual = channelsEqual && juce::exactlyEqual (out.getSample (0, s), out.getSample (1, s));
                total += 512;
            }
            expect (peak > 0.3f && peak < 0.6f, "peak " + juce::String (peak));
            expect (channelsEqual, "mono clip plays equally on both channels");
            expect (total >= 47000 && total <= 49500, "rendered " + juce::String (total) + " samples for a 1 s clip");
            expect (player.hasFinished());

            player.stop();
            expectWithinAbsoluteError (player.position(), 0.0, 1.0e-6);
            player.setPosition (0.5);
            expectWithinAbsoluteError (player.position(), 0.5, 0.02);
            player.setPosition (99.0);
            expect (player.position() <= 1.0 + 1.0e-6, "seek is clamped to the clip");

            // swapping clips keeps the player usable; clearing leaves silence
            player.setClip (nullptr, 0.0);
            expectEquals (player.length(), 0.0);
            player.play();
            expect (! player.isPlaying());
        }

        dir.deleteRecursively();
    }
};
static RecorderPlayerTests recorderPlayerTests;
