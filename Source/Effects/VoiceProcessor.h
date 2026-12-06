#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <atomic>
#include <functional>
#include "EffectsSettings.h"
#include "VoicePreset.h"

namespace amm
{
/** Result of processing a clip. */
struct ProcessedAudio
{
    juce::AudioBuffer<float> audio;   // mono
    float inputPeak = 0.0f;
    float outputPeak = 0.0f;
    bool cancelled = false;
};

/** Offline effects chain (pitch/formant, EQ, noise reduction, gate, compressor, distortion, chorus, delay, reverb in a
    configurable order, then an output limiter). Mono in, mono out.
    Pure function of its inputs (no global state), safe to run on a background thread. */
class VoiceProcessor
{
public:
    static constexpr float limiterCeilingDb = -1.0f;

    /** @param preset  the preset *already scaled* with VoicePreset::atIntensity().
        @param cancel  polled between blocks; set it from another thread to abort.
        @param progress called with 0..1 from the processing thread. */
    static ProcessedAudio process (const juce::AudioBuffer<float>& monoInput, double sampleRate,
                                   const VoicePreset& preset,
                                   const std::atomic<bool>* cancel = nullptr,
                                   const std::function<void (float)>& progress = {});

    /** The engine. Runs every active effect of `fx` in its chain order over a private copy of the input, then the
        output limiter. The input is never modified. Thread-safe: no shared state, everything is local to the call. */
    static ProcessedAudio process (const juce::AudioBuffer<float>& monoInput, double sampleRate,
                                   const EffectsSettings& fx,
                                   const std::atomic<bool>* cancel = nullptr,
                                   const std::function<void (float)>& progress = {});

    /** Seconds of silence appended so reverb / delay tails are not cut off. */
    static double tailSeconds (const EffectsSettings&);
    static double tailSeconds (const VoicePreset&);
};
}
