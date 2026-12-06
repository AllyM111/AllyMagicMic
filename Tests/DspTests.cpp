#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_dsp/juce_dsp.h>
#include "Effects/VoiceProcessor.h"
#include "Effects/PitchFormantShifter.h"

using namespace amm;

namespace
{
constexpr double sr = 44100.0;

// A voice-like test signal: harmonics of f0 shaped by one broad resonance ("formant") around formantHz.
juce::AudioBuffer<float> makeVowel (double f0, double formantHz, double seconds, float level = 0.3f)
{
    const int n = (int) (seconds * sr);
    juce::AudioBuffer<float> b (1, n);
    b.clear();
    auto* d = b.getWritePointer (0);
    float norm = 0.0f;
    for (int h = 1; h * f0 < 8000.0; ++h)
    {
        const double fr = h * f0;
        const double amp = std::exp (-std::pow ((fr - formantHz) / 500.0, 2.0)) + 0.02;
        norm += (float) amp;
        for (int i = 0; i < n; ++i)
            d[i] += (float) (amp * std::sin (2.0 * juce::MathConstants<double>::pi * fr * i / sr));
    }
    b.applyGain (level / juce::jmax (norm * 0.4f, 1.0e-3f));
    return b;
}

// Fundamental by harmonic summation on a long spectrum: the frequency whose first ten multiples carry the most
// energy. Robust against octave errors for voice-like signals whose strongest partials are not the fundamental.
double estimateF0 (const juce::AudioBuffer<float>& b, double lo = 60.0, double hi = 600.0)
{
    const int order = 15, size = 1 << order;
    juce::dsp::FFT fft (order);
    std::vector<std::complex<float>> in ((size_t) size), out ((size_t) size);
    const int start = juce::jmax (0, b.getNumSamples() / 2 - size / 2);
    for (int i = 0; i < size && start + i < b.getNumSamples(); ++i)
    {
        const float w = 0.5f - 0.5f * std::cos (2.0f * juce::MathConstants<float>::pi * (float) i / (float) size);
        in[(size_t) i] = { b.getSample (0, start + i) * w, 0.0f };
    }
    fft.perform (in.data(), out.data(), false);
    const double binHz = sr / size;
    auto mag = [&] (double f)
    {
        const int k = (int) std::lround (f / binHz);
        double m = 0.0;
        for (int j = k - 1; j <= k + 1; ++j)
            if (j > 0 && j < size / 2) m = juce::jmax (m, (double) std::abs (out[(size_t) j]));
        return m;
    };
    double bestScore = -1.0, bestF = 0.0;
    for (double f = lo; f <= hi; f += 0.5)
    {
        double score = 0.0;
        for (int h = 1; h <= 10; ++h)
            score += std::log (1.0 + mag (h * f));
        if (score > bestScore) { bestScore = score; bestF = f; }
    }
    return bestF;
}

double spectralCentroid (const juce::AudioBuffer<float>& b)
{
    const int order = 14, size = 1 << order;
    juce::dsp::FFT fft (order);
    std::vector<std::complex<float>> in ((size_t) size), out ((size_t) size);
    const int start = juce::jmax (0, b.getNumSamples() / 2 - size / 2);
    for (int i = 0; i < size && start + i < b.getNumSamples(); ++i)
    {
        const float w = 0.5f - 0.5f * std::cos (2.0f * juce::MathConstants<float>::pi * (float) i / (float) size);
        in[(size_t) i] = { b.getSample (0, start + i) * w, 0.0f };
    }
    fft.perform (in.data(), out.data(), false);
    double num = 0.0, den = 0.0;
    for (int k = 1; k < size / 2; ++k)
    {
        const double m = std::abs (out[(size_t) k]);
        const double f = k * sr / size;
        if (f > 6000.0) break;
        num += f * m * m; den += m * m;
    }
    return den > 0 ? num / den : 0.0;
}

double rms (const juce::AudioBuffer<float>& b, int from, int len)
{
    return (double) b.getRMSLevel (0, from, len);
}
}

struct DspTests : public juce::UnitTest
{
    DspTests() : juce::UnitTest ("Voice DSP", "AllyMagicMic") {}

