#pragma once
#include <juce_core/juce_core.h>
#include <vector>
#include "EffectsSettings.h"

namespace amm
{
/** Everything the Voice Changer chain needs. All values describe the preset at 100 % intensity. */
struct VoicePreset
{
    juce::String id;
    juce::String name;
    juce::String description;

    float pitchSemitones   = 0.0f;   // fundamental frequency
    float formantSemitones = 0.0f;   // vocal-tract size, independent of pitch
    float lowShelfDb  = 0.0f;        // 180 Hz shelf, body / warmth
    float presenceDb  = 0.0f;        // 3 kHz bell, clarity
    float highShelfDb = 0.0f;        // 7 kHz shelf, air / brightness
    float highPassHz  = 0.0f;        // 0 = off (used for radio / telephone character)
    float lowPassHz   = 0.0f;        // 0 = off
    float compThresholdDb = 0.0f;    // 0 dB threshold + ratio 1 = no compression
    float compRatio       = 1.0f;
    float makeupDb        = 0.0f;
    float reverbMix       = 0.0f;    // 0..1 wet amount
    float reverbRoom      = 0.4f;

    /** Sound-design presets (Phase 3) describe the whole chain directly. When hasFx is false the preset is one of the
        Milestone 2 presets, described by the flat fields above, and toEffects() converts it. */
    bool hasFx = false;
    EffectsSettings fx;

    /** The chain this preset stands for. Both kinds end up as the same EffectsSettings, so there is one engine. */
    EffectsSettings toEffects() const;

    bool changesPitchOrFormant() const noexcept { return ! juce::exactlyEqual (pitchSemitones, 0.0f) || ! juce::exactlyEqual (formantSemitones, 0.0f); }

    /** Blend from "no effect" (0) to this preset at full strength (1). Every parameter is interpolated
        from its neutral value, so intensity 0 is an exact bypass and 1 is the preset as designed. */
    VoicePreset atIntensity (float intensity) const;

    /** Short human-readable summary of what the preset does, e.g. "Pitch -3.0 st, formant -2.5 st, EQ, compressor, reverb". */
    juce::String summary() const;
};

namespace presets
{
const std::vector<VoicePreset>& all();
const VoicePreset* findById (const juce::String& id);
inline constexpr const char* defaultId = "natural";
}
}
