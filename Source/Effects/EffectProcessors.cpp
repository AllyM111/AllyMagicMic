#include "EffectProcessors.h"
#include "PitchFormantShifter.h"
#include <juce_dsp/juce_dsp.h>
#include <cmath>
#include <complex>

namespace amm
{
using namespace fxp;
namespace
{
constexpr float pi = juce::MathConstants<float>::pi;

float dbToGain (float db) noexcept { return std::pow (10.0f, db / 20.0f); }
float gainToDb (float g) noexcept  { return 20.0f * std::log10 (juce::jmax (g, 1.0e-9f)); }
/** time constant in ms -> one-pole coefficient (close to 1 = slow) */
float timeCoef (float ms, double sr) noexcept { return std::exp (-1.0f / juce::jmax (1.0f, (float) (sr * (double) ms * 0.001))); }
float lowpassCoef (float hz, double sr) noexcept { return 1.0f - std::exp (-2.0f * pi * hz / (float) sr); }

using Filter = juce::dsp::IIR::Filter<float>;
using Coeffs = juce::dsp::IIR::Coefficients<float>;

void runFilter (Filter& f, float* data, int n)
{
    float* chans[1] = { data };
    juce::dsp::AudioBlock<float> block (chans, 1, (size_t) n);
    juce::dsp::ProcessContextReplacing<float> ctx (block);
    f.process (ctx);
}

// ------------------------------------------------------------------------------------------------ pitch / formant
class PitchProcessor : public EffectProcessor
{
public:
    PitchProcessor (const EffectState& s, double sr)
    {
        shifter.prepare (sr);
        shifter.setRatios (PitchFormantShifter::semitonesToRatio (s.values[pitchSemitones]),
                           PitchFormantShifter::semitonesToRatio (s.values[formantSemitones]));
    }
    int latencySamples() const override { return PitchFormantShifter::latencySamples; }
    void process (float* d, int n) override { shifter.process (d, d, n); }
private:
    PitchFormantShifter shifter;
};

// ------------------------------------------------------------------------------------------------ equalizer
class EqProcessor : public EffectProcessor
{
public:
    EqProcessor (const EffectState& s, double sr)
    {
        const float nyq = (float) sr * 0.45f;
        auto v = [&s] (int i) { return s.values[(size_t) i]; };
        auto add = [this] (Coeffs::Ptr c) { filters.emplace_back (c); };
        auto clampF = [nyq] (float f) { return juce::jlimit (10.0f, nyq, f); };
        auto clampQ = [] (float q) { return juce::jlimit (0.2f, 10.0f, q); };

        if (v (eqHighPass) > 20.5f)  add (Coeffs::makeHighPass (sr, clampF (v (eqHighPass)), 0.707f));
        if (v (eqLowPass) < 19999.0f && v (eqLowPass) < nyq) add (Coeffs::makeLowPass (sr, clampF (v (eqLowPass)), 0.707f));
        if (std::abs (v (eqLowGain)) > 0.01f)  add (Coeffs::makeLowShelf (sr, clampF (v (eqLowFreq)), 0.707f, dbToGain (v (eqLowGain))));
        if (std::abs (v (eqMidGain)) > 0.01f)  add (Coeffs::makePeakFilter (sr, clampF (v (eqMidFreq)), clampQ (v (eqMidQ)), dbToGain (v (eqMidGain))));
        if (std::abs (v (eqPresGain)) > 0.01f) add (Coeffs::makePeakFilter (sr, clampF (v (eqPresFreq)), clampQ (v (eqPresQ)), dbToGain (v (eqPresGain))));
        if (std::abs (v (eqHighGain)) > 0.01f && v (eqHighFreq) < nyq)
            add (Coeffs::makeHighShelf (sr, clampF (v (eqHighFreq)), 0.707f, dbToGain (v (eqHighGain))));
        for (auto& f : filters) f.reset();
    }
    bool empty() const { return filters.empty(); }
    void process (float* d, int n) override { for (auto& f : filters) runFilter (f, d, n); }
private:
    std::vector<Filter> filters;
};

// ------------------------------------------------------------------------------------------------ compressor
// Feed-forward, log-domain, soft knee, separate attack/release smoothing of the gain reduction.
class CompressorProcessor : public EffectProcessor
{
public:
    CompressorProcessor (const EffectState& s, double sr)
        : threshold (s.values[compThreshold]), ratio (juce::jmax (1.0f, s.values[compRatio])), knee (s.values[compKnee]),
          makeup (s.values[compMakeup]), atk (timeCoef (s.values[compAttack], sr)), rel (timeCoef (s.values[compRelease], sr)) {}

