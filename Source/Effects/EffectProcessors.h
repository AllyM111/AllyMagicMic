#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <atomic>
#include <functional>
#include <memory>
#include "EffectsSettings.h"

namespace amm
{
/** One streaming (block-based, in-place, mono) effect. Created per processing job from a snapshot of the settings,
    so nothing here is shared with the UI. process() never allocates for blocks up to maxBlock samples. */
class EffectProcessor
{
public:
    static constexpr int maxBlock = 4096;
    virtual ~EffectProcessor() = default;

    /** Samples by which the output is delayed relative to the input. The chain compensates for it. */
    virtual int latencySamples() const { return 0; }
    virtual void process (float* data, int numSamples) = 0;
};

/** Creates the streaming processor for `id`, or nullptr when the effect would do nothing with these settings
    or when the effect is not a streaming one (noise reduction, see NoiseReducer). */
std::unique_ptr<EffectProcessor> createProcessor (EffectId id, const EffectState& state, double sampleRate);

/** Seconds of extra output an effect needs after the input ends so its tail is not cut off (0 for most). */
double effectTailSeconds (EffectId id, const EffectState& state);

/** Whole-clip spectral noise reduction (limitation: a perfectly steady tone or hum that fills most of the clip looks like noise and is reduced too) (STFT 1024 / hop 256). The noise spectrum is learned per frequency bin from the
    quietest 20 % of the clip's frames, so it needs the whole clip and runs offline. Not streaming.
    Returns false if cancelled. */
struct NoiseReducer
{
    static bool run (float* data, int numSamples, double sampleRate, float intensity01, float sensitivity01,
                     const std::atomic<bool>* cancel = nullptr, const std::function<void (float)>& progress = {});
};
}
