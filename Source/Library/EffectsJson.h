#pragma once
#include <juce_core/juce_core.h>
#include <optional>
#include "Effects/EffectsSettings.h"

namespace amm
{
namespace effectsjson
{
/** Stable key of an effect in stored files ("pitch", "eq", "noiseReduction", ...). Never rename these. */
const char* keyFor (EffectId);

juce::var toVar (const EffectsSettings&);
juce::String toJson (const EffectsSettings&);

/** Reads a stored configuration. Tolerant by design: unknown effects and parameters are ignored, missing ones keep their
    defaults, out-of-range numbers are clamped, and an invalid processing order falls back to the default order.
    Only something that is not an object at all is rejected (nullopt, with `error` set). */
std::optional<EffectsSettings> fromVar (const juce::var&, juce::String* error = nullptr);
std::optional<EffectsSettings> fromJson (const juce::String&, juce::String* error = nullptr);
}
}
