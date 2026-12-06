#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_dsp/juce_dsp.h>
#include <random>
#include "Effects/VoiceProcessor.h"
#include "Effects/EffectProcessors.h"

using namespace amm;
using namespace amm::fxp;

namespace
{
constexpr double sr = 44100.0;
constexpr double twoPi = juce::MathConstants<double>::twoPi;

juce::AudioBuffer<float> sine (double f, double seconds, float amp)
{
    const int n = (int) (seconds * sr);
    juce::AudioBuffer<float> b (1, n);
    for (int i = 0; i < n; ++i)
        b.setSample (0, i, amp * (float) std::sin (twoPi * f * i / sr));
    return b;
}

juce::AudioBuffer<float> noise (double seconds, float rmsLevel, unsigned seed = 1)
{
    std::mt19937 rng (seed);
    std::normal_distribution<float> d (0.0f, rmsLevel);
    juce::AudioBuffer<float> b (1, (int) (seconds * sr));
    for (int i = 0; i < b.getNumSamples(); ++i)
        b.setSample (0, i, d (rng));
    return b;
}

juce::AudioBuffer<float> impulse (double seconds, float amp = 0.5f)
{
    juce::AudioBuffer<float> b (1, (int) (seconds * sr));
    b.clear();
    b.setSample (0, 100, amp);
    return b;
}

// Voiced "speech-like" burst: harmonics of 140 Hz under a broad resonance, with a smooth fade in / out.
juce::AudioBuffer<float> voice (double seconds, float level, double f0 = 140.0)
{
    const int n = (int) (seconds * sr);
    juce::AudioBuffer<float> b (1, n);
    b.clear();
    auto* d = b.getWritePointer (0);
    double sum = 0.0;
    for (int h = 1; h * f0 < 6000.0; ++h)
    {
        const double fr = h * f0, amp = std::exp (-std::pow ((fr - 700.0) / 600.0, 2.0)) + 0.03;
        sum += amp;
        for (int i = 0; i < n; ++i)
            d[i] += (float) (amp * std::sin (twoPi * fr * i / sr));
    }
    b.applyGain (level / (float) (sum * 0.6));
    return b;
}

float rms (const juce::AudioBuffer<float>& b, int from, int len)
{
    len = juce::jmin (len, b.getNumSamples() - from);
    return len > 0 ? b.getRMSLevel (0, from, len) : 0.0f;
}
float db (float lin) { return juce::Decibels::gainToDecibels (lin, -150.0f); }
float rmsDb (const juce::AudioBuffer<float>& b, double fromSec, double lenSec) { return db (rms (b, (int) (fromSec * sr), (int) (lenSec * sr))); }

// Level of one frequency in a buffer, in dB (Goertzel with a Hann window, so strong neighbouring partials do not leak in)
float toneDb (const juce::AudioBuffer<float>& b, double f, int from = 0, int len = -1)
{
    if (len < 0) len = b.getNumSamples() - from;
    len = juce::jmin (len, b.getNumSamples() - from);
    const double w = twoPi * f / sr, coeff = 2.0 * std::cos (w);
    double s1 = 0, s2 = 0;
    for (int i = 0; i < len; ++i)
    {
        const double win = 0.5 - 0.5 * std::cos (twoPi * i / len);
        const double s = b.getSample (0, from + i) * win + coeff * s1 - s2;
        s2 = s1; s1 = s;
    }
    const double power = s1 * s1 + s2 * s2 - coeff * s1 * s2;
    return db ((float) (std::sqrt (juce::jmax (0.0, power)) * 4.0 / len));    // Hann coherent gain 0.5
}

// Power-summed level of a band, in dB (several Goertzel bins)
float bandDb (const juce::AudioBuffer<float>& b, double f0, double f1, int from, int len)
{
    double p = 0;
    int cnt = 0;
    for (double f = f0; f <= f1; f += 150.0, ++cnt)
        p += std::pow (10.0, toneDb (b, f, from, len) / 10.0);
    return (float) (10.0 * std::log10 (p / cnt));
}

ProcessedAudio run (const juce::AudioBuffer<float>& in, const EffectsSettings& fx) { return VoiceProcessor::process (in, sr, fx); }

EffectsSettings only (EffectId id, std::initializer_list<std::pair<int, float>> values = {})
{
    EffectsSettings s;
    s.setEnabled (id, true);
    for (const auto& kv : values) s.set (id, kv.first, kv.second);
    return s;
}

bool identical (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b, float tol = 0.0f)
{
    if (a.getNumSamples() != b.getNumSamples()) return false;
    for (int i = 0; i < a.getNumSamples(); ++i)
        if (std::abs (a.getSample (0, i) - b.getSample (0, i)) > tol) return false;
    return true;
}
bool allFinite (const juce::AudioBuffer<float>& b)
{
    for (int i = 0; i < b.getNumSamples(); ++i) if (! std::isfinite (b.getSample (0, i))) return false;
    return true;
}
}