    void process (float* d, int n) override
    {
        for (int i = 0; i < n; ++i)
        {
            const float lvl = gainToDb (std::abs (d[i]));
            const float over = lvl - threshold;
            float out = lvl;
            if (2.0f * over > knee)
                out = threshold + over / ratio;
            else if (2.0f * over > -knee && knee > 0.0f)
            {
                const float x = over + knee * 0.5f;
                out = lvl + (1.0f / ratio - 1.0f) * x * x / (2.0f * knee);
            }
            const float wanted = out - lvl;                     // 0 or negative
            grDb = wanted < grDb ? atk * grDb + (1.0f - atk) * wanted
                                 : rel * grDb + (1.0f - rel) * wanted;
            d[i] *= dbToGain (grDb + makeup);
        }
    }
private:
    float threshold, ratio, knee, makeup, atk, rel, grDb = 0.0f;
};

// ------------------------------------------------------------------------------------------------ noise gate
// Peak detector with hysteresis and hold, smooth gain, and a look-ahead of twice the attack time (2-10 ms) so word
// starts are not clipped.
class GateProcessor : public EffectProcessor
{
public:
    GateProcessor (const EffectState& s, double sr)
        : openDb (s.values[gateThreshold]), closeDb (s.values[gateThreshold] - 3.0f),
          floorGain (dbToGain (-s.values[gateRange])),
          atk (timeCoef (s.values[gateAttack], sr)), rel (timeCoef (s.values[gateRelease], sr)),
          detectorDecay (timeCoef (8.0f, sr)),
          holdSamples ((int) std::lround ((double) s.values[gateHold] * 0.001 * sr)),
          look (juce::jmax (1, (int) std::lround (0.001 * (double) juce::jlimit (2.0f, 10.0f, 2.0f * s.values[gateAttack]) * sr)))
    {
        ring.assign ((size_t) look, 0.0f);
    }
    int latencySamples() const override { return look; }

    void process (float* d, int n) override
    {
        for (int i = 0; i < n; ++i)
        {
            const float x = d[i];
            const float a = std::abs (x);
            env = a > env ? a : env * detectorDecay;
            const float db = gainToDb (env);
            if (db > openDb)           { open = true; holdLeft = holdSamples; }
            else if (open)
            {
                if (holdLeft > 0)      --holdLeft;
                else if (db < closeDb) open = false;
            }
            const float target = open ? 1.0f : floorGain;
            const float c = target > gain ? atk : rel;
            gain = target + (gain - target) * c;

            const float delayed = ring[(size_t) pos];
            ring[(size_t) pos] = x;
            if (++pos >= look) pos = 0;
            d[i] = delayed * gain;
        }
    }
private:
    float openDb, closeDb, floorGain, atk, rel, detectorDecay;
    int holdSamples, look, holdLeft = 0, pos = 0;
    bool open = false;
    float env = 0.0f, gain = 1.0f;
    std::vector<float> ring;
};

// ------------------------------------------------------------------------------------------------ distortion
class DistortionProcessor : public EffectProcessor
{
public:
    DistortionProcessor (const EffectState& s, double sr)
        : drive (dbToGain (s.values[distDrive])), hardness (s.values[distIntensity] * 0.01f),
          wet (s.values[distWet] * 0.01f), dry (s.values[distDry] * 0.01f)
    {
        const float refIn = 0.3f;     // level compensation: a 0.3 signal keeps roughly its level after shaping
        comp = refIn / juce::jmax (1.0e-3f, shape (refIn * drive));
        const float tone = s.values[distTone];
        if (tone < 15999.0f)
        {
            toneFilter = std::make_unique<Filter> (Coeffs::makeLowPass (sr, juce::jmin (tone, (float) sr * 0.45f), 0.707f));
            toneFilter->reset();
        }
        scratch.assign ((size_t) maxBlock, 0.0f);
    }

