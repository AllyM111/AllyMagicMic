#include <juce_audio_basics/juce_audio_basics.h>
#include <thread>
#include "Effects/VoiceProcessor.h"
#include "Effects/VoicePreset.h"
#include "Audio/ClipIO.h"

using namespace amm;

namespace
{
constexpr double sr = 44100.0;
const float ceilingGain = juce::Decibels::decibelsToGain (VoiceProcessor::limiterCeilingDb) + 1.0e-4f;

// Speech-like test signal: voiced bursts (harmonics under a resonance) separated by low-level noise.
juce::AudioBuffer<float> speechLike (double seconds, float level = 0.4f, unsigned seed = 7)
{
    const int n = (int) (seconds * sr);
    juce::AudioBuffer<float> b (1, n);
    juce::Random rng (seed);
    for (int i = 0; i < n; ++i)
    {
        const double t = i / sr;
        const double burst = std::fmod (t, 0.8) < 0.5 ? 1.0 : 0.0;
        const double env = burst * (0.5 + 0.5 * std::sin (2.0 * juce::MathConstants<double>::pi * 3.0 * t));
        double v = 0.0;
        for (int h = 1; h <= 14; ++h)
            v += std::exp (-std::pow ((140.0 * h - 700.0) / 600.0, 2.0)) * std::sin (2.0 * juce::MathConstants<double>::pi * 140.0 * h * t) / (double) h;
        b.setSample (0, i, (float) (level * env * v * 1.6 + 0.004 * (rng.nextFloat() * 2.0f - 1.0f)));
    }
    return b;
}

bool identical (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b, int n)
{
    for (int i = 0; i < n; ++i)
        if (! juce::exactlyEqual (a.getSample (0, i), b.getSample (0, i)))
            return false;
    return true;
}

double rmsDifference (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b)
{
    const int n = juce::jmin (a.getNumSamples(), b.getNumSamples());
    double acc = 0.0;
    for (int i = 0; i < n; ++i)
    {
        const double d = (double) a.getSample (0, i) - (double) b.getSample (0, i);
        acc += d * d;
    }
    return n > 0 ? std::sqrt (acc / n) : 0.0;
}

bool allFinite (const juce::AudioBuffer<float>& b)
{
    for (int i = 0; i < b.getNumSamples(); ++i)
        if (! std::isfinite (b.getSample (0, i)))
            return false;
    return true;
}

EffectsSettings everythingOn()
{
    EffectsSettings s;
    for (int i = 0; i < numEffects; ++i)
        s.setEnabled ((EffectId) i, true);
    s.set (EffectId::pitch, fxp::pitchSemitones, -2.0f);
    return s;
}

EffectsSettings extremes (bool atMax)
{
    EffectsSettings s;
    for (int i = 0; i < numEffects; ++i)
    {
        const auto id = (EffectId) i;
        s.setEnabled (id, true);
        const auto& params = infoFor (id).params;
        for (size_t p = 0; p < params.size(); ++p)
            s.set (id, (int) p, atMax ? params[p].max : params[p].min);
    }
    return s;
}
}

struct EffectChainTests : public juce::UnitTest
{
    EffectChainTests() : juce::UnitTest ("Effects chain", "AllyMagicMic") {}