struct EffectsTests : public juce::UnitTest
{
    EffectsTests() : juce::UnitTest ("Effects DSP", "AllyMagicMic") {}

    void testEq()
    {
        beginTest ("EQ: low shelf, mid band, presence, high shelf and filters move the right frequencies");
        auto probe = [&] (const EffectsSettings& fx, double f)
        {
            const auto in = sine (f, 1.0, 0.1f);
            const auto out = run (in, fx).audio;
            return toneDb (out, f, 8000, 20000) - toneDb (in, f, 8000, 20000);
        };
        auto lowShelf = only (EffectId::eq, { { eqLowGain, 12 }, { eqLowFreq, 200 } });
        expect (probe (lowShelf, 60) > 9.5f && probe (lowShelf, 60) < 12.5f, "low boost at 60 Hz: " + juce::String (probe (lowShelf, 60), 1));
        expect (std::abs (probe (lowShelf, 5000)) < 0.7f, "low shelf leaves 5 kHz alone");

        auto mid = only (EffectId::eq, { { eqMidGain, 10 }, { eqMidFreq, 1000 }, { eqMidQ, 2 } });
        expect (probe (mid, 1000) > 9.0f, "mid boost at its centre");
        expect (std::abs (probe (mid, 200)) < 1.0f && std::abs (probe (mid, 6000)) < 1.0f, "narrow mid band spares far frequencies");
        auto midCut = only (EffectId::eq, { { eqMidGain, -12 }, { eqMidFreq, 1000 }, { eqMidQ, 2 } });
        expect (probe (midCut, 1000) < -10.0f, "mid cut");
        // Q really narrows the band
        auto wide = only (EffectId::eq, { { eqMidGain, 10 }, { eqMidFreq, 1000 }, { eqMidQ, 0.4f } });
        expect (probe (wide, 1700) > probe (mid, 1700) + 2.0f, "lower Q = wider band");

        auto pres = only (EffectId::eq, { { eqPresGain, 8 }, { eqPresFreq, 4000 } });
        expect (probe (pres, 4000) > 7.0f);

        auto high = only (EffectId::eq, { { eqHighGain, -10 }, { eqHighFreq, 6000 } });
        expect (probe (high, 14000) < -8.0f && std::abs (probe (high, 300)) < 0.7f, "high shelf cut");

        auto hp = only (EffectId::eq, { { eqHighPass, 300 } });
        expect (probe (hp, 80) < -15.0f && std::abs (probe (hp, 3000)) < 0.7f, "high-pass");
        auto lp = only (EffectId::eq, { { eqLowPass, 3000 } });
        expect (probe (lp, 12000) < -15.0f && std::abs (probe (lp, 300)) < 0.7f, "low-pass");

        beginTest ("EQ: bypass, disabled and flat settings leave audio bit-identical");
        {
            const auto in = voice (1.0, 0.3f);
            auto fx = only (EffectId::eq, { { eqLowGain, 9 }, { eqPresGain, 6 } });
            fx.setBypassed (EffectId::eq, true);
            expect (identical (run (in, fx).audio, in));
            auto off = fx; off.setBypassed (EffectId::eq, false); off.setEnabled (EffectId::eq, false);
            expect (identical (run (in, off).audio, in));
            expect (identical (run (in, only (EffectId::eq)).audio, in), "enabled but flat is a true no-op");
            expect (! identical (run (in, only (EffectId::eq, { { eqLowGain, 9 } })).audio, in));
        }

        beginTest ("EQ: extreme settings stay stable");
        {
            const auto in = noise (1.0, 0.3f);
            auto fx = only (EffectId::eq, { { eqHighPass, 400 }, { eqLowPass, 2000 }, { eqLowGain, 15 }, { eqMidGain, 15 }, { eqMidQ, 5 },
                                            { eqPresGain, 15 }, { eqPresQ, 5 }, { eqHighGain, 15 }, { eqHighFreq, 16000 }, { eqMidFreq, 5000 } });
            const auto r = run (in, fx);
            expect (allFinite (r.audio));
            expect (r.audio.getMagnitude (0, 0, r.audio.getNumSamples()) <= 0.9f, "limiter keeps the boosted result below the ceiling");
            for (double rate : { 8000.0, 22050.0, 96000.0 })
            {
                juce::AudioBuffer<float> b (1, (int) rate);
                for (int i = 0; i < b.getNumSamples(); ++i) b.setSample (0, i, 0.3f * (float) std::sin (twoPi * 500 * i / rate));
                expect (allFinite (VoiceProcessor::process (b, rate, fx).audio), "rate " + juce::String (rate));
            }
        }
    }

