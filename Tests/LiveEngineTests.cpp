#include <juce_audio_basics/juce_audio_basics.h>
#include <atomic>
#include <cstdlib>
#include <new>
#include <thread>
#include "Live/LiveEngine.h"
#include "Effects/VoiceProcessor.h"
#include "Effects/VoicePreset.h"
#include "Audio/ClipIO.h"

// ---- allocation counter: every heap allocation made by a thread is counted in that thread -----------------------
namespace { thread_local long long gAllocations = 0; }
void* operator new (std::size_t n)   { ++gAllocations; if (void* p = std::malloc (n != 0 ? n : 1)) return p; throw std::bad_alloc(); }
void* operator new[] (std::size_t n) { ++gAllocations; if (void* p = std::malloc (n != 0 ? n : 1)) return p; throw std::bad_alloc(); }
void operator delete (void* p) noexcept { std::free (p); }
void operator delete[] (void* p) noexcept { std::free (p); }
void operator delete (void* p, std::size_t) noexcept { std::free (p); }
void operator delete[] (void* p, std::size_t) noexcept { std::free (p); }

using namespace amm;

namespace
{
constexpr double sr = 44100.0;
const float ceilingGain = juce::Decibels::decibelsToGain (LiveEngine::ceilingDb) + 1.0e-4f;

std::vector<float> sine (int n, float amp, double f = 220.0, double rate = sr)
{
    std::vector<float> v ((size_t) n);
    for (int i = 0; i < n; ++i)
        v[(size_t) i] = amp * (float) std::sin (2.0 * juce::MathConstants<double>::pi * f * i / rate);
    return v;
}

std::vector<float> speechLike (double seconds, float level)
{
    const int n = (int) (seconds * sr);
    std::vector<float> v ((size_t) n);
    juce::Random rng (11);
    for (int i = 0; i < n; ++i)
    {
        const double t = i / sr;
        const double env = std::fmod (t, 0.8) < 0.5 ? (0.5 + 0.5 * std::sin (2.0 * juce::MathConstants<double>::pi * 3.0 * t)) : 0.0;
        double x = 0.0;
        for (int h = 1; h <= 12; ++h)
            x += std::exp (-std::pow ((140.0 * h - 700.0) / 600.0, 2.0)) * std::sin (2.0 * juce::MathConstants<double>::pi * 140.0 * h * t) / (double) h;
        v[(size_t) i] = (float) (level * env * x * 1.6 + 0.003 * (rng.nextFloat() * 2.0f - 1.0f));
    }
    return v;
}

// Pushes `in` through the engine's real audio callback in blocks and returns output channel 0.
std::vector<float> run (LiveEngine& e, const std::vector<float>& in, int block, int numOut = 2)
{
    std::vector<float> out (in.size(), 0.0f);
    juce::AudioBuffer<float> o ((size_t) numOut == 0 ? 1 : numOut, block);
    std::vector<float*> outPtrs ((size_t) numOut);
    for (size_t pos = 0; pos < in.size(); pos += (size_t) block)
    {
        const int n = (int) juce::jmin ((size_t) block, in.size() - pos);
        o.clear();
        for (int c = 0; c < numOut; ++c) outPtrs[(size_t) c] = o.getWritePointer (c);
        const float* inPtr[1] = { in.data() + pos };
        e.audioDeviceIOCallbackWithContext (inPtr, 1, outPtrs.data(), numOut, n, {});
        if (numOut > 0)
            std::copy (o.getReadPointer (0), o.getReadPointer (0) + n, out.begin() + (long) pos);
    }
    return out;
}

float maxAbs (const std::vector<float>& v, size_t from = 0, size_t to = (size_t) -1)
{
    float m = 0.0f;
    for (size_t i = from; i < juce::jmin (to, v.size()); ++i) m = juce::jmax (m, std::abs (v[i]));
    return m;
}

bool finite (const std::vector<float>& v) { for (float x : v) if (! std::isfinite (x)) return false; return true; }

struct Rig
{
    LiveEngine e;
    explicit Rig (double rate = sr, bool monitorOn = true)
    {
        e.prepareWithoutDevice (rate, true);
        e.setRunning (true);
        e.setMonitorEnabled (monitorOn);
        e.service();
    }
};

EffectsSettings gentleChain()
{
    EffectsSettings s;
    s.setEnabled (EffectId::eq, true);
    s.set (EffectId::eq, fxp::eqLowGain, 4.0f);
    s.set (EffectId::eq, fxp::eqPresGain, 3.0f);
    s.setEnabled (EffectId::compressor, true);
    s.set (EffectId::compressor, fxp::compThreshold, -24.0f);
    s.set (EffectId::compressor, fxp::compRatio, 3.0f);
    s.setEnabled (EffectId::distortion, true);
    s.set (EffectId::distortion, fxp::distWet, 30.0f);
    s.set (EffectId::distortion, fxp::distDry, 70.0f);
    s.setEnabled (EffectId::chorus, true);
    s.setEnabled (EffectId::delay, true);
    s.setEnabled (EffectId::reverb, true);
    return s;
}
}