    void process (float* d, int n) override
    {
        if ((int) scratch.size() < n) scratch.assign ((size_t) n, 0.0f);
        for (int i = 0; i < n; ++i)
            scratch[(size_t) i] = shape (d[i] * drive) * comp;
        if (toneFilter != nullptr)
            runFilter (*toneFilter, scratch.data(), n);
        for (int i = 0; i < n; ++i)
            d[i] = dry * d[i] + wet * scratch[(size_t) i];
    }
private:
    float shape (float x) const noexcept
    {
        const float soft = std::tanh (x);
        const float hard = juce::jlimit (-1.0f, 1.0f, x);
        return soft + (hard - soft) * hardness;
    }
    float drive, hardness, wet, dry, comp = 1.0f;
    std::unique_ptr<Filter> toneFilter;
    std::vector<float> scratch;
};

// ------------------------------------------------------------------------------------------------ chorus
class ChorusProcessor : public EffectProcessor
{
public:
    ChorusProcessor (const EffectState& s, double sr)
        : rate (s.values[choRate]), depthSamples (s.values[choDepth] * 0.01f * 0.005f * (float) sr),
          centre (0.012f * (float) sr), wet (s.values[choWet] * 0.01f), dry (s.values[choDry] * 0.01f), sampleRate (sr)
    {
        ring.assign ((size_t) (0.04 * sr) + 8, 0.0f);
    }

    void process (float* d, int n) override
    {
        const int size = (int) ring.size();
        for (int i = 0; i < n; ++i)
        {
            ring[(size_t) w] = d[i];
            const float lfo1 = std::sin (2.0f * pi * phase);
            const float lfo2 = std::sin (2.0f * pi * phase2);
            const float c = 0.5f * (read (centre + depthSamples * lfo1, size) + read (centre + depthSamples * lfo2, size));
            d[i] = dry * d[i] + wet * c;
            if (++w >= size) w = 0;
            phase += rate / (float) sampleRate;
            if (phase >= 1.0f) phase -= 1.0f;
            phase2 += rate * 1.13f / (float) sampleRate;      // own accumulator: wrapping it separately keeps the LFO continuous
            if (phase2 >= 1.0f) phase2 -= 1.0f;
        }
    }
private:
    // 4-point Hermite interpolation at `delay` samples behind the write position
    float read (float delay, int size) const noexcept
    {
        const float pos = (float) w - delay;
        const float fl = std::floor (pos);
        const float f = pos - fl;
        auto at = [&] (int k) { int idx = ((int) fl + k) % size; if (idx < 0) idx += size; return ring[(size_t) idx]; };
        const float y0 = at (-1), y1 = at (0), y2 = at (1), y3 = at (2);
        const float c0 = y1, c1 = 0.5f * (y2 - y0), c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3, c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        return ((c3 * f + c2) * f + c1) * f + c0;
    }
    float rate, depthSamples, centre, wet, dry, phase = 0.0f, phase2 = 0.25f;
    double sampleRate;
    int w = 0;
    std::vector<float> ring;
};

// ------------------------------------------------------------------------------------------------ delay
class DelayProcessor : public EffectProcessor
{
public:
    DelayProcessor (const EffectState& s, double sr)
        : delaySamples ((float) (s.values[delTime] * 0.001 * sr)), feedback (juce::jmin (0.9f, s.values[delFeedback] * 0.01f)),
          wet (s.values[delWet] * 0.01f), dry (s.values[delDry] * 0.01f)
    {
        const float tone = s.values[delTone];
        lp = tone < 15999.0f ? lowpassCoef (tone, sr) : 1.0f;
        ring.assign ((size_t) (delaySamples + 4.0f), 0.0f);
    }