    void testCompressor()
    {
        beginTest ("compressor: steady level follows the static curve (ratio, threshold, makeup)");
        {
            // -8 dBFS peak sine; threshold -20, ratio 4, hard knee: 12 dB over -> 3 dB over, i.e. 9 dB of reduction
            const auto in = sine (500, 1.5, juce::Decibels::decibelsToGain (-8.0f));
            auto fx = only (EffectId::compressor, { { compThreshold, -20 }, { compRatio, 4 }, { compKnee, 0 }, { compAttack, 1 }, { compRelease, 50 } });
            const auto out = run (in, fx).audio;
            const float reduction = db (rms (in, 40000, 20000)) - db (rms (out, 40000, 20000));
            expectWithinAbsoluteError (reduction, 9.0f, 1.5f, "measured reduction " + juce::String (reduction, 2) + " dB");

            fx.set (EffectId::compressor, compMakeup, 6);
            const auto made = run (in, fx).audio;
            expectWithinAbsoluteError (db (rms (made, 40000, 20000)) - db (rms (out, 40000, 20000)), 6.0f, 0.3f);

            // below the threshold nothing happens
            const auto quiet = sine (500, 1.0, juce::Decibels::decibelsToGain (-40.0f));
            const auto q = run (quiet, only (EffectId::compressor, { { compThreshold, -20 }, { compRatio, 4 }, { compKnee, 0 } })).audio;
            expectWithinAbsoluteError (db (rms (q, 20000, 10000)), db (rms (quiet, 20000, 10000)), 0.2f);
        }

        beginTest ("compressor: reduces the difference between loud and quiet passages");
        {
            auto in = voice (3.0, 0.1f);                                           // quiet
            for (int i = (int) (1.5 * sr); i < in.getNumSamples(); ++i)            // second half 18 dB louder
                in.setSample (0, i, in.getSample (0, i) * 8.0f);
            const float before = rmsDb (in, 2.2, 0.5) - rmsDb (in, 0.7, 0.5);
            const auto out = run (in, only (EffectId::compressor, { { compThreshold, -30 }, { compRatio, 6 }, { compAttack, 5 }, { compRelease, 80 } })).audio;
            const float after = rmsDb (out, 2.2, 0.5) - rmsDb (out, 0.7, 0.5);
            expect (before > 16.0f);
            expect (after < before - 8.0f, "loud/quiet gap " + juce::String (before, 1) + " dB -> " + juce::String (after, 1) + " dB");
        }

        beginTest ("compressor: attack lets a transient through, release recovers");
        {
            // quiet tone, then a loud burst, then quiet again
            auto in = sine (400, 2.0, 0.02f);
            const int b0 = (int) (0.5 * sr), b1 = (int) (0.9 * sr);
            for (int i = b0; i < b1; ++i) in.setSample (0, i, 0.8f * (float) std::sin (twoPi * 400 * i / sr));
            auto slowAttack = only (EffectId::compressor, { { compThreshold, -30 }, { compRatio, 10 }, { compAttack, 30 }, { compRelease, 150 }, { compKnee, 0 } });
            auto fastAttack = slowAttack; fastAttack.set (EffectId::compressor, compAttack, 0.5f);
            const auto s = run (in, slowAttack).audio, f = run (in, fastAttack).audio;
            const float sPeak = s.getMagnitude (0, b0, (int) (0.004 * sr)), fPeak = f.getMagnitude (0, b0, (int) (0.004 * sr));
            expect (sPeak > fPeak * 1.5f, "slow attack passes the onset: " + juce::String (sPeak, 3) + " vs " + juce::String (fPeak, 3));
            // after the burst the quiet tone returns to near its original level (gain recovered)
            const float tailDb = rmsDb (s, 1.6, 0.3) - rmsDb (in, 1.6, 0.3);
            expect (tailDb > -1.0f, "gain recovered after release: " + juce::String (tailDb, 2) + " dB");
        }

        beginTest ("compressor: soft knee starts reducing before the threshold");
        {
            const auto in = sine (500, 1.0, juce::Decibels::decibelsToGain (-20.0f));   // exactly at the threshold
            auto hard = only (EffectId::compressor, { { compThreshold, -20 }, { compRatio, 6 }, { compKnee, 0 }, { compAttack, 1 } });
            auto soft = hard; soft.set (EffectId::compressor, compKnee, 18);
            const float h = rmsDb (run (in, hard).audio, 0.5, 0.3), s = rmsDb (run (in, soft).audio, 0.5, 0.3);
            expect (s < h - 1.0f, "soft knee reduces at the threshold: hard " + juce::String (h, 2) + ", soft " + juce::String (s, 2));
        }

        beginTest ("compressor: ratio 1 with no makeup is a true no-op; bypass is exact; no pumping on steady noise");
        {
            const auto in = voice (1.0, 0.3f);
            expect (identical (run (in, only (EffectId::compressor, { { compRatio, 1 } })).audio, in));
            auto fx = only (EffectId::compressor); fx.setBypassed (EffectId::compressor, true);
            expect (identical (run (in, fx).audio, in));
            const auto n = noise (3.0, 0.1f);
            const auto o = run (n, only (EffectId::compressor, { { compThreshold, -30 }, { compRatio, 4 }, { compAttack, 10 }, { compRelease, 200 } })).audio;
            float lo = 1e9f, hi = -1e9f;
            for (double t = 1.0; t < 2.9; t += 0.1) { const float v = rmsDb (o, t, 0.1); lo = juce::jmin (lo, v); hi = juce::jmax (hi, v); }
            expect (hi - lo < 1.5f, "level wobble on steady noise " + juce::String (hi - lo, 2) + " dB");
        }
    }