    void runTest() override
    {
        beginTest ("parameter table is consistent: ranges, defaults, neutral values, unique names");
        {
            juce::StringArray names;
            for (int i = 0; i < numEffects; ++i)
            {
                const auto& info = infoFor ((EffectId) i);
                expect ((int) info.id == i, "table order must match the enum");
                expect (! names.contains (info.name));
                names.add (info.name);
                expect (! info.params.empty());
                for (const auto& p : info.params)
                {
                    const juce::String where = juce::String (info.name) + " / " + p.label;
                    expect (p.min < p.max, where);
                    expect (p.def >= p.min && p.def <= p.max, where + ": default in range");
                    expect (p.neutral >= p.min && p.neutral <= p.max, where + ": neutral in range");
                    expect (p.step > 0.0f, where);
                    expect (juce::String (p.tip).isNotEmpty(), where + ": tooltip");
                    expect (! p.logScale || p.min > 0.0f, where + ": log scale needs a positive minimum");
                }
            }
        }

        beginTest ("settings model: clamping, NaN, reset, defaults");
        {
            EffectsSettings s;
            expect (! s.anyActive());
            s.set (EffectId::compressor, fxp::compRatio, 1.0e9f);
            expectWithinAbsoluteError (s.get (EffectId::compressor, fxp::compRatio), infoFor (EffectId::compressor).params[fxp::compRatio].max, 1.0e-4f);
            s.set (EffectId::compressor, fxp::compRatio, -1.0e9f);
            expectWithinAbsoluteError (s.get (EffectId::compressor, fxp::compRatio), infoFor (EffectId::compressor).params[fxp::compRatio].min, 1.0e-4f);
            s.set (EffectId::compressor, fxp::compRatio, 4.0f);
            s.set (EffectId::compressor, fxp::compRatio, std::numeric_limits<float>::quiet_NaN());
            expectWithinAbsoluteError (s.get (EffectId::compressor, fxp::compRatio), 4.0f, 1.0e-6f, "NaN is ignored");
            s.set (EffectId::compressor, fxp::compRatio, std::numeric_limits<float>::infinity());
            expect (std::isfinite (s.get (EffectId::compressor, fxp::compRatio)));
            s.set (EffectId::compressor, 999, 1.0f);   // out-of-range parameter index must not crash
            expectEquals (s.get (EffectId::compressor, 999), 0.0f);

            s.setEnabled (EffectId::compressor, true);
            s.resetEffect (EffectId::compressor);
            expectWithinAbsoluteError (s.get (EffectId::compressor, fxp::compRatio), infoFor (EffectId::compressor).params[fxp::compRatio].def, 1.0e-6f);
            expect (s.state (EffectId::compressor).enabled, "reset keeps the on/off state");

            s.setBypassed (EffectId::compressor, true);
            expect (s.state (EffectId::compressor).enabled && ! s.isActive (EffectId::compressor), "bypassed = enabled but not active");
            s.resetAll();
            expect (! s.anyActive() && ! s.state (EffectId::compressor).bypassed);
            expect (s == EffectsSettings());
        }

        beginTest ("chain order: pitch stays first, moves are permutations, bounds respected");
        {
            EffectsSettings s;
            expect (s.order[0] == EffectId::pitch);
            expect (! s.move (EffectId::pitch, +1), "the pitch stage cannot be moved");
            expect (! s.move (EffectId::eq, -1), "nothing can move before pitch");
            expect (! s.move (EffectId::reverb, +1), "last stays last");
            expect (s.move (EffectId::eq, +1));
            expectEquals (s.positionOf (EffectId::eq), 2);
            expect (s.move (EffectId::eq, -1) && s.positionOf (EffectId::eq) == 1);
            juce::Random r (3);
            for (int i = 0; i < 200; ++i)
                s.move ((EffectId) r.nextInt (numEffects), r.nextBool() ? 1 : -1);
            std::array<int, numEffects> seen {};
            for (auto id : s.order) ++seen[(size_t) indexOf (id)];
            for (int c : seen) expectEquals (c, 1);
            expect (s.order[0] == EffectId::pitch);
            s.resetAll();
            expect (s == EffectsSettings(), "reset restores the default order");
        }

        beginTest ("order is real: the same effects in a different order sound different");
        {
            const auto in = speechLike (3.0);
            EffectsSettings a;
            a.setEnabled (EffectId::distortion, true);
            a.set (EffectId::distortion, fxp::distDrive, 30.0f);
            a.set (EffectId::distortion, fxp::distWet, 100.0f);
            a.set (EffectId::distortion, fxp::distDry, 0.0f);
            a.setEnabled (EffectId::eq, true);
            a.set (EffectId::eq, fxp::eqLowPass, 1500.0f);
            EffectsSettings b = a;
            // default order has EQ before distortion; move EQ after it
            for (int i = 0; i < 6; ++i) b.move (EffectId::eq, +1);
            expect (b.positionOf (EffectId::eq) > b.positionOf (EffectId::distortion));
            const auto ra = VoiceProcessor::process (in, sr, a);
            const auto rb = VoiceProcessor::process (in, sr, b);
            expect (rmsDifference (ra.audio, rb.audio) > 0.01, "EQ-then-distortion must differ from distortion-then-EQ");
            expect (allFinite (ra.audio) && allFinite (rb.audio));
        }

        beginTest ("whole-chain bypass and 'nothing enabled' are bit-exact");
        {
            const auto in = speechLike (2.0);
            const auto none = VoiceProcessor::process (in, sr, EffectsSettings());
            expectEquals (none.audio.getNumSamples(), in.getNumSamples());
            expect (identical (in, none.audio, in.getNumSamples()));

            auto all = everythingOn();
            for (int i = 0; i < numEffects; ++i) all.setBypassed ((EffectId) i, true);
            const auto byp = VoiceProcessor::process (in, sr, all);
            expectEquals (byp.audio.getNumSamples(), in.getNumSamples());
            expect (identical (in, byp.audio, in.getNumSamples()), "every effect on but bypassed must not touch the audio");
        }

        beginTest ("the original audio is never modified");
        {
            const auto in = speechLike (2.0);
            juce::AudioBuffer<float> copy (in);
            for (const auto& s : { everythingOn(), extremes (true), extremes (false) })
                VoiceProcessor::process (in, sr, s);
            for (const auto& p : presets::all())
                VoiceProcessor::process (in, sr, p.toEffects());
            expect (identical (in, copy, in.getNumSamples()));
            expectEquals (in.getNumChannels(), 1);
        }

        beginTest ("full chain: every effect on is stable, finite, under the ceiling and really processed");
        {
            const auto in = speechLike (4.0, 0.7f);
            const auto res = VoiceProcessor::process (in, sr, everythingOn());
            expect (allFinite (res.audio));
            expect (res.audio.getNumSamples() >= in.getNumSamples());
            expect (res.audio.getMagnitude (0, 0, res.audio.getNumSamples()) <= ceilingGain);
            expect (res.outputPeak <= ceilingGain);
            expect (rmsDifference (in, res.audio) > 0.02, "the chain must change the audio");
            expect (res.audio.getRMSLevel (0, 0, in.getNumSamples()) > 0.01f, "and must not silence it");
        }

        beginTest ("extreme parameter values on every effect, at minimum and at maximum, stay finite and limited");
        {
            const auto in = speechLike (3.0, 0.9f);
            for (bool atMax : { false, true })
            {
                const auto res = VoiceProcessor::process (in, sr, extremes (atMax));
                expect (allFinite (res.audio), atMax ? "max: non-finite output" : "min: non-finite output");
                expect (res.audio.getMagnitude (0, 0, res.audio.getNumSamples()) <= ceilingGain,
                        juce::String (atMax ? "max" : "min") + ": peak " + juce::String (res.audio.getMagnitude (0, 0, res.audio.getNumSamples())));
            }
        }

        beginTest ("hostile input: empty, one sample, NaN, infinity, huge and silent signals");
        {
            const EffectsSettings chain = everythingOn();
            for (int len : { 0, 1, 2, 100 })
            {
                juce::AudioBuffer<float> in (1, len);
                in.clear();
                const auto res = VoiceProcessor::process (in, sr, chain);
                expect (allFinite (res.audio), "len " + juce::String (len));
                expect (res.audio.getNumSamples() >= len);
            }

            auto bad = speechLike (1.5);
            bad.setSample (0, 100, std::numeric_limits<float>::quiet_NaN());
            bad.setSample (0, 5000, std::numeric_limits<float>::infinity());
            bad.setSample (0, 9000, -std::numeric_limits<float>::infinity());
            const auto r1 = VoiceProcessor::process (bad, sr, chain);
            expect (allFinite (r1.audio), "NaN / Inf in the input must not poison the output");
            expect (r1.audio.getMagnitude (0, 0, r1.audio.getNumSamples()) <= ceilingGain);

            auto huge = speechLike (1.5, 80.0f);
            const auto r2 = VoiceProcessor::process (huge, sr, chain);
            expect (allFinite (r2.audio) && r2.audio.getMagnitude (0, 0, r2.audio.getNumSamples()) <= ceilingGain, "huge input is limited");

            juce::AudioBuffer<float> silence (1, (int) (2 * sr));
            silence.clear();
            const auto r3 = VoiceProcessor::process (silence, sr, everythingOn());
            expect (allFinite (r3.audio));
            expect (r3.audio.getMagnitude (0, 0, r3.audio.getNumSamples()) < 0.01f, "silence in, (near) silence out");
        }

        beginTest ("other sample rates");
        {
            for (double rate : { 8000.0, 16000.0, 48000.0, 96000.0 })
            {
                juce::AudioBuffer<float> in (1, (int) (rate * 1.5));
                for (int i = 0; i < in.getNumSamples(); ++i)
                    in.setSample (0, i, 0.3f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 200.0 * i / rate));
                const auto res = VoiceProcessor::process (in, rate, everythingOn());
                expect (allFinite (res.audio), "rate " + juce::String (rate));
                expect (res.audio.getMagnitude (0, 0, res.audio.getNumSamples()) <= ceilingGain);
                expect (res.outputPeak > 0.01f);
            }
        }

