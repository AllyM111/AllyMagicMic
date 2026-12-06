#include "EffectsSettings.h"

namespace amm
{
namespace
{
using P = ParamInfo;

const std::array<EffectInfo, numEffects>& table()
{
    static const std::array<EffectInfo, numEffects> t {{
        { EffectId::pitch, "Pitch & Formant", "Moves the voice up or down, and changes its body independently.", {
            P { "Pitch",   "st", -12, 12, 0, 0, 0.1f, false, "Raises or lowers the voice. 12 st is one octave." },
            P { "Formant", "st", -12, 12, 0, 0, 0.1f, false, "Changes the voice's body and size without changing its pitch." } } },

        { EffectId::eq, "Equalizer", "Shape the tone: rumble filter, low, mid, presence and high bands, with Q.", {
            P { "High-pass",     "Hz",  20,  400,   20,   20, 1, true,  "Removes rumble below this frequency. 20 Hz = off." },
            P { "Low freq",      "Hz",  40,  500,  180,  180, 1, true,  "Corner frequency of the low shelf." },
            P { "Low gain",      "dB", -15,   15,    0,    0, 0.1f, false, "Boost or cut below the low frequency." },
            P { "Mid freq",      "Hz", 200, 5000, 1000, 1000, 1, true,  "Centre frequency of the mid band." },
            P { "Mid gain",      "dB", -15,   15,    0,    0, 0.1f, false, "Boost or cut around the mid frequency." },
            P { "Mid Q",         "",   0.3f,  5,    1,    1, 0.05f, false, "Narrowness of the mid band. Higher = narrower." },
            P { "Presence freq", "Hz", 1500, 8000, 3000, 3000, 1, true,  "Centre frequency of the presence band (clarity)." },
            P { "Presence gain", "dB", -15,   15,    0,    0, 0.1f, false, "Boost or cut around the presence frequency." },
            P { "Presence Q",    "",   0.3f,  5, 0.9f, 0.9f, 0.05f, false, "Narrowness of the presence band." },
            P { "High freq",     "Hz", 2000, 16000, 7000, 7000, 1, true, "Corner frequency of the high shelf." },
            P { "High gain",     "dB", -15,   15,    0,    0, 0.1f, false, "Boost or cut above the high frequency (air)." },
            P { "Low-pass",      "Hz", 2000, 20000, 20000, 20000, 1, true, "Removes everything above this frequency. 20 kHz = off." } } },

        { EffectId::noiseReduction, "Noise Reduction", "Spectral noise reduction. Learns the background noise from the quietest parts of the clip.", {
            P { "Intensity",   "%", 0, 100, 60,  0, 1, false, "How much noise is removed. Higher = cleaner but can sound thinner." },
            P { "Sensitivity", "%", 0, 100, 50, 50, 1, false, "How aggressively noise is judged. Raise for steady hiss, lower to protect quiet speech." } } },

        { EffectId::gate, "Noise Gate", "Turns the sound down between phrases, with look-ahead so word starts are not cut.", {
            P { "Threshold", "dB", -80,   0, -50, -80, 0.5f, false, "Sound below this level is treated as background." },
            P { "Attack",    "ms", 0.1f, 50,   5,   5, 0.1f, true,  "How quickly the gate opens." },
            P { "Hold",      "ms",   0, 500,  60,  60, 1, false, "How long the gate stays open after the sound drops." },
            P { "Release",   "ms",   5, 1000, 150, 150, 1, true,  "How slowly the gate closes." },
            P { "Range",     "dB",   0,  80,  40,   0, 1, false, "How far the gate turns the sound down when closed." } } },

        { EffectId::compressor, "Compressor", "Evens out loud and quiet parts.", {
            P { "Threshold", "dB", -60, 0, -18, 0, 0.5f, false, "Level above which compression starts." },
            P { "Ratio",     ":1",  1, 20,   3, 1, 0.1f, false, "How strongly the level above the threshold is reduced." },
            P { "Attack",    "ms", 0.1f, 200, 10, 10, 0.1f, true, "How fast the compressor reacts to loud sounds." },
            P { "Release",   "ms", 10, 1000, 120, 120, 1, true,  "How fast it lets go." },
            P { "Knee",      "dB",  0,  24,   6,   6, 0.5f, false, "Softness of the transition at the threshold." },
            P { "Makeup",    "dB",  0,  24,   0,   0, 0.5f, false, "Gain added after compression." } } },

        { EffectId::distortion, "Distortion", "Saturation from warm to harsh.", {
            P { "Drive",     "dB",   0,   36,    8,     0, 0.5f, false, "How hard the signal is pushed into the distortion." },
            P { "Intensity", "%",    0,  100,   40,     0, 1, false, "Character: 0 % is soft saturation, 100 % is hard clipping." },
            P { "Tone",      "Hz", 500, 16000, 9000, 16000, 10, true, "Low-pass on the distorted sound. Lower = darker." },
            P { "Wet",       "%",    0,  100,   50,     0, 1, false, "Amount of distorted sound." },
            P { "Dry",       "%",    0,  100,  100,   100, 1, false, "Amount of untouched sound." } } },

        { EffectId::chorus, "Chorus", "Two gently moving copies of the voice for width and thickness.", {
            P { "Rate",  "Hz", 0.1f, 5, 0.8f, 0.8f, 0.01f, true, "Speed of the modulation." },
            P { "Depth", "%",  0, 100, 50, 0, 1, false, "Amount of modulation." },
            P { "Wet",   "%",  0, 100, 40, 0, 1, false, "Amount of chorus sound." },
            P { "Dry",   "%",  0, 100, 100, 100, 1, false, "Amount of untouched sound." } } },

        { EffectId::delay, "Echo / Delay", "Repeats of the voice with controlled feedback.", {
            P { "Time",     "ms",   20, 1500, 350,   350, 1, true,  "Time between repeats." },
            P { "Feedback", "%",     0,   90,  35,     0, 1, false, "How many repeats follow. Limited to 90 % so it can never run away." },
            P { "Tone",     "Hz", 1000, 16000, 6000, 16000, 10, true, "Darkens the repeats as they recirculate (the first echo stays clear). Lower = more distant echoes." },
            P { "Wet",      "%",     0,  100,  30,     0, 1, false, "Amount of echo." },
            P { "Dry",      "%",     0,  100, 100,   100, 1, false, "Amount of untouched sound." } } },

        { EffectId::reverb, "Reverb", "Adds the sound of a room around the voice.", {
            P { "Room size", "%",   0, 100,  50,  50, 1, false, "Size of the simulated room." },
            P { "Decay",     "s", 0.2f, 8, 1.8f, 0.2f, 0.05f, true, "How long the reverb takes to fade away." },
            P { "Damping",   "%",   0, 100,  50,  50, 1, false, "How quickly high frequencies die away. Higher = warmer." },
            P { "Wet",       "%",   0, 100,  25,   0, 1, false, "Amount of reverb." },
            P { "Dry",       "%",   0, 100, 100, 100, 1, false, "Amount of untouched sound." } } },
    }};
    return t;
}
}

const EffectInfo& infoFor (EffectId id) { return table()[(size_t) indexOf (id)]; }

EffectsSettings::EffectsSettings()
{
    for (int i = 0; i < numEffects; ++i)
        order[(size_t) i] = (EffectId) i;
    resetAll();
}

float EffectsSettings::get (EffectId id, int p) const
{
    const auto& v = state (id).values;
    return p >= 0 && p < (int) v.size() ? v[(size_t) p] : 0.0f;
}

void EffectsSettings::set (EffectId id, int p, float value)
{
    const auto& params = infoFor (id).params;
    if (p < 0 || p >= (int) params.size() || ! std::isfinite (value))
        return;
    state (id).values[(size_t) p] = juce::jlimit (params[(size_t) p].min, params[(size_t) p].max, value);
}

bool EffectsSettings::anyActive() const noexcept
{
    for (const auto& s : fx)
        if (s.active())
            return true;
    return false;
}

void EffectsSettings::resetEffect (EffectId id)
{
    auto& s = state (id);
    s.values.clear();
    for (const auto& p : infoFor (id).params)
        s.values.push_back (p.def);
}

void EffectsSettings::resetAll()
{
    for (int i = 0; i < numEffects; ++i)
    {
        order[(size_t) i] = (EffectId) i;
        fx[(size_t) i].enabled = false;
        fx[(size_t) i].bypassed = false;
        resetEffect ((EffectId) i);
    }
}

int EffectsSettings::positionOf (EffectId id) const noexcept
{
    for (int i = 0; i < numEffects; ++i)
        if (order[(size_t) i] == id)
            return i;
    return 0;
}

bool EffectsSettings::move (EffectId id, int direction)
{
    if (id == EffectId::pitch || direction == 0)
        return false;
    const int pos = positionOf (id);
    const int target = pos + (direction < 0 ? -1 : 1);
    if (target < 1 || target >= numEffects)     // index 0 belongs to the pitch stage
        return false;
    std::swap (order[(size_t) pos], order[(size_t) target]);
    return true;
}

EffectsSettings EffectsSettings::atIntensity (float intensity) const
{
    EffectsSettings out = *this;
    const float t = juce::jlimit (0.0f, 1.0f, intensity);
    if (t <= 0.0f)
    {
        out.resetAll();
        return out;
    }
    for (int i = 0; i < numEffects; ++i)
    {
        const auto& params = infoFor ((EffectId) i).params;
        auto& v = out.fx[(size_t) i].values;
        for (size_t p = 0; p < params.size(); ++p)
            v[p] = params[p].neutral + (v[p] - params[p].neutral) * t;
    }
    return out;
}

EffectsSettings EffectsSettings::onlyEffect (EffectId id) const
{
    EffectsSettings out = *this;
    for (auto& s : out.fx)
        s.enabled = false;
    out.state (id).enabled = true;
    out.state (id).bypassed = false;
    return out;
}

juce::String EffectsSettings::summary() const
{
    juce::StringArray parts;
    for (int i = 0; i < numEffects; ++i)
    {
        const auto id = order[(size_t) i];
        if (! isActive (id))
            continue;
        switch (id)
        {
            case EffectId::pitch:          parts.add ("pitch/formant"); break;
            case EffectId::eq:             parts.add ("EQ"); break;
            case EffectId::noiseReduction: parts.add ("noise reduction"); break;
            case EffectId::gate:           parts.add ("gate"); break;
            case EffectId::compressor:     parts.add ("compressor"); break;
            case EffectId::distortion:     parts.add ("distortion"); break;
            case EffectId::chorus:         parts.add ("chorus"); break;
            case EffectId::delay:          parts.add ("delay"); break;
            case EffectId::reverb:         parts.add ("reverb"); break;
        }
    }
    return parts.isEmpty() ? juce::String ("no processing") : parts.joinIntoString (", ");
}

juce::String EffectsSettings::describe (EffectId id) const
{
    auto g = [&] (int p) { return get (id, p); };
    auto num = [] (float v, int dp = 0) { return juce::String (v, dp); };
    auto signedDb = [&] (float v) { return (v > 0 ? "+" : "") + num (v, 1) + " dB"; };
    using namespace fxp;
    switch (id)
    {
        case EffectId::pitch:
            return "Pitch " + (g (pitchSemitones) > 0 ? juce::String ("+") : juce::String()) + num (g (pitchSemitones), 1)
                   + " st, formant " + (g (formantSemitones) > 0 ? juce::String ("+") : juce::String()) + num (g (formantSemitones), 1) + " st";
        case EffectId::eq:
        {
            juce::StringArray b;
            if (g (eqHighPass) > 20.5f)  b.add ("HP " + num (g (eqHighPass)) + " Hz");
            if (std::abs (g (eqLowGain)) > 0.05f)  b.add ("Low " + signedDb (g (eqLowGain)));
            if (std::abs (g (eqMidGain)) > 0.05f)  b.add ("Mid " + signedDb (g (eqMidGain)));
            if (std::abs (g (eqPresGain)) > 0.05f) b.add ("Pres " + signedDb (g (eqPresGain)));
            if (std::abs (g (eqHighGain)) > 0.05f) b.add ("High " + signedDb (g (eqHighGain)));
            if (g (eqLowPass) < 19999.0f) b.add ("LP " + num (g (eqLowPass)) + " Hz");
            return b.isEmpty() ? juce::String ("Flat") : b.joinIntoString (", ");
        }
        case EffectId::noiseReduction:
            return "Intensity " + num (g (nrIntensity)) + " %, sensitivity " + num (g (nrSensitivity)) + " %";
        case EffectId::gate:
            return "Threshold " + num (g (gateThreshold), 1) + " dB, range " + num (g (gateRange)) + " dB, "
                   + num (g (gateAttack), 1) + "/" + num (g (gateHold)) + "/" + num (g (gateRelease)) + " ms";
        case EffectId::compressor:
            return "Threshold " + num (g (compThreshold), 1) + " dB, " + num (g (compRatio), 1) + ":1, "
                   + num (g (compAttack), 1) + "/" + num (g (compRelease)) + " ms, makeup " + num (g (compMakeup), 1) + " dB";
        case EffectId::distortion:
            return "Drive " + num (g (distDrive), 1) + " dB, intensity " + num (g (distIntensity)) + " %, wet " + num (g (distWet)) + " %";
        case EffectId::chorus:
            return "Rate " + num (g (choRate), 2) + " Hz, depth " + num (g (choDepth)) + " %, wet " + num (g (choWet)) + " %";
        case EffectId::delay:
            return num (g (delTime)) + " ms, feedback " + num (g (delFeedback)) + " %, wet " + num (g (delWet)) + " %";
        case EffectId::reverb:
            return "Size " + num (g (revSize)) + " %, decay " + num (g (revDecay), 1) + " s, wet " + num (g (revWet)) + " %";
    }
    return {};
}

bool EffectsSettings::operator== (const EffectsSettings& o) const
{
    if (order != o.order)
        return false;
    for (size_t i = 0; i < fx.size(); ++i)
        if (fx[i].enabled != o.fx[i].enabled || fx[i].bypassed != o.fx[i].bypassed || fx[i].values != o.fx[i].values)
            return false;
    return true;
}
}