    void testReverb()
    {
        beginTest ("reverb: impulse gives a decaying tail; decay and room size change its length");
        {
            auto tailTime = [&] (float decay, float size)
            {
                const auto in = impulse (0.1);
                const auto out = run (in, only (EffectId::reverb, { { revDecay, decay }, { revSize, size }, { revWet, 100 }, { revDry, 0 } })).audio;
                // time at which the short-term energy has fallen 40 dB below its early maximum
                const int w = (int) (0.02 * sr);
                float maxE = 0;
                for (int p = 0; p + w < out.getNumSamples(); p += w) maxE = juce::jmax (maxE, rms (out, p, w));
                int last = 0;
                for (int p = 0; p + w < out.getNumSamples(); p += w) if (rms (out, p, w) > maxE * 0.01f) last = p;
                return last / (float) sr;
            };
            const float t1 = tailTime (0.5f, 50), t2 = tailTime (2.0f, 50), t3 = tailTime (6.0f, 50);
            expect (t1 > 0.2f, "tail exists: " + juce::String (t1, 2) + " s");
            expect (t2 > t1 * 1.8f && t3 > t2 * 1.8f, "decay controls tail length: " + juce::String (t1, 2) + ", " + juce::String (t2, 2) + ", " + juce::String (t3, 2));
            expectWithinAbsoluteError (t2, 0.8f, 0.5f, "40 dB decay of a 2 s RT60 is about 1.3 s (measured " + juce::String (t2, 2) + ")");
        }

        beginTest ("reverb: wet and dry are independent and calibrated");
        {
            const auto in = noise (2.0, 0.1f);
            const auto wetOnly = run (in, only (EffectId::reverb, { { revWet, 100 }, { revDry, 0 } })).audio;
            const float ratio = db (rms (wetOnly, 30000, 40000)) - db (rms (in, 30000, 40000));
            expectWithinAbsoluteError (ratio, 0.0f, 3.0f, "wet 100 % has about the level of the dry signal: " + juce::String (ratio, 2) + " dB");
            const auto dryOnly = run (in, only (EffectId::reverb, { { revWet, 0 }, { revDry, 100 } })).audio;
            expect (identical (dryOnly, in), "wet 0 / dry 100 is exactly the input");
            const auto half = run (in, only (EffectId::reverb, { { revWet, 0 }, { revDry, 50 } })).audio;
            expectWithinAbsoluteError (db (rms (half, 30000, 40000)) - db (rms (in, 30000, 40000)), -6.0f, 0.3f, "dry 50 % = -6 dB");
        }

        beginTest ("reverb: damping darkens the tail");
        {
            const auto in = noise (0.3, 0.2f);
            auto centroidOfTail = [&] (float damping)
            {
                auto out = run (in, only (EffectId::reverb, { { revWet, 100 }, { revDry, 0 }, { revDamping, damping }, { revDecay, 3.0f } })).audio;
                const int from = (int) (0.4 * sr);
                const float hi = toneDb (out, 6000, from, 20000), lo = toneDb (out, 500, from, 20000);
                return hi - lo;
            };
            expect (centroidOfTail (100) < centroidOfTail (0) - 3.0f, "more damping = less treble in the tail");
        }

        beginTest ("reverb: extreme settings on loud input stay finite and under the ceiling");
        {
            const auto in = noise (2.0, 0.5f);
            const auto r = run (in, only (EffectId::reverb, { { revSize, 100 }, { revDecay, 8 }, { revWet, 100 }, { revDry, 100 }, { revDamping, 0 } }));
            expect (allFinite (r.audio));
            expect (r.outputPeak <= 0.9f);
            expectWithinAbsoluteError (r.audio.getNumSamples() / (float) sr, 2.0f + 8.3f, 0.1f, "tail is appended so it is not cut off");
            const auto r2 = run (in, only (EffectId::reverb, { { revSize, 0 }, { revDecay, 0.2f }, { revWet, 100 } }));
            expect (allFinite (r2.audio));
        }
    }