        beginTest ("presets: all sixteen configure the real chain");
        {
            expectEquals ((int) presets::all().size(), 16);
            for (const char* id : { "natural", "deep", "warrior", "bright", "radio", "telephone",
                                    "clean", "studio", "podcast", "warm", "broadcast", "echo", "dreamy", "cinematic", "distorted", "custom" })
                expect (presets::findById (id) != nullptr, juce::String ("missing preset ") + id);

            const auto in = speechLike (3.0);
            for (const auto& p : presets::all())
            {
                const auto fx = p.toEffects();
                const auto res = VoiceProcessor::process (in, sr, fx);
                expect (allFinite (res.audio), p.name);
                expect (res.audio.getMagnitude (0, 0, res.audio.getNumSamples()) <= ceilingGain, p.name + " over ceiling");

                const bool neutral = p.id == "natural" || p.id == "custom";
                if (neutral)
                {
                    expect (! fx.anyActive(), p.name + " must be a true no-op");
                    expect (identical (in, res.audio, in.getNumSamples()), p.name);
                }
                else
                {
                    expect (fx.anyActive(), p.name + " must switch something on");
                    expect (p.summary() != "no processing", p.name + " summary");
                    expect (rmsDifference (in, res.audio) > 0.005, p.name + " must audibly change the audio, difference "
                                                                   + juce::String (rmsDifference (in, res.audio), 4));
                }

                // intensity 0 is a bypass for every preset
                const auto zero = VoiceProcessor::process (in, sr, fx.atIntensity (0.0f));
                expect (identical (in, zero.audio, in.getNumSamples()), p.name + " at 0 %");
            }
        }