    void runTest() override
    {
        beginTest ("pitch shifter moves the fundamental by the requested interval");
        for (float semis : { 5.0f, -4.0f, -7.0f, 3.0f })
        {
            const double f0 = 150.0;
            auto in = makeVowel (f0, 700.0, 2.0);
            VoicePreset p;
            p.pitchSemitones = semis;
            const auto res = VoiceProcessor::process (in, sr, p);
            const double expected = f0 * std::pow (2.0, semis / 12.0);
            const double got = estimateF0 (res.audio);
            expectWithinAbsoluteError (got / expected, 1.0, 0.03, "semitones " + juce::String (semis) + ": expected "
                                       + juce::String (expected, 1) + " Hz, measured " + juce::String (got, 1) + " Hz");
        }

        beginTest ("shifted audio keeps its length, alignment and loudness");
        {
            auto in = makeVowel (140.0, 800.0, 2.0);
            VoicePreset p; p.pitchSemitones = -3.0f;
            const auto res = VoiceProcessor::process (in, sr, p);
            expectEquals (res.audio.getNumSamples(), in.getNumSamples());
            const double ratio = rms (res.audio, 20000, 30000) / rms (in, 20000, 30000);
            expect (ratio > 0.6 && ratio < 1.6, "RMS ratio " + juce::String (ratio, 2));
            expect (res.audio.findMinMax (0, 0, res.audio.getNumSamples()).getEnd() < 1.0f);
        }

        beginTest ("formant shift moves the spectral envelope without moving the pitch");
        {
            auto in = makeVowel (130.0, 800.0, 2.0);
            VoicePreset up; up.formantSemitones = 6.0f;
            VoicePreset down; down.formantSemitones = -6.0f;
            const auto a = VoiceProcessor::process (in, sr, up);
            const auto b = VoiceProcessor::process (in, sr, down);
            const double c0 = spectralCentroid (in), cUp = spectralCentroid (a.audio), cDown = spectralCentroid (b.audio);
            expect (cUp > c0 * 1.15, "centroid up: " + juce::String (c0, 0) + " -> " + juce::String (cUp, 0));
            expect (cDown < c0 * 0.87, "centroid down: " + juce::String (c0, 0) + " -> " + juce::String (cDown, 0));
            expectWithinAbsoluteError (estimateF0 (a.audio) / 130.0, 1.0, 0.04, "pitch unchanged by formant shift (up)");
            expectWithinAbsoluteError (estimateF0 (b.audio) / 130.0, 1.0, 0.04, "pitch unchanged by formant shift (down)");
        }

        beginTest ("intensity 0 is an exact bypass");
        {
            auto in = makeVowel (160.0, 900.0, 1.0);
            for (const auto& preset : presets::all())
            {
                const auto res = VoiceProcessor::process (in, sr, preset.atIntensity (0.0f));
                expectEquals (res.audio.getNumSamples(), in.getNumSamples(), preset.name);
                float maxDiff = 0.0f;
                for (int i = 0; i < in.getNumSamples(); ++i)
                    maxDiff = juce::jmax (maxDiff, std::abs (in.getSample (0, i) - res.audio.getSample (0, i)));
                expect (maxDiff < 1.0e-6f, preset.name + " at 0 % differs by " + juce::String (maxDiff));
            }
        }

        beginTest ("intensity scales parameters linearly from neutral");
        {
            const auto* w = presets::findById ("warrior");
            expect (w != nullptr);
            if (w != nullptr)
            {
                expectWithinAbsoluteError (w->atIntensity (0.5f).pitchSemitones, w->pitchSemitones * 0.5f, 1.0e-5f);
                expectWithinAbsoluteError (w->atIntensity (1.0f).pitchSemitones, w->pitchSemitones, 1.0e-5f);
                expectWithinAbsoluteError (w->atIntensity (2.0f).pitchSemitones, w->pitchSemitones, 1.0e-5f, "clamped at 100 %");
                expectWithinAbsoluteError (w->atIntensity (0.5f).compRatio, 1.0f + (w->compRatio - 1.0f) * 0.5f, 1.0e-5f);
                expect (juce::exactlyEqual (w->atIntensity (0.0f).reverbMix, 0.0f));
            }
        }

        beginTest ("preset list is sane");
        {
            juce::StringArray ids;
            for (const auto& p : presets::all())
            {
                expect (p.id.isNotEmpty() && p.name.isNotEmpty() && p.description.isNotEmpty());
                expect (! ids.contains (p.id), "duplicate id " + p.id);
                ids.add (p.id);
                expect (std::abs (p.pitchSemitones) <= 12.0f && std::abs (p.formantSemitones) <= 12.0f);
                expect (p.compRatio >= 1.0f && p.reverbMix >= 0.0f && p.reverbMix <= 1.0f);
            }
            expect (presets::findById (presets::defaultId) != nullptr);
            expect (presets::findById ("warrior") != nullptr);
            expect (presets::findById ("nope") == nullptr);
            expectEquals (presets::findById ("natural")->summary(), juce::String ("no processing"));
        }

        beginTest ("every preset keeps loud input under the limiter ceiling and finite");
        {
            juce::AudioBuffer<float> loud (1, (int) (sr * 1.5));
            for (int i = 0; i < loud.getNumSamples(); ++i)
                loud.setSample (0, i, (float) std::sin (2.0 * juce::MathConstants<double>::pi * 200.0 * i / sr) * 1.0f
                                      + (i % 50 == 0 ? 0.0f : 0.0f));
            const float ceiling = juce::Decibels::decibelsToGain (VoiceProcessor::limiterCeilingDb) + 1.0e-4f;
            for (const auto& preset : presets::all())
            {
                const auto res = VoiceProcessor::process (loud, sr, preset.atIntensity (1.0f));
                bool finite = true;
                for (int i = 0; i < res.audio.getNumSamples(); ++i)
                    finite = finite && std::isfinite (res.audio.getSample (0, i));
                expect (finite, preset.name + ": non-finite sample");
                expect (res.outputPeak <= ceiling, preset.name + ": peak " + juce::String (res.outputPeak, 3));
                expect (res.audio.getMagnitude (0, 0, res.audio.getNumSamples()) <= ceiling, preset.name + ": measured peak over ceiling");
            }
        }

        beginTest ("silence, tiny and empty inputs do not crash");
        {
            for (int len : { 0, 1, 10, 3000 })
            {
                juce::AudioBuffer<float> in (1, len);
                in.clear();
                for (const auto& preset : presets::all())
                {
                    const auto res = VoiceProcessor::process (in, sr, preset.atIntensity (1.0f));
                    expect (res.audio.getNumSamples() >= len, preset.name + " len " + juce::String (len));
                    expect (res.audio.getNumSamples() == 0 || res.audio.getMagnitude (0, 0, res.audio.getNumSamples()) < 1.0e-4f,
                            preset.name + ": silence must stay silent");
                }
            }
        }

        beginTest ("reverb presets add a tail, others keep the exact length");
        {
            auto in = makeVowel (150.0, 800.0, 1.0);
            const auto dry = VoiceProcessor::process (in, sr, presets::findById ("deep")->atIntensity (1.0f));
            const auto wet = VoiceProcessor::process (in, sr, presets::findById ("warrior")->atIntensity (1.0f));
            expectEquals (dry.audio.getNumSamples(), in.getNumSamples());
            expect (wet.audio.getNumSamples() > in.getNumSamples());
            const int tailStart = in.getNumSamples() + 2000;
            expect (rms (wet.audio, tailStart, 8000) > 1.0e-4, "reverb tail should still ring after the input ends");
        }

        beginTest ("cancelling stops processing and reports it; progress reaches 1");
        {
            auto in = makeVowel (150.0, 800.0, 3.0);
            std::atomic<bool> cancel { true };
            const auto res = VoiceProcessor::process (in, sr, presets::findById ("warrior")->atIntensity (1.0f), &cancel);
            expect (res.cancelled);

            float last = 0.0f; bool monotonic = true;
            VoiceProcessor::process (in, sr, presets::findById ("deep")->atIntensity (1.0f), nullptr,
                                     [&] (float p) { monotonic = monotonic && p >= last - 1.0e-6f; last = p; });
            expect (monotonic);
            expectWithinAbsoluteError (last, 1.0f, 1.0e-5f);
        }

        beginTest ("works at other sample rates");
        {
            for (double rate : { 16000.0, 48000.0, 96000.0 })
            {
                juce::AudioBuffer<float> in (1, (int) (rate * 1.0));
                for (int i = 0; i < in.getNumSamples(); ++i)
                    in.setSample (0, i, 0.3f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 180.0 * i / rate));
                const auto res = VoiceProcessor::process (in, rate, presets::findById ("telephone")->atIntensity (1.0f));
                expectEquals (res.audio.getNumSamples(), in.getNumSamples());
                const auto res2 = VoiceProcessor::process (in, rate, presets::findById ("bright")->atIntensity (1.0f));
                expect (res2.outputPeak > 0.01f, "bright at " + juce::String (rate));
            }
        }
    }
};
static DspTests dspTests;