    void testDelay()
    {
        beginTest ("delay: echoes arrive at the set time and fall by the feedback amount");
        {
            const auto in = impulse (3.0, 0.5f);
            const auto out = run (in, only (EffectId::delay, { { delTime, 300 }, { delFeedback, 50 }, { delWet, 100 }, { delDry, 100 }, { delTone, 16000 } })).audio;
            auto peakNear = [&] (double sec) { const int c = 100 + (int) std::lround (sec * sr); return out.getMagnitude (0, c - 3, 7); };
            const float e0 = out.getSample (0, 100), e1 = peakNear (0.3), e2 = peakNear (0.6), e3 = peakNear (0.9);
            expectWithinAbsoluteError (e0, 0.5f, 0.01f, "dry impulse is intact");
            expectWithinAbsoluteError (e1 / 0.5f, 1.0f, 0.12f, "first echo at 300 ms, full wet level");
            expectWithinAbsoluteError (e2 / e1, 0.5f, 0.08f, "second echo is the feedback fraction of the first");
            expectWithinAbsoluteError (e3 / e2, 0.5f, 0.08f);
            expect (out.getMagnitude (0, 100 + (int) (0.15 * sr), (int) (0.1 * sr)) < 0.01f, "silence between the echoes");
        }

        beginTest ("delay: 90 % feedback stays bounded and decays; wet 0 is exact; tone darkens echoes");
        {
            const auto in = impulse (8.0, 0.5f);
            const auto out = run (in, only (EffectId::delay, { { delTime, 100 }, { delFeedback, 90 }, { delWet, 100 } })).audio;
            expect (allFinite (out) && out.getMagnitude (0, out.getNumSamples()) <= 0.9f);
            expect (out.getMagnitude (0, (int) (3.0 * sr), (int) (0.2 * sr)) < out.getMagnitude (0, (int) (0.5 * sr), (int) (0.2 * sr)), "tail decays");
            // loud sustained input at maximum feedback must not run away either
            const auto loud = noise (3.0, 0.5f);
            const auto lo = run (loud, only (EffectId::delay, { { delTime, 50 }, { delFeedback, 90 }, { delWet, 100 } }));
            expect (allFinite (lo.audio) && lo.outputPeak <= 0.9f);

            const auto in2 = voice (1.0, 0.3f);
            expect (identical (run (in2, only (EffectId::delay, { { delWet, 0 } })).audio, in2));

            const auto burst = noise (0.2, 0.3f);
            auto echoTreble = [&] (float tone)      // second echo (first recirculation)
            {
                const auto o = run (burst, only (EffectId::delay, { { delTime, 400 }, { delFeedback, 70 }, { delWet, 100 }, { delDry, 0 }, { delTone, tone } })).audio;
                const int from = (int) (0.8 * sr);
                return toneDb (o, 8000, from, (int) (0.2 * sr)) - toneDb (o, 400, from, (int) (0.2 * sr));
            };
            expect (echoTreble (2000) < echoTreble (16000) - 6.0f, "tone control darkens the recirculating echoes");
        }
    }

    void testChorus()
    {
        beginTest ("chorus: modulates the sound smoothly; depth 0 does not modulate");
        {
            const auto in = sine (1000, 4.0, 0.3f);
            auto envelopeSpread = [&] (float depth)
            {
                const auto out = run (in, only (EffectId::chorus, { { choDepth, depth }, { choWet, 100 }, { choDry, 100 }, { choRate, 1.0f } })).audio;
                float lo = 1e9f, hi = -1e9f;
                for (int p = (int) sr; p + 441 < out.getNumSamples() - (int) sr / 2; p += 441)
                {
                    const float v = db (rms (out, p, 441));
                    lo = juce::jmin (lo, v); hi = juce::jmax (hi, v);
                }
                return hi - lo;
            };
            const float flat = envelopeSpread (0), moving = envelopeSpread (100);
            expect (flat < 0.5f, "no depth = steady level: " + juce::String (flat, 2));
            expect (moving > 3.0f, "depth makes the phase relationship move (beating): " + juce::String (moving, 2) + " dB");

            // smoothness: no clicks, sample-to-sample steps bounded by those of the (louder) mix of input + copies
            const auto out = run (in, only (EffectId::chorus, { { choDepth, 100 }, { choWet, 100 }, { choRate, 5.0f } })).audio;
            float maxStepIn = 0, maxStepOut = 0;
            for (int i = 10000; i < 100000; ++i)
            {
                maxStepIn = juce::jmax (maxStepIn, std::abs (in.getSample (0, i) - in.getSample (0, i - 1)));
                maxStepOut = juce::jmax (maxStepOut, std::abs (out.getSample (0, i) - out.getSample (0, i - 1)));
            }
            expect (maxStepOut < maxStepIn * 2.3f, "no discontinuities: " + juce::String (maxStepOut, 4) + " vs " + juce::String (maxStepIn, 4));
        }

        beginTest ("chorus: wet 0 / bypass exact; extreme rate and depth are finite");
        {
            const auto in = voice (1.0, 0.3f);
            expect (identical (run (in, only (EffectId::chorus, { { choWet, 0 } })).audio, in));
            auto fx = only (EffectId::chorus, { { choWet, 50 } }); fx.setBypassed (EffectId::chorus, true);
            expect (identical (run (in, fx).audio, in));
            const auto r = run (noise (1.0, 0.4f), only (EffectId::chorus, { { choRate, 5 }, { choDepth, 100 }, { choWet, 100 } }));
            expect (allFinite (r.audio) && r.outputPeak <= 0.9f);
        }
    }