    void process (float* d, int n) override
    {
        const int size = (int) ring.size();
        for (int i = 0; i < n; ++i)
        {
            float pos = (float) w - delaySamples;
            if (pos < 0.0f) pos += (float) size;
            const int i0 = (int) pos;
            const float f = pos - (float) i0;
            const float y = ring[(size_t) i0 % (size_t) size] * (1.0f - f) + ring[(size_t) (i0 + 1) % (size_t) size] * f;
            state += lp * (y - state);                       // tone control inside the feedback loop
            ring[(size_t) w] = d[i] + feedback * state;      // loop gain < 1 (feedback <= 0.9, low-pass <= 1)
            if (++w >= size) w = 0;
            d[i] = dry * d[i] + wet * y;
        }
    }
private:
    float delaySamples, feedback, wet, dry, lp, state = 0.0f;
    int w = 0;
    std::vector<float> ring;
};

// ------------------------------------------------------------------------------------------------ reverb
// Schroeder/Freeverb structure (8 damped combs + 4 all-pass). Room size scales the delay lengths; decay sets the RT60
// from which every comb's feedback is derived, so size and decay are independent. Each comb's input is scaled to
// unit energy gain, so wet = 100 % has about the same level as the dry signal for any decay.
class ReverbProcessor : public EffectProcessor
{
public:
    ReverbProcessor (const EffectState& s, double sr)
        : wet (s.values[revWet] * 0.01f), dry (s.values[revDry] * 0.01f)
    {
        static constexpr int combLen[8] = { 1116, 1188, 1277, 1356, 1422, 1491, 1557, 1617 };
        static constexpr int apLen[4]   = { 556, 441, 341, 225 };
        const float scale = (float) (sr / 44100.0) * (0.6f + 0.9f * s.values[revSize] * 0.01f);
        const float rt60 = juce::jmax (0.1f, s.values[revDecay]);
        damp = juce::jlimit (0.0f, 0.85f, s.values[revDamping] * 0.01f * 0.8f);
        for (int i = 0; i < 8; ++i)
        {
            Comb c;
            c.buf.assign ((size_t) juce::jmax (8, (int) std::lround (combLen[i] * scale)), 0.0f);
            c.fb = juce::jmin (0.985f, std::pow (10.0f, -3.0f * (float) c.buf.size() / ((float) sr * rt60)));
            c.inGain = std::sqrt (juce::jmax (0.0f, 1.0f - c.fb * c.fb)) / std::sqrt (8.0f);
            combs[(size_t) i] = std::move (c);
        }
        for (int i = 0; i < 4; ++i)
            aps[(size_t) i].buf.assign ((size_t) juce::jmax (4, (int) std::lround (apLen[i] * scale)), 0.0f);
    }

