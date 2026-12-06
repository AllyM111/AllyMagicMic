#pragma once
#include <juce_core/juce_core.h>
#include <array>
#include <vector>

namespace amm
{
/** The effects of the chain. `pitch` is the Milestone 2 pitch/formant engine, now one stage among the others. */
enum class EffectId { pitch, eq, noiseReduction, gate, compressor, distortion, chorus, delay, reverb };
constexpr int numEffects = 9;

/** Parameter indices per effect (index into EffectState::values). */
namespace fxp
{
enum Pitch      { pitchSemitones, formantSemitones };
enum Eq         { eqHighPass, eqLowFreq, eqLowGain, eqMidFreq, eqMidGain, eqMidQ, eqPresFreq, eqPresGain, eqPresQ,
                  eqHighFreq, eqHighGain, eqLowPass };
enum NoiseRed   { nrIntensity, nrSensitivity };
enum Gate       { gateThreshold, gateAttack, gateHold, gateRelease, gateRange };
enum Compressor { compThreshold, compRatio, compAttack, compRelease, compKnee, compMakeup };
enum Distortion { distDrive, distIntensity, distTone, distWet, distDry };
enum Chorus     { choRate, choDepth, choWet, choDry };
enum Delay      { delTime, delFeedback, delTone, delWet, delDry };
enum Reverb     { revSize, revDecay, revDamping, revWet, revDry };
}

/** Description of one adjustable parameter. The UI, the tests and the presets are all driven by this table. */
struct ParamInfo
{
    const char* label;
    const char* unit;
    float min, max;
    float def;       // what "Reset" restores
    float neutral;   // value at which the parameter does nothing; used to scale presets by intensity
    float step;
    bool logScale;
    const char* tip;
};

struct EffectInfo
{
    EffectId id;
    const char* name;
    const char* description;
    std::vector<ParamInfo> params;
};

const EffectInfo& infoFor (EffectId);
inline int indexOf (EffectId id) noexcept { return (int) id; }

struct EffectState
{
    bool enabled = false;    // part of the chain at all
    bool bypassed = false;   // temporarily skipped, settings are kept (for A/B comparison)
    std::vector<float> values;

    bool active() const noexcept { return enabled && ! bypassed; }
};

/** Complete, copyable description of an effects chain: what is on, every parameter, and the order.
    A plain value type: the UI edits its own copy, and each processing job receives a private copy, so no
    parameter is ever shared between the message thread and a processing thread. */
struct EffectsSettings
{
    EffectsSettings();

    std::array<EffectState, numEffects> fx;
    std::array<EffectId, numEffects> order;   // processing order; order[0] is always `pitch`

    EffectState& state (EffectId id) noexcept             { return fx[(size_t) indexOf (id)]; }
    const EffectState& state (EffectId id) const noexcept { return fx[(size_t) indexOf (id)]; }

    float get (EffectId, int param) const;
    /** Sets a parameter, clamped to its range (NaN is ignored). */
    void set (EffectId, int param, float value);
    void setEnabled (EffectId id, bool e) noexcept  { state (id).enabled = e; }
    void setBypassed (EffectId id, bool b) noexcept { state (id).bypassed = b; }
    bool isActive (EffectId id) const noexcept      { return state (id).active(); }
    bool anyActive() const noexcept;

    void resetEffect (EffectId);   // parameters back to defaults, enabled / bypass unchanged
    void resetAll();               // everything off, defaults, default order

    int positionOf (EffectId) const noexcept;
    /** Moves one step earlier (-1) or later (+1). The pitch stage stays first and nothing can move before it. */
    bool move (EffectId, int direction);

    /** Blend every enabled effect from "does nothing" (0) to these settings (1). 0 disables everything. */
    EffectsSettings atIntensity (float) const;

    /** Settings with only `id` active (enabled, not bypassed); every other effect off. Used for "solo" preview. */
    EffectsSettings onlyEffect (EffectId id) const;

    juce::String summary() const;                 // "EQ, compressor, reverb" or "no processing"
    juce::String describe (EffectId) const;       // short current-settings text for one effect
    bool operator== (const EffectsSettings&) const;
};
}