    void testDistortion()
    {
        beginTest ("distortion: drive and intensity create harmonics, zero drive stays clean");
        {
            const auto in = sine (200, 1.0, 0.3f);
            auto thd = [&] (float drive, float intensity)
            {
                const auto out = run (in, only (EffectId::distortion, { { distDrive, drive }, { distIntensity, intensity }, { distWet, 100 }, { distDry, 0 }, { distTone, 16000 } })).audio;
                double harm = 0;
                for (int h = 2; h <= 9; ++h) harm += std::pow (10.0, toneDb (out, 200.0 * h, 10000, 20000) / 10.0);
                return (float) std::sqrt (harm) / std::pow (10.0f, toneDb (out, 200, 10000, 20000) / 20.0f);
            };
            const float clean = thd (0, 0), soft = thd (24, 0), hard = thd (24, 100);
            expect (clean < 0.03f, "no drive = nearly linear: THD " + juce::String (clean * 100, 1) + " %");
            expect (soft > 0.10f, "drive adds harmonics: THD " + juce::String (soft * 100, 1) + " %");
            expect (hard > soft, "hard clipping is harsher than soft saturation: " + juce::String (hard * 100, 1) + " vs " + juce::String (soft * 100, 1));
        }

        beginTest ("distortion: wet / dry mix, tone, level compensation");
        {
            const auto in = voice (1.0, 0.3f);
            expect (identical (run (in, only (EffectId::distortion, { { distWet, 0 }, { distDry, 100 } })).audio, in), "wet 0 = exact input");
            auto muted = only (EffectId::distortion, { { distWet, 100 }, { distDry, 0 }, { distDrive, 30 } });
            const float level = rmsDb (run (in, muted).audio, 0.3, 0.4) - rmsDb (in, 0.3, 0.4);
            expect (std::abs (level) < 9.0f, "heavy drive keeps a sensible level (" + juce::String (level, 1) + " dB)");
            const auto n = noise (1.0, 0.3f);
            auto treble = [&] (float tone)
            {
                const auto o = run (n, only (EffectId::distortion, { { distDrive, 12 }, { distWet, 100 }, { distDry, 0 }, { distTone, tone } })).audio;
                return toneDb (o, 9000, 5000, 30000) - toneDb (o, 500, 5000, 30000);
            };
            expect (treble (1500) < treble (16000) - 8.0f, "tone darkens the distorted signal");
            const auto r = run (noise (1.0, 0.8f), only (EffectId::distortion, { { distDrive, 36 }, { distIntensity, 100 }, { distWet, 100 }, { distDry, 100 } }));
            expect (allFinite (r.audio) && r.outputPeak <= 0.9f, "extreme drive is limited");
        }
    }