        beginTest ("presets differ from each other where their design differs");
        {
            const auto in = speechLike (3.0);
            const auto a = VoiceProcessor::process (in, sr, presets::findById ("distorted")->toEffects());
            const auto b = VoiceProcessor::process (in, sr, presets::findById ("warm")->toEffects());
            const auto c = VoiceProcessor::process (in, sr, presets::findById ("dreamy")->toEffects());
            expect (rmsDifference (a.audio, b.audio) > 0.01);
            expect (rmsDifference (b.audio, c.audio) > 0.01);
            expect (c.audio.getNumSamples() > in.getNumSamples(), "dreamy has a long tail");
        }

        beginTest ("intensity scales smoothly between bypass and full effect");
        {
            const auto in = speechLike (3.0);
            const auto fx = presets::findById ("broadcast")->toEffects();
            double last = -1.0;
            for (float t : { 0.0f, 0.25f, 0.5f, 0.75f, 1.0f })
            {
                const auto res = VoiceProcessor::process (in, sr, fx.atIntensity (t));
                const double d = rmsDifference (in, res.audio);
                expect (d >= last - 1.0e-3, "difference should grow with intensity at " + juce::String (t));
                last = d;
            }
            expect (last > 0.01);
        }

        beginTest ("tails: reverb and delay extend the output, others keep the exact length");
        {
            const auto in = speechLike (2.0);
            EffectsSettings rev; rev.setEnabled (EffectId::reverb, true); rev.set (EffectId::reverb, fxp::revWet, 40.0f);
            EffectsSettings del; del.setEnabled (EffectId::delay, true);  del.set (EffectId::delay, fxp::delWet, 40.0f);
            EffectsSettings cmp; cmp.setEnabled (EffectId::compressor, true); cmp.set (EffectId::compressor, fxp::compRatio, 4.0f);
            expect (VoiceProcessor::tailSeconds (rev) > 0.0 && VoiceProcessor::tailSeconds (del) > 0.0);
            expect (VoiceProcessor::process (in, sr, rev).audio.getNumSamples() > in.getNumSamples());
            expect (VoiceProcessor::process (in, sr, del).audio.getNumSamples() > in.getNumSamples());
            expectEquals (VoiceProcessor::process (in, sr, cmp).audio.getNumSamples(), in.getNumSamples());
            expectEquals (VoiceProcessor::tailSeconds (EffectsSettings()), 0.0);
        }