struct LiveEngineTests : public juce::UnitTest
{
    LiveEngineTests() : juce::UnitTest ("Live engine", "AllyMagicMic") {}

    void runTest() override
    {
        const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("amm-live-" + juce::Uuid().toString());

        beginTest ("without effects the monitor is a bit-exact pass-through; off, stopped and no-input give silence");
        {
            Rig r;
            const auto in = speechLike (1.0, 0.3f);
            const auto out = run (r.e, in, 480);
            expect (out == in, "pass-through must not alter the signal");

            r.e.setMonitorEnabled (false);
            expectEquals (maxAbs (run (r.e, in, 480)), 0.0f);
            r.e.setMonitorEnabled (true);
            r.e.setRunning (false);
            expectEquals (maxAbs (run (r.e, in, 480)), 0.0f);
            expect (! r.e.monitorEnabled(), "stopping also switches the monitor off");

            Rig q;
            juce::AudioBuffer<float> o (2, 256); o.setSample (0, 0, 5.0f);
            float* outPtrs[2] = { o.getWritePointer (0), o.getWritePointer (1) };
            q.e.audioDeviceIOCallbackWithContext (nullptr, 0, outPtrs, 2, 256, {});
            expectEquals (o.getMagnitude (0, 256), 0.0f);   // no input channel: silence, outputs cleared
            q.e.audioDeviceIOCallbackWithContext (nullptr, 0, nullptr, 0, 0, {});   // zero outputs, zero samples: no crash
        }

        beginTest ("input gain, monitor volume and mute do what they say; output is protected");
        {
            Rig r;
            const auto in = sine (4410, 0.2f);
            r.e.setInputGainDb (6.0206f);
            auto out = run (r.e, in, 441);
            expectWithinAbsoluteError (maxAbs (out), 0.4f, 0.002f);
            r.e.setInputGainDb (0.0f);
            r.e.setMonitorVolume (0.5f);
            expectWithinAbsoluteError (maxAbs (run (r.e, in, 441)), 0.1f, 0.001f);
            r.e.setMonitorVolume (1.0f);

            r.e.setMuted (true);
            r.e.takeInputPeak();
            out = run (r.e, in, 441);
            expectEquals (maxAbs (out), 0.0f);
            expectWithinAbsoluteError (r.e.takeInputPeak(), 0.2f, 0.002f, "meter shows the microphone even when muted");
            r.e.setMuted (false);

            r.e.setInputGainDb (30.0f);
            expect (! r.e.inputClipped());
            out = run (r.e, sine (4410, 0.5f), 441);
            expect (maxAbs (out) <= ceilingGain, "huge gain must be limited");
            expect (r.e.inputClipped(), "clip lamp");
            r.e.clearClip();
            expect (! r.e.inputClipped());

            r.e.setInputGainDb (1.0e9f);    expectEquals (r.e.inputGainDb(), 36.0f);
            r.e.setInputGainDb (std::numeric_limits<float>::quiet_NaN()); expectEquals (r.e.inputGainDb(), 0.0f);
            r.e.setMonitorVolume (7.0f);    expectEquals (r.e.monitorVolume(), 1.0f);
        }

        beginTest ("hostile microphone data (NaN, infinity, +-1e6) never reaches the output");
        {
            Rig r;
            r.e.setSettings (gentleChain());
            r.e.service();
            auto in = speechLike (0.5, 0.3f);
            in[100] = std::numeric_limits<float>::quiet_NaN();
            in[200] = std::numeric_limits<float>::infinity();
            in[300] = -1.0e6f;
            in[400] = 1.0e6f;
            const auto out = run (r.e, in, 512);
            expect (finite (out));
            expect (maxAbs (out) <= ceilingGain);
        }

        beginTest ("live output equals the offline engine for the same chain (to 1e-5)");
        {
            Rig r;
            const auto chain = gentleChain();
            r.e.setSettings (chain);
            // The live chain has been running since before the first sample (chorus LFO included), so give the offline
            // engine the very same input, lead-in silence and all, and compare sample for sample.
            auto padded = std::vector<float> (480, 0.0f);
            const auto in = speechLike (2.0, 0.12f);
            padded.insert (padded.end(), in.begin(), in.end());
            juce::AudioBuffer<float> inBuf (1, (int) padded.size());
            std::copy (padded.begin(), padded.end(), inBuf.getWritePointer (0));
            const auto offline = VoiceProcessor::process (inBuf, sr, chain);
            const auto live = run (r.e, padded, 480);
            float maxDiff = 0.0f;
            for (size_t i = 441; i < padded.size(); ++i)      // skip the 10 ms crossfade onto the first chain
                maxDiff = juce::jmax (maxDiff, std::abs (live[i] - offline.audio.getSample (0, (int) i)));
            expect (maxDiff < 1.0e-5f, "live vs offline difference " + juce::String (maxDiff));
        }

        beginTest ("result does not depend on the device block size (32 .. 5000, including blocks larger than the engine's)");
        {
            const auto in = speechLike (1.5, 0.12f);
            std::vector<std::vector<float>> outs;
            for (int block : { 32, 480, 4096, 5000 })
            {
                Rig r;
                r.e.setSettings (gentleChain());
                std::vector<float> padded (512, 0.0f);
                padded.insert (padded.end(), in.begin(), in.end());
                const auto o = run (r.e, padded, block);
                outs.emplace_back (o.begin() + 512, o.end());
            }
            for (size_t i = 1; i < outs.size(); ++i)
            {
                float d = 0.0f;
                for (size_t k = 0; k < outs[0].size(); ++k) d = juce::jmax (d, std::abs (outs[0][k] - outs[i][k]));
                expect (d < 1.0e-5f, "block size #" + juce::String ((int) i) + " differs by " + juce::String (d));
            }
        }

        beginTest ("latency is reported, and noise reduction is reported as skipped (not silently ignored)");
        {
            Rig r;
            expectEquals (r.e.chainLatencyMs(), 0.0);
            EffectsSettings s;
            s.setEnabled (EffectId::pitch, true);
            s.set (EffectId::pitch, fxp::pitchSemitones, -3.0f);
            s.setEnabled (EffectId::noiseReduction, true);
            r.e.setSettings (s);
            expectWithinAbsoluteError (r.e.chainLatencyMs(), 1000.0 * 1536 / sr, 0.5);
            expect (r.e.skippedEffects().size() == 1 && r.e.skippedEffects()[0].containsIgnoreCase ("noise"));
            s.setEnabled (EffectId::noiseReduction, false);
            r.e.setSettings (s);
            expect (r.e.skippedEffects().isEmpty());

            // the pitch stage really runs live: a 200 Hz tone comes out near 200 * 2^(-3/12)
            r.e.service();
            r.e.setMonitorVolume (1.0f);
            const auto out = run (r.e, sine ((int) (2 * sr), 0.1f, 200.0), 480);
            int crossings = 0;
            for (size_t i = (size_t) sr; i + 1 < out.size(); ++i)
                if (out[i] < 0.0f && out[i + 1] >= 0.0f) ++crossings;
            expectWithinAbsoluteError ((double) crossings, 200.0 * std::pow (2.0, -3.0 / 12.0), 6.0);

            EffectsSettings off;
            Rig q;
            q.e.setSettings (off);
            expect (q.e.skippedEffects().isEmpty());
        }

        beginTest ("changing settings while audio runs is click-free, even when hammered every block");
        {
            Rig r;
            const auto in = sine ((int) (3 * sr), 0.3f, 220.0);
            // steady sine: biggest sample-to-sample step is 2*pi*f*A/sr
            const float steadyStep = (float) (2.0 * juce::MathConstants<double>::pi * 220.0 * 0.3 / sr);
            std::vector<float> out;
            juce::Random rng (5);
            for (size_t pos = 0; pos < in.size(); pos += 441)
            {
                if ((pos / 441) % 3 == 0)
                {
                    EffectsSettings s;
                    s.setEnabled (EffectId::eq, true);
                    s.set (EffectId::eq, fxp::eqLowGain, rng.nextFloat() * 12.0f - 6.0f);
                    s.setEnabled (EffectId::compressor, rng.nextBool());
                    s.setEnabled (EffectId::chorus, rng.nextBool());
                    r.e.setSettings (s);
                    r.e.service();
                }
                std::vector<float> block (in.begin() + (long) pos, in.begin() + (long) juce::jmin (in.size(), pos + 441));
                const auto o = run (r.e, block, 441);
                out.insert (out.end(), o.begin(), o.end());
            }
            expect (finite (out));
            float worstStep = 0.0f;
            for (size_t i = 1; i < out.size(); ++i)
                worstStep = juce::jmax (worstStep, std::abs (out[i] - out[i - 1]));
            expect (worstStep < steadyStep * 6.0f + 0.01f, "largest step " + juce::String (worstStep) + " vs steady " + juce::String (steadyStep));
            expect (maxAbs (out) <= ceilingGain);
        }

        beginTest ("UI thread edits settings 3000 times while the audio thread runs: no crash, no leak, bounded output");
        {
            Rig r;
            std::atomic<bool> stop { false };
            std::atomic<bool> bad { false };
            std::thread audioThread ([&] {
                const auto in = speechLike (0.2, 0.3f);
                while (! stop.load())
                {
                    const auto o = run (r.e, in, 256);
                    if (! finite (o) || maxAbs (o) > ceilingGain) bad = true;
                }
            });
            juce::Random rng (9);
            for (int i = 0; i < 3000; ++i)
            {
                EffectsSettings s = gentleChain();
                s.set (EffectId::eq, fxp::eqLowGain, rng.nextFloat() * 12.0f - 6.0f);
                s.setEnabled ((EffectId) (1 + rng.nextInt (8)), rng.nextBool());
                r.e.setSettings (s);
                if (i % 10 == 0) r.e.service();
                if (i % 50 == 0) std::this_thread::sleep_for (std::chrono::milliseconds (1));
            }
            stop = true;
            audioThread.join();
            expect (! bad.load(), "output must stay finite and under the ceiling during updates");
            run (r.e, std::vector<float> (4096, 0.0f), 256);   // let the audio thread drain its queue
            r.e.service();
            r.e.service();
            expect (r.e.chainsInFlight() <= 2, "chains in flight: " + juce::String (r.e.chainsInFlight()));
        }

        beginTest ("the audio callback allocates nothing (monitoring, full chain, recording, chain swaps)");
        {
            {   // the counter itself must work, otherwise a result of 0 means nothing
                static volatile const char* sink = nullptr;
                const auto before = gAllocations;
                std::string deliberate (200, 'x');
                sink = deliberate.c_str();
                juce::ignoreUnused (sink);
                expect (gAllocations > before, "allocation counter is not counting");
            }
            Rig r;
            EffectsSettings s = gentleChain();
            s.setEnabled (EffectId::pitch, true);
            s.set (EffectId::pitch, fxp::pitchSemitones, -2.0f);
            s.setEnabled (EffectId::gate, true);
            r.e.setSettings (s);
            expectEquals (r.e.startRecording (dir.getChildFile ("alloc-proc.wav"), dir.getChildFile ("alloc-dry.wav")), juce::String());

            const auto in = speechLike (1.0, 0.2f);
            juce::AudioBuffer<float> o (2, 480);
            float* outPtrs[2] = { o.getWritePointer (0), o.getWritePointer (1) };
            long long total = 0;
            for (int round = 0; round < 3; ++round)
            {
                for (size_t pos = 0; pos + 480 <= in.size(); pos += 480)
                {
                    if (pos == 4800)                        // a chain swap, built outside the measurement
                    {
                        EffectsSettings s2 = s;
                        s2.set (EffectId::eq, fxp::eqLowGain, 2.0f + (float) round);
                        r.e.setSettings (s2);
                    }
                    const float* inPtr[1] = { in.data() + pos };
                    const auto before = gAllocations;
                    r.e.audioDeviceIOCallbackWithContext (inPtr, 1, outPtrs, 2, 480, {});
                    total += gAllocations - before;
                }
                r.e.service();
            }
            expectEquals ((int) total, 0, "heap allocations inside the audio callback");
            r.e.stopRecording();
        }

        beginTest ("feedback guard: a runaway acoustic loop is detected, the monitor is muted, output never exceeds the ceiling");
        {
            Rig r;
            r.e.setMonitorVolume (1.0f);
            const int delay = 2200;                          // 50 ms speaker-to-mic path
            std::vector<float> loop ((size_t) delay, 0.0f);
            juce::Random rng (21);
            size_t w = 0;
            int detectedAtBlock = -1;
            float worst = 0.0f;
            std::vector<float> in (480), out;
            for (int block = 0; block < 600 && detectedAtBlock < 0; ++block)
            {
                for (int i = 0; i < 480; ++i)
                {
                    in[(size_t) i] = loop[w] * 2.0f + 0.001f * (rng.nextFloat() * 2.0f - 1.0f);   // loop gain 2
                    const float* inPtr[1] = { &in[(size_t) i] };
                    juce::ignoreUnused (inPtr);
                    w = (w + 1) % loop.size();
                }
                // process the block, then write the speaker output back into the loop
                w = (w + loop.size() - 480) % loop.size();
                const auto o = run (r.e, in, 480);
                for (int i = 0; i < 480; ++i)
                {
                    loop[w] = o[(size_t) i];
                    w = (w + 1) % loop.size();
                }
                worst = juce::jmax (worst, maxAbs (o));
                if (r.e.feedbackSuspected()) detectedAtBlock = block;
            }
            expect (detectedAtBlock >= 0, "feedback should have been detected");
            expect (detectedAtBlock * 480.0 / sr < 6.0, "detected after " + juce::String (detectedAtBlock * 480.0 / sr, 2) + " s");
            expect (! r.e.monitorEnabled(), "monitor is switched off automatically");
            expect (worst <= ceilingGain);
            expectEquals (maxAbs (run (r.e, std::vector<float> (4800, 0.5f), 480)), 0.0f, "no sound after the guard trips");
            r.e.setMonitorEnabled (true);
            expect (! r.e.feedbackSuspected(), "turning the monitor back on clears the warning");
        }

        beginTest ("feedback guard leaves normal use alone: speech, loud sine with the monitor off, a loud steady note is flagged only while monitoring");
        {
            Rig r;
            run (r.e, speechLike (12.0, 0.5f), 480);
            expect (! r.e.feedbackSuspected() && r.e.monitorEnabled(), "speech must never trip it");

            Rig q (sr, false);
            run (q.e, sine ((int) (5 * sr), 0.6f, 440.0), 480);
            expect (! q.e.feedbackSuspected(), "monitor off: nothing can feed back");
            q.e.setMonitorEnabled (true);
            run (q.e, sine ((int) (3 * sr), 0.6f, 440.0), 480);
            expect (q.e.feedbackSuspected() && ! q.e.monitorEnabled(), "a loud, steady, tone-like signal while monitoring is treated as feedback");
        }

        beginTest ("recording: processed and dry takes are exact, mute silences them, errors are explained");
        {
            Rig r;
            r.e.setSettings (gentleChain());
            r.e.service();
            const auto in = speechLike (2.0, 0.12f);
            const auto pf = dir.getChildFile ("take processed.wav"), df = dir.getChildFile ("take dry.wav");
            expectEquals (r.e.startRecording (pf, df), juce::String());
            expect (r.e.isRecording());
            expect (r.e.startRecording (pf, df).isNotEmpty(), "second start refused");
            const auto out = run (r.e, in, 480);
            expectWithinAbsoluteError (r.e.recordedSeconds(), 2.0, 0.01);
            const auto take = r.e.stopRecording();
            expect (! r.e.isRecording());
            expectWithinAbsoluteError (take.seconds, 2.0, 0.01);
            expectEquals ((int) take.droppedSamples, 0);
            expect (take.processed == pf && take.dry == df);
            expect (r.e.stopRecording().processed == juce::File(), "stop is idempotent");

            const auto p = clipio::load (pf), d = clipio::load (df);
            expect (p.clip.has_value() && d.clip.has_value());
            if (p.clip && d.clip)
            {
                expectEquals (p.clip->numSamples(), (int) in.size());
                expectEquals (d.clip->numSamples(), (int) in.size());
                expectEquals (p.clip->sampleRate, sr);
                float dp = 0.0f, dd = 0.0f;
                for (size_t i = 0; i < in.size(); ++i)
                {
                    dp = juce::jmax (dp, std::abs (p.clip->audio.getSample (0, (int) i) - out[i]));
                    dd = juce::jmax (dd, std::abs (d.clip->audio.getSample (0, (int) i) - in[i]));
                }
                expect (dp < 1.0e-5f, "processed file differs from what was heard by " + juce::String (dp));
                expect (dd < 1.0e-5f, "dry file differs from the microphone by " + juce::String (dd));
            }

            // recording continues when the monitor is off, and mute silences the takes
            r.e.setMonitorEnabled (false);
            r.e.setMuted (true);
            expectEquals (r.e.startRecording (dir.getChildFile ("muted p.wav"), dir.getChildFile ("muted d.wav")), juce::String());
            const auto silent = run (r.e, in, 480);
            expectEquals (maxAbs (silent), 0.0f);
            r.e.stopRecording();
            const auto md = clipio::load (dir.getChildFile ("muted d.wav"));
            expect (md.clip.has_value() && md.clip->audio.getMagnitude (0, md.clip->numSamples()) < 1.0e-6f, "muted take is silent");

            // processed only
            r.e.setMuted (false);
            expectEquals (r.e.startRecording (dir.getChildFile ("only p.wav"), juce::File()), juce::String());
            run (r.e, in, 480);
            r.e.stopRecording();
            expect (dir.getChildFile ("only p.wav").existsAsFile());

            // errors
            const auto blocker = dir.getChildFile ("blocker");
            blocker.replaceWithText ("x");
            expect (r.e.startRecording (blocker.getChildFile ("a/b.wav"), juce::File()).isNotEmpty());
            expect (! r.e.isRecording());
            r.e.setRunning (false);
            expect (r.e.startRecording (dir.getChildFile ("x.wav"), juce::File()).containsIgnoreCase ("start"));
            Rig n;
            n.e.prepareWithoutDevice (sr, false);
            expect (n.e.startRecording (dir.getChildFile ("y.wav"), juce::File()).containsIgnoreCase ("microphone"));
            expect (! dir.getChildFile ("y.wav").exists());
        }

        beginTest ("recording survives the device disappearing, and the engine being destroyed mid-take");
        {
            const auto f = dir.getChildFile ("lost.wav");
            {
                Rig r;
                expectEquals (r.e.startRecording (f, juce::File()), juce::String());
                run (r.e, sine (4410, 0.3f), 441);
                r.e.audioDeviceStopped();
                expect (! r.e.isRecording() && ! r.e.hasInput());
                const auto clip = clipio::load (f);
                expect (clip.clip.has_value() && clip.clip->numSamples() == 4410, "what was captured is kept");
            }
            const auto g = dir.getChildFile ("destroyed.wav");
            {
                Rig r;
                expectEquals (r.e.startRecording (g, juce::File()), juce::String());
                run (r.e, sine (8820, 0.3f), 441);
            }
            const auto clip = clipio::load (g);
            expect (clip.clip.has_value() && clip.clip->numSamples() == 8820);
        }

        beginTest ("meters and scope report the real signal");
        {
            Rig r;
            r.e.takeInputPeak(); r.e.takeOutputPeak();
            run (r.e, sine (44100, 0.25f, 100.0), 441);
            expectWithinAbsoluteError (r.e.takeInputPeak(), 0.25f, 0.002f);
            expectEquals (r.e.takeInputPeak(), 0.0f, "reading the peak resets it");
            expectWithinAbsoluteError (r.e.takeOutputPeak(), 0.25f, 0.002f);

            std::vector<std::pair<float, float>> cols;
            r.e.scope().snapshot (cols);
            expectEquals ((int) cols.size(), LiveScope::columns);
            expectEquals (r.e.scope().samplesPerColumn(), 441);
            // 1 s of audio = 100 columns, the newest ones at the end; everything older is still silent
            float lo = 0.0f, hi = 0.0f;
            for (int i = LiveScope::columns - 100; i < LiveScope::columns; ++i) { lo = juce::jmin (lo, cols[(size_t) i].first); hi = juce::jmax (hi, cols[(size_t) i].second); }
            expectWithinAbsoluteError (hi, 0.25f, 0.002f);
            expectWithinAbsoluteError (lo, -0.25f, 0.002f);
            for (int i = 0; i < LiveScope::columns - 100; ++i)
                expect (juce::exactlyEqual (cols[(size_t) i].first, 0.0f) && juce::exactlyEqual (cols[(size_t) i].second, 0.0f), "older columns stay empty");

            Rig q (48000.0);
            expectEquals (q.e.scope().samplesPerColumn(), 480);
        }

        dir.deleteRecursively();
    }
};
static LiveEngineTests liveEngineTests;