    void testGate()
    {
        // phrases of voice at -12 dB separated by -62 dB hiss
        auto makeSpeechAndNoise = [&]
        {
            auto hiss = noise (4.0, 0.0008f, 3);                      // about -62 dBFS
            const auto v = voice (1.0, 0.25f);
            for (double start : { 0.5, 2.5 })
                for (int i = 0; i < v.getNumSamples(); ++i)
                    hiss.setSample (0, (int) (start * sr) + i, hiss.getSample (0, (int) (start * sr) + i) + v.getSample (0, i));
            return hiss;
        };

        beginTest ("gate: removes noise between phrases and leaves the phrases alone");
        {
            const auto in = makeSpeechAndNoise();
            const auto out = run (in, only (EffectId::gate, { { gateThreshold, -45 }, { gateRange, 40 }, { gateAttack, 2 }, { gateHold, 80 }, { gateRelease, 120 } })).audio;
            const float noiseBefore = rmsDb (in, 2.1, 0.35), noiseAfter = rmsDb (out, 2.1, 0.35);
            expect (noiseBefore - noiseAfter > 30.0f, "noise between phrases reduced by " + juce::String (noiseBefore - noiseAfter, 1) + " dB");
            const float speechBefore = rmsDb (in, 0.7, 0.6), speechAfter = rmsDb (out, 0.7, 0.6);
            expect (std::abs (speechBefore - speechAfter) < 0.5f, "speech level unchanged: " + juce::String (speechAfter - speechBefore, 2) + " dB");
            // start of the phrase is not chopped (look-ahead): the first 5 ms keep their level
            expect (rmsDb (out, 0.5, 0.005) > rmsDb (in, 0.5, 0.005) - 3.0f, "phrase onset preserved");
        }

        beginTest ("gate: hold keeps it open across a short dip; range controls how far it closes; closing is gradual");
        {
            auto in = voice (1.0, 0.25f);
            for (int i = (int) (0.4 * sr); i < (int) (0.52 * sr); ++i) in.setSample (0, i, in.getSample (0, i) * 0.001f);   // 120 ms dip
            auto fx = only (EffectId::gate, { { gateThreshold, -40 }, { gateHold, 300 }, { gateRange, 60 } });
            const auto held = run (in, fx).audio;
            expect (rmsDb (held, 0.49, 0.02) > rmsDb (in, 0.49, 0.02) - 1.0f, "gate stays open through the dip while holding");
            fx.set (EffectId::gate, gateHold, 0);
            fx.set (EffectId::gate, gateRelease, 5);
            const auto nohold = run (in, fx).audio;
            expect (rmsDb (nohold, 0.49, 0.02) < rmsDb (held, 0.49, 0.02) - 20.0f, "without hold the gate closes in the dip");

            const auto n = noise (1.5, 0.0008f);
            const float r20 = rmsDb (run (n, only (EffectId::gate, { { gateThreshold, -40 }, { gateRange, 20 }, { gateHold, 0 } })).audio, 0.8, 0.5);
            const float r60 = rmsDb (run (n, only (EffectId::gate, { { gateThreshold, -40 }, { gateRange, 60 }, { gateHold, 0 } })).audio, 0.8, 0.5);
            expectWithinAbsoluteError (rmsDb (n, 0.8, 0.5) - r20, 20.0f, 3.0f, "range 20 dB");
            expect (r20 - r60 > 25.0f, "range 60 dB closes further");

            // closing is gradual: a loud tone followed by a quiet one (below the threshold)
            auto sust = sine (300, 2.0, 0.0003f);
            for (int i = 0; i < (int) (0.5 * sr); ++i) sust.setSample (0, i, 0.3f * (float) std::sin (twoPi * 300 * i / sr));
            const auto g = run (sust, only (EffectId::gate, { { gateThreshold, -30 }, { gateHold, 0 }, { gateRelease, 100 }, { gateRange, 80 } })).audio;
            const float early = rmsDb (sust, 0.52, 0.01) - rmsDb (g, 0.52, 0.01), late = rmsDb (sust, 1.5, 0.2) - rmsDb (g, 1.5, 0.2);
            expect (early < 12.0f, "20 ms after the sound ends the gate has only begun to close (" + juce::String (early, 1) + " dB)");
            expect (late > 60.0f, "a second later it is fully closed (" + juce::String (late, 1) + " dB)");
        }

        beginTest ("gate: bypass exact, silence stays silent, extreme thresholds are safe");
        {
            const auto in = voice (1.0, 0.3f);
            auto fx = only (EffectId::gate, { { gateThreshold, -30 } }); fx.setBypassed (EffectId::gate, true);
            expect (identical (run (in, fx).audio, in));
            juce::AudioBuffer<float> silence (1, 20000); silence.clear();
            expect (run (silence, only (EffectId::gate)).audio.getMagnitude (0, 20000) < 1.0e-6f);
            for (float th : { -80.0f, 0.0f })
                expect (allFinite (run (in, only (EffectId::gate, { { gateThreshold, th } })).audio));
            // threshold 0 dB closes the gate on everything below full scale
            { const auto gg = run (in, only (EffectId::gate, { { gateThreshold, 0 }, { gateRange, 80 }, { gateHold, 0 } })).audio;
              expect (gg.getMagnitude (0, (int) (0.8 * sr), (int) (0.2 * sr)) < 0.05f, "closed gate silences everything below 0 dBFS"); }
        }
    }

