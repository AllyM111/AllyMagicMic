#include "VoiceProcessor.h"
#include "EffectProcessors.h"
#include <deque>

namespace amm
{
double VoiceProcessor::tailSeconds (const EffectsSettings& fx)
{
    double t = 0.0;
    for (int i = 0; i < numEffects; ++i)
        t += effectTailSeconds ((EffectId) i, fx.fx[(size_t) i]);
    return juce::jmin (20.0, t);
}

double VoiceProcessor::tailSeconds (const VoicePreset& p) { return tailSeconds (p.toEffects()); }

namespace
{
constexpr int blockSize = EffectProcessor::maxBlock;

// Look-ahead peak limiter working on a whole buffer. Gain is the smoothed minimum of the per-sample ceiling/|x| ratio
// over +-2 ms, so every peak is attenuated before it arrives and no sample can exceed the ceiling.
// A slow release stops the gain pumping on sustained peaks. Signals already under the ceiling are left untouched.
void limit (float* x, int n, float ceiling, double sr)
{
    bool needed = false;
    for (int i = 0; i < n && ! needed; ++i)
        needed = std::abs (x[i]) > ceiling;
    if (! needed)
        return;

    const int L = juce::jmax (1, (int) std::lround (0.002 * sr));
    std::vector<float> target ((size_t) n), minimum ((size_t) n), gain ((size_t) n);
    for (int i = 0; i < n; ++i)
        target[(size_t) i] = std::abs (x[i]) > ceiling ? ceiling / std::abs (x[i]) : 1.0f;

    // sliding minimum over [i-L, i+L] (monotonic deque)
    std::deque<int> dq;
    int next = 0;
    for (int i = 0; i < n; ++i)
    {
        const int hi = juce::jmin (n - 1, i + L);
        for (; next <= hi; ++next)
        {
            while (! dq.empty() && target[(size_t) dq.back()] >= target[(size_t) next]) dq.pop_back();
            dq.push_back (next);
        }
        while (dq.front() < i - L) dq.pop_front();
        minimum[(size_t) i] = target[(size_t) dq.front()];
    }

    // moving average of that over the same width
    std::vector<double> prefix ((size_t) n + 1, 0.0);
    for (int i = 0; i < n; ++i)
        prefix[(size_t) i + 1] = prefix[(size_t) i] + minimum[(size_t) i];
    for (int i = 0; i < n; ++i)
    {
        const int lo = juce::jmax (0, i - L), hi = juce::jmin (n - 1, i + L);
        // samples outside the buffer count as unity gain
        const double outside = (double) ((i - L < 0 ? L - i : 0) + (i + L > n - 1 ? i + L - (n - 1) : 0));
        gain[(size_t) i] = (float) ((prefix[(size_t) hi + 1] - prefix[(size_t) lo] + outside) / (double) (2 * L + 1));
    }

    // release: gain may rise only slowly, but never above the safe value computed above
    const float release = 1.0f - std::exp (-1.0f / (float) (0.08 * sr));
    float g = 1.0f;
    for (int i = 0; i < n; ++i)
    {
        const float safe = gain[(size_t) i];
        g = safe < g ? safe : g + (1.0f - g) * release;
        g = juce::jmin (g, safe);
        x[i] *= g;
    }
}

}

ProcessedAudio VoiceProcessor::process (const juce::AudioBuffer<float>& in, double sr, const VoicePreset& preset,
                                        const std::atomic<bool>* cancel, const std::function<void (float)>& progress)
{
    return process (in, sr, preset.toEffects(), cancel, progress);
}

ProcessedAudio VoiceProcessor::process (const juce::AudioBuffer<float>& in, double sr, const EffectsSettings& fx,
                                        const std::atomic<bool>* cancel, const std::function<void (float)>& progress)
{
    ProcessedAudio result;
    const int inLen = in.getNumSamples();
    result.inputPeak = in.getNumChannels() > 0 ? in.getMagnitude (0, 0, inLen) : 0.0f;

    const int tail = (int) std::lround (tailSeconds (fx) * sr);
    const int total = inLen + tail;
    constexpr int slack = 8192;                  // room for the largest stage latency (pitch shifter: 1536)

    // Dedicated working copy: the input is never touched.
    juce::AudioBuffer<float> work (1, total + slack);
    work.clear();
    if (inLen > 0)
        work.copyFrom (0, 0, in, 0, 0, inLen);
    float* data = work.getWritePointer (0);

    // The stages that will run, in chain order. `pitch` is always first (EffectsSettings guarantees order[0]).
    struct Stage { EffectId id; std::unique_ptr<EffectProcessor> proc; };
    std::vector<Stage> stages;
    for (const auto id : fx.order)
    {
        if (! fx.isActive (id))
            continue;
        if (id == EffectId::noiseReduction)
            stages.push_back ({ id, nullptr });
        else if (auto p = createProcessor (id, fx.state (id), sr))
            stages.push_back ({ id, std::move (p) });
    }

    const int numStages = (int) stages.size();
    for (int si = 0; si < numStages; ++si)
    {
        auto& st = stages[(size_t) si];
        const float base = (float) si / (float) (juce::jmax (1, numStages)) * 0.95f;
        const float span = 0.95f / (float) juce::jmax (1, numStages);
        auto report = [&] (float f) { if (progress) progress (base + span * f); };

        if (st.id == EffectId::noiseReduction)
        {
            if (! NoiseReducer::run (data, total, sr, fx.get (st.id, fxp::nrIntensity) * 0.01f,
                                     fx.get (st.id, fxp::nrSensitivity) * 0.01f, cancel, report))
            {
                result.cancelled = true;
                return result;
            }
            continue;
        }

        const int lat = st.proc->latencySamples();
        const int len = total + lat;
        juce::FloatVectorOperations::clear (data + total, lat);         // the flushed tail must be silence
        for (int pos = 0; pos < len; pos += blockSize)
        {
            if (cancel != nullptr && cancel->load())
            {
                result.cancelled = true;
                return result;
            }
            const int n = juce::jmin (blockSize, len - pos);
            st.proc->process (data + pos, n);
            report ((float) (pos + n) / (float) len);
        }
        if (lat > 0)                                                    // line the output up with the input again
        {
            std::memmove (data, data + lat, sizeof (float) * (size_t) total);
            juce::FloatVectorOperations::clear (data + total, lat);
        }
    }

    result.audio.setSize (1, total);
    if (total > 0)
        result.audio.copyFrom (0, 0, work, 0, 0, total);
    float* out = result.audio.getWritePointer (0);
    for (int i = 0; i < total; ++i)
        if (! std::isfinite (out[i])) out[i] = 0.0f;

    // ---- output protection: look-ahead limiter, an exact no-op when the signal is already below the ceiling
    const float ceiling = juce::Decibels::decibelsToGain (limiterCeilingDb);
    limit (out, total, ceiling, sr);
    float peak = total > 0 ? result.audio.getMagnitude (0, 0, total) : 0.0f;
    if (peak > ceiling)     // numerical safety net, should never trigger
    {
        result.audio.applyGain (ceiling / peak);
        peak = ceiling;
    }
    result.outputPeak = peak;
    if (progress) progress (1.0f);
    return result;
}
}