    void process (float* d, int n) override
    {
        for (int i = 0; i < n; ++i)
        {
            const float x = d[i];
            float acc = 0.0f;
            for (auto& c : combs)
            {
                const float out = c.buf[(size_t) c.pos];
                c.filt = out * (1.0f - damp) + c.filt * damp;
                c.buf[(size_t) c.pos] = x * c.inGain + c.filt * c.fb;
                if (++c.pos >= (int) c.buf.size()) c.pos = 0;
                acc += out;
            }
            for (auto& a : aps)             // Schroeder all-pass, g = 0.5: unit gain at every frequency
            {
                const float buffered = a.buf[(size_t) a.pos];
                const float w = acc + 0.5f * buffered;
                a.buf[(size_t) a.pos] = w;
                if (++a.pos >= (int) a.buf.size()) a.pos = 0;
                acc = buffered - 0.5f * w;
            }
            d[i] = dry * x + wet * acc * outputCalibration;
        }
    }
private:
    struct Comb { std::vector<float> buf; int pos = 0; float filt = 0.0f, fb = 0.0f, inGain = 0.0f; };
    struct Allpass { std::vector<float> buf; int pos = 0; };
    std::array<Comb, 8> combs;
    std::array<Allpass, 4> aps;
    // measured: with the default settings a noise input comes out about 4 dB quieter than it went in, because the
    // damped comb loops lose energy; this brings wet = 100 % back to roughly the level of the dry signal.
    static constexpr float outputCalibration = 1.6f;
    float wet, dry, damp = 0.4f;
};
}

// ==================================================================================================================
std::unique_ptr<EffectProcessor> createProcessor (EffectId id, const EffectState& s, double sr)
{
    if (s.values.size() != infoFor (id).params.size())
        return nullptr;
    switch (id)
    {
        case EffectId::pitch:
            if (std::abs (s.values[pitchSemitones]) < 1.0e-3f && std::abs (s.values[formantSemitones]) < 1.0e-3f)
                return nullptr;
            return std::make_unique<PitchProcessor> (s, sr);
        case EffectId::eq:
        {
            auto p = std::make_unique<EqProcessor> (s, sr);
            if (p->empty()) return nullptr;
            return p;
        }
        case EffectId::noiseReduction: return nullptr;
        case EffectId::gate:           return std::make_unique<GateProcessor> (s, sr);
        case EffectId::compressor:
            if (s.values[compRatio] <= 1.001f && std::abs (s.values[compMakeup]) < 1.0e-3f) return nullptr;
            return std::make_unique<CompressorProcessor> (s, sr);
        case EffectId::distortion:
            if (s.values[distWet] <= 0.0f && std::abs (s.values[distDry] - 100.0f) < 1.0e-3f) return nullptr;
            return std::make_unique<DistortionProcessor> (s, sr);
        case EffectId::chorus:
            if (s.values[choWet] <= 0.0f && std::abs (s.values[choDry] - 100.0f) < 1.0e-3f) return nullptr;
            return std::make_unique<ChorusProcessor> (s, sr);
        case EffectId::delay:
            if (s.values[delWet] <= 0.0f && std::abs (s.values[delDry] - 100.0f) < 1.0e-3f) return nullptr;
            return std::make_unique<DelayProcessor> (s, sr);
        case EffectId::reverb:
            if (s.values[revWet] <= 0.0f && std::abs (s.values[revDry] - 100.0f) < 1.0e-3f) return nullptr;
            return std::make_unique<ReverbProcessor> (s, sr);
    }
    return nullptr;
}

double effectTailSeconds (EffectId id, const EffectState& s)
{
    if (! s.active() || s.values.size() != infoFor (id).params.size())
        return 0.0;
    switch (id)
    {
        case EffectId::delay:
        {
            if (s.values[delWet] <= 0.0f) return 0.0;
            const double t = s.values[delTime] * 0.001;
            const double fb = juce::jmin (0.9f, s.values[delFeedback] * 0.01f);
            const double repeats = fb > 0.01 ? juce::jmin (30.0, std::ceil (std::log (0.001) / std::log (fb))) : 1.0;
            return juce::jmin (8.0, t * (repeats + 1.0));
        }
        case EffectId::reverb:  return s.values[revWet] > 0.0f ? juce::jmin (10.0, (double) s.values[revDecay] + 0.3) : 0.0;
        case EffectId::chorus:  return s.values[choWet] > 0.0f ? 0.05 : 0.0;
        case EffectId::pitch:
        case EffectId::eq:
        case EffectId::noiseReduction:
        case EffectId::gate:
        case EffectId::compressor:
        case EffectId::distortion: return 0.0;
    }
    return 0.0;
}

// ==================================================================================================================
bool NoiseReducer::run (float* x, int n, double sr, float intensity, float sensitivity,
                        const std::atomic<bool>* cancel, const std::function<void (float)>& progress)
{
    constexpr int order = 10, N = 1 << order, hop = N / 4, bins = N / 2 + 1;
    constexpr int histBins = 64;
    constexpr float histLo = -120.0f, histStep = 2.5f;
    juce::ignoreUnused (sr);
    if (n < N || intensity <= 0.0f)
        return true;

    intensity = juce::jlimit (0.0f, 1.0f, intensity);
    sensitivity = juce::jlimit (0.0f, 1.0f, sensitivity);

    juce::dsp::FFT fft (order);
    std::vector<float> window ((size_t) N);
    for (int k = 0; k < N; ++k)
        window[(size_t) k] = std::sqrt (0.5f - 0.5f * std::cos (2.0f * pi * (float) k / (float) N));

    // zero padded copy so the first and last samples are covered by full frames
    std::vector<float> padded ((size_t) (n + 2 * N), 0.0f);
    std::copy (x, x + n, padded.begin() + N);
    const int paddedLen = (int) padded.size();
    const int lastStart = paddedLen - N;

    std::vector<std::complex<float>> in ((size_t) N), spec ((size_t) N);
    auto analyse = [&] (int start)
    {
        for (int k = 0; k < N; ++k)
            in[(size_t) k] = { padded[(size_t) (start + k)] * window[(size_t) k], 0.0f };
        fft.perform (in.data(), spec.data(), false);
    };

    // ---- pass 1: per-bin histogram of frame magnitudes (frames that lie fully inside the real signal)
    std::vector<int> hist ((size_t) bins * histBins, 0);
    int frames = 0;
    for (int s = N; s + N <= N + n; s += hop)
    {
        if (cancel != nullptr && (frames & 63) == 0 && cancel->load()) return false;
        analyse (s);
        for (int k = 0; k < bins; ++k)
        {
            const float db = gainToDb (std::abs (spec[(size_t) k]));
            const int b = juce::jlimit (0, histBins - 1, (int) ((db - histLo) / histStep));
            ++hist[(size_t) k * histBins + (size_t) b];
        }
        ++frames;
        if (progress && (frames & 127) == 0) progress (0.35f * (float) (s - N) / (float) n);
    }

    // noise power per bin: 20th percentile of the magnitude, corrected from a Rayleigh percentile to mean power
    std::vector<float> noise ((size_t) bins, 0.0f);
    const int target = juce::jmax (1, (int) std::lround (0.2 * frames));
    for (int k = 0; k < bins; ++k)
    {
        int cum = 0, b = 0;
        for (; b < histBins - 1; ++b)
        {
            cum += hist[(size_t) k * histBins + (size_t) b];
            if (cum >= target) break;
        }
        const float mag = std::pow (10.0f, (histLo + ((float) b + 0.5f) * histStep) / 20.0f);
        noise[(size_t) k] = mag * mag / 0.2231f;       // -ln(1 - 0.2)
    }
    {   // smooth over frequency (5 bins) to stabilise the estimate
        std::vector<float> sm (noise);
        for (int k = 0; k < bins; ++k)
        {
            float sum = 0.0f; int cnt = 0;
            for (int j = juce::jmax (0, k - 2); j <= juce::jmin (bins - 1, k + 2); ++j) { sum += noise[(size_t) j]; ++cnt; }
            sm[(size_t) k] = sum / (float) cnt;
        }
        noise.swap (sm);
    }

    // ---- pass 2: spectral subtraction gains, smoothed over time and frequency, overlap-add
    const float alpha = 1.0f + 2.0f * sensitivity * intensity;   // over-subtraction factor
    const float floorGain = dbToGain (-(6.0f + 24.0f * intensity));
    std::vector<float> out ((size_t) paddedLen, 0.0f), gain ((size_t) bins, 1.0f), smoothed ((size_t) bins, 1.0f), prev ((size_t) bins, 1.0f);
    int done = 0;
    const int totalFrames = lastStart / hop + 1;
    for (int s = 0; s <= lastStart; s += hop)
    {
        if (cancel != nullptr && (done & 63) == 0 && cancel->load()) return false;
        analyse (s);
        for (int k = 0; k < bins; ++k)
        {
            const float p = std::norm (spec[(size_t) k]) + 1.0e-12f;
            float g = std::sqrt (juce::jmax (0.0f, 1.0f - alpha * noise[(size_t) k] / p));
            g = juce::jlimit (floorGain, 1.0f, g);
            g = g > prev[(size_t) k] ? g : 0.65f * prev[(size_t) k] + 0.35f * g;      // fast open, slower close
            prev[(size_t) k] = g;
            gain[(size_t) k] = g;
        }
        for (int k = 0; k < bins; ++k)                                               // 3-tap smoothing across frequency
            smoothed[(size_t) k] = 0.25f * gain[(size_t) juce::jmax (0, k - 1)] + 0.5f * gain[(size_t) k]
                                 + 0.25f * gain[(size_t) juce::jmin (bins - 1, k + 1)];
        for (int k = 0; k < bins; ++k)
        {
            spec[(size_t) k] *= smoothed[(size_t) k];
            if (k > 0 && k < N / 2)
                spec[(size_t) (N - k)] = std::conj (spec[(size_t) k]);
        }
        fft.perform (spec.data(), in.data(), true);                                   // JUCE scales the inverse by 1/N
        for (int k = 0; k < N; ++k)
            out[(size_t) (s + k)] += in[(size_t) k].real() * window[(size_t) k] * 0.5f;   // sqrt-Hann at 75 % overlap sums to 2
        ++done;
        if (progress && (done & 127) == 0) progress (0.35f + 0.65f * (float) done / (float) totalFrames);
    }
    std::copy (out.begin() + N, out.begin() + N + n, x);
    return true;
}
}