    void testNoiseReduction()
    {
        beginTest ("noise reduction: removes steady noise while keeping speech");
        {
            auto in = noise (6.0, 0.01f, 7);                                           // about -40 dBFS white noise
            const auto v = voice (1.0, 0.2f);
            for (double start : { 1.0, 3.0, 4.6 })
                for (int i = 0; i < v.getNumSamples(); ++i)
                    in.setSample (0, (int) (start * sr) + i, in.getSample (0, (int) (start * sr) + i) + v.getSample (0, i));
            const auto clean = run (in, only (EffectId::noiseReduction, { { nrIntensity, 100 }, { nrSensitivity, 60 } })).audio;

            const float noiseIn = rmsDb (in, 2.2, 0.6), noiseOut = rmsDb (clean, 2.2, 0.6);
            expect (noiseIn - noiseOut > 8.0f, "noise-only section reduced by " + juce::String (noiseIn - noiseOut, 1) + " dB");

            // speech level in the voiced section: compare against the clean voice (the noise is far below it)
            const float speechIn = rmsDb (in, 1.1, 0.6);
            const float speechOut = rmsDb (clean, 1.1, 0.6);
            expect (std::abs (speechIn - speechOut) < 3.0f, "speech level kept: " + juce::String (speechOut - speechIn, 2) + " dB");

            // above the voice's energy the voiced section is noise only: that band must drop too (not just the pauses)
            const float hiIn = bandDb (in, 7000, 10000, (int) (1.1 * sr), 20000), hiOut = bandDb (clean, 7000, 10000, (int) (1.1 * sr), 20000);
            expect (hiIn - hiOut > 6.0f, "noise above the voice reduced during speech: " + juce::String (hiIn - hiOut, 1) + " dB");
        }

        beginTest ("noise reduction: intensity scales the effect; 0 and bypass leave audio untouched; length preserved");
        {
            auto in = noise (3.0, 0.01f, 9);
            const auto v = voice (1.0, 0.2f);
            for (int i = 0; i < v.getNumSamples(); ++i) in.setSample (0, (int) (1.0 * sr) + i, in.getSample (0, (int) (1.0 * sr) + i) + v.getSample (0, i));
            auto atIntensity = [&] (float i) { return rmsDb (run (in, only (EffectId::noiseReduction, { { nrIntensity, i } })).audio, 2.3, 0.5); };
            const float a = atIntensity (20), b = atIntensity (60), c = atIntensity (100);
            expect (a > b && b > c, "more intensity removes more noise: " + juce::String (a, 1) + ", " + juce::String (b, 1) + ", " + juce::String (c, 1));
            expect (identical (run (in, only (EffectId::noiseReduction, { { nrIntensity, 0 } })).audio, in), "intensity 0 is a no-op");
            auto fx = only (EffectId::noiseReduction, { { nrIntensity, 100 } }); fx.setBypassed (EffectId::noiseReduction, true);
            expect (identical (run (in, fx).audio, in));
            expectEquals (run (in, only (EffectId::noiseReduction)).audio.getNumSamples(), in.getNumSamples());
        }

        beginTest ("noise reduction: a clean signal is barely changed, silence and tiny clips are safe");
        {
            auto clean = voice (3.0, 0.3f);                         // speech-like bursts with digital silence between them
            for (int i = 0; i < clean.getNumSamples(); ++i)
                if (((int) (i / (0.4 * sr))) % 2 == 1) clean.setSample (0, i, 0.0f);
            const auto out = run (clean, only (EffectId::noiseReduction, { { nrIntensity, 60 } })).audio;
            expect (std::abs (rmsDb (out, 0.05, 0.3) - rmsDb (clean, 0.05, 0.3)) < 1.5f, "clean speech passes through: "
                    + juce::String (rmsDb (out, 0.05, 0.3) - rmsDb (clean, 0.05, 0.3), 2) + " dB");
            juce::AudioBuffer<float> silence (1, 30000); silence.clear();
            const auto s = run (silence, only (EffectId::noiseReduction, { { nrIntensity, 100 } })).audio;
            expect (allFinite (s) && s.getMagnitude (0, s.getNumSamples()) < 1.0e-6f);
            for (int len : { 1, 100, 1023, 1024, 1500 })
                expect (allFinite (run (noise (len / sr, 0.1f), only (EffectId::noiseReduction, { { nrIntensity, 100 } })).audio), "length " + juce::String (len));
        }

        beginTest ("noise reduction: can be cancelled");
        {
            const auto in = noise (20.0, 0.05f);
            std::atomic<bool> cancel { true };
            const auto r = VoiceProcessor::process (in, sr, only (EffectId::noiseReduction, { { nrIntensity, 100 } }), &cancel);
            expect (r.cancelled);
        }
    }

    void runTest() override
    {
        testEq();
        testCompressor();
        testReverb();
        testDelay();
        testChorus();
        testDistortion();
        testGate();
        testNoiseReduction();
    }
};
static EffectsTests effectsTests;