        beginTest ("cancellation: before start, mid-way from another thread, and progress ends at 1");
        {
            const auto in = speechLike (20.0);
            std::atomic<bool> cancelNow { true };
            expect (VoiceProcessor::process (in, sr, everythingOn(), &cancelNow).cancelled);

            std::atomic<bool> cancelLater { false };
            std::atomic<float> progressSeen { 0.0f };
            ProcessedAudio result;
            std::thread worker ([&] {
                result = VoiceProcessor::process (in, sr, everythingOn(), &cancelLater, [&] (float p) { progressSeen = p; });
            });
            while (progressSeen.load() < 0.05f && ! result.cancelled)
                std::this_thread::sleep_for (std::chrono::milliseconds (5));
            cancelLater = true;
            worker.join();
            expect (result.cancelled || progressSeen.load() >= 0.99f, "a job is either cancelled or finished");

            float last = 0.0f; bool monotonic = true;
            VoiceProcessor::process (speechLike (2.0), sr, everythingOn(), nullptr, [&] (float p) { monotonic = monotonic && p >= last - 1.0e-6f; last = p; });
            expect (monotonic);
            expectWithinAbsoluteError (last, 1.0f, 1.0e-5f);
        }

        beginTest ("thread safety: concurrent jobs sharing one input give identical, independent results");
        {
            const auto shared = std::make_shared<const juce::AudioBuffer<float>> (speechLike (3.0));
            const auto fx = presets::findById ("studio")->toEffects();
            const auto reference = VoiceProcessor::process (*shared, sr, fx);

            std::vector<ProcessedAudio> results (4);
            std::vector<std::thread> threads;
            for (size_t t = 0; t < results.size(); ++t)
                threads.emplace_back ([&, t] {
                    // every thread edits its own private copy of the settings while the others run
                    EffectsSettings mine = fx;
                    mine.set (EffectId::eq, fxp::eqLowGain, 0.0f);
                    mine.set (EffectId::eq, fxp::eqLowGain, fx.get (EffectId::eq, fxp::eqLowGain));
                    results[t] = VoiceProcessor::process (*shared, sr, mine);
                });
            for (auto& t : threads) t.join();
            for (auto& r : results)
            {
                expectEquals (r.audio.getNumSamples(), reference.audio.getNumSamples());
                expect (identical (r.audio, reference.audio, reference.audio.getNumSamples()), "results must not depend on thread timing");
            }
        }

        beginTest ("processed chain exports to WAV and reads back sample-accurately");
        {
            const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("amm-chain-" + juce::Uuid().toString());
            const auto in = speechLike (2.0);
            const auto res = VoiceProcessor::process (in, sr, presets::findById ("cinematic")->toEffects());
            const auto file = dir.getChildFile ("cinematic.wav");
            expect (clipio::writeWav (file, res.audio, sr, 24).wasOk());
            const auto back = clipio::load (file);
            expect (back.clip.has_value());
            if (back.clip)
            {
                expectEquals (back.clip->numSamples(), res.audio.getNumSamples());
                float maxDiff = 0.0f;
                for (int i = 0; i < res.audio.getNumSamples(); ++i)
                    maxDiff = juce::jmax (maxDiff, std::abs (res.audio.getSample (0, i) - back.clip->audio.getSample (0, i)));
                expect (maxDiff < 1.0e-5f, "difference " + juce::String (maxDiff));
            }
            dir.deleteRecursively();
        }
    }
};
static EffectChainTests effectChainTests;
