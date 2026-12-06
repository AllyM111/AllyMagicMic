
#include "VoicePreset.h"

namespace amm
{
namespace
{
float mix (float neutral, float full, float t)
{
    return neutral + (full - neutral) * t;
}
}

VoicePreset VoicePreset::atIntensity (float intensity) const
{
    const float t = juce::jlimit (0.0f, 1.0f, intensity);
    VoicePreset p = *this;

    if (hasFx)
    {
        p.fx = fx.atIntensity (t);
        return p;
    }

    p.pitchSemitones   = mix (0.0f, pitchSemitones, t);
    p.formantSemitones = mix (0.0f, formantSemitones, t);
    p.lowShelfDb       = mix (0.0f, lowShelfDb, t);
    p.presenceDb       = mix (0.0f, presenceDb, t);
    p.highShelfDb      = mix (0.0f, highShelfDb, t);
    p.compThresholdDb  = mix (0.0f, compThresholdDb, t);
    p.compRatio        = mix (1.0f, compRatio, t);
    p.makeupDb         = mix (0.0f, makeupDb, t);
    p.reverbMix        = mix (0.0f, reverbMix, t);

    p.highPassHz = t > 0.0f && highPassHz > 0.0f
        ? mix (20.0f, highPassHz, t) : 0.0f;

    p.lowPassHz = t > 0.0f && lowPassHz > 0.0f
        ? mix (20000.0f, lowPassHz, t) : 0.0f;

    return p;
}

EffectsSettings VoicePreset::toEffects() const
{
    if (hasFx)
        return fx;

    EffectsSettings e;

    if (changesPitchOrFormant())
    {
        e.setEnabled (EffectId::pitch, true);
        e.set (EffectId::pitch, fxp::pitchSemitones, pitchSemitones);
        e.set (EffectId::pitch, fxp::formantSemitones, formantSemitones);
    }

    const bool eq =
        ! juce::exactlyEqual (lowShelfDb, 0.0f)
        || ! juce::exactlyEqual (presenceDb, 0.0f)
        || ! juce::exactlyEqual (highShelfDb, 0.0f)
        || highPassHz > 0.0f
        || lowPassHz > 0.0f;

    if (eq)
    {
        e.setEnabled (EffectId::eq, true);
        e.set (EffectId::eq, fxp::eqLowGain, lowShelfDb);
        e.set (EffectId::eq, fxp::eqPresGain, presenceDb);
        e.set (EffectId::eq, fxp::eqHighGain, highShelfDb);

        if (highPassHz > 0.0f)
            e.set (EffectId::eq, fxp::eqHighPass, highPassHz);

        if (lowPassHz > 0.0f)
            e.set (EffectId::eq, fxp::eqLowPass, lowPassHz);
    }

    if (compRatio > 1.001f || ! juce::exactlyEqual (makeupDb, 0.0f))
    {
        e.setEnabled (EffectId::compressor, true);
        e.set (EffectId::compressor, fxp::compThreshold, compThresholdDb);
        e.set (EffectId::compressor, fxp::compRatio, juce::jmax (1.0f, compRatio));
        e.set (EffectId::compressor, fxp::compAttack, 8.0f);
        e.set (EffectId::compressor, fxp::compRelease, 120.0f);
        e.set (EffectId::compressor, fxp::compKnee, 4.0f);
        e.set (EffectId::compressor, fxp::compMakeup, makeupDb);
    }

    if (reverbMix > 0.001f)
    {
        e.setEnabled (EffectId::reverb, true);
        e.set (EffectId::reverb, fxp::revSize, reverbRoom * 100.0f);
        e.set (EffectId::reverb, fxp::revDecay, 0.6f + reverbRoom * 2.4f);
        e.set (EffectId::reverb, fxp::revDamping, 50.0f);
        e.set (EffectId::reverb, fxp::revWet, reverbMix * 100.0f);
        e.set (EffectId::reverb, fxp::revDry, 100.0f);
    }

    return e;
}

juce::String VoicePreset::summary() const
{
    if (hasFx)
        return fx.summary();

    juce::StringArray parts;

    if (! juce::exactlyEqual (pitchSemitones, 0.0f))
        parts.add ("pitch " + juce::String (pitchSemitones, 1) + " st");

    if (! juce::exactlyEqual (formantSemitones, 0.0f))
        parts.add ("formant " + juce::String (formantSemitones, 1) + " st");

    if (! juce::exactlyEqual (lowShelfDb, 0.0f)
        || ! juce::exactlyEqual (presenceDb, 0.0f)
        || ! juce::exactlyEqual (highShelfDb, 0.0f)
        || highPassHz > 0.0f
        || lowPassHz > 0.0f)
        parts.add ("EQ");

    if (compRatio > 1.0f)
        parts.add ("compressor " + juce::String (compRatio, 1) + ":1");

    if (reverbMix > 0.0f)
        parts.add ("reverb " + juce::String (juce::roundToInt (reverbMix * 100.0f)) + " %");

    return parts.isEmpty()
        ? juce::String ("no processing")
        : parts.joinIntoString (", ");
}

namespace presets
{
const std::vector<VoicePreset>& all()
{
    static const std::vector<VoicePreset> list = [] {
        std::vector<VoicePreset> v;

        auto add = [&v] (const char* id, const char* name,
                         const char* desc, auto configure)
        {
            VoicePreset p;
            p.id = id;
            p.name = name;
            p.description = desc;
            configure (p);
            v.push_back (std::move (p));
        };

        add ("natural", "Natural",
             "Your voice, untouched. Use it to compare against the other presets.",
             [] (VoicePreset&) {});

        add ("deep", "Deep Voice",
             "A lower, fuller voice with more body.",
             [] (VoicePreset& p) {
            p.pitchSemitones = -4.0f;
            p.formantSemitones = -2.0f;
            p.lowShelfDb = 3.0f;
            p.highShelfDb = -1.5f;
            p.compThresholdDb = -20.0f;
            p.compRatio = 2.5f;
            p.makeupDb = 2.0f;
        });

        add ("warrior", "Warrior Narrator",
             "Deep, cinematic and commanding. Pitch and formants down, weighty low end, tight compression, a touch of hall.",
             [] (VoicePreset& p) {
            p.pitchSemitones = -3.5f;
            p.formantSemitones = -3.0f;
            p.lowShelfDb = 4.5f;
            p.presenceDb = 2.0f;
            p.highShelfDb = -1.0f;
            p.compThresholdDb = -22.0f;
            p.compRatio = 3.5f;
            p.makeupDb = 4.0f;
            p.reverbMix = 0.16f;
            p.reverbRoom = 0.65f;
        });

        add ("bright", "Bright & Young",
             "Higher and lighter, with extra air.",
             [] (VoicePreset& p) {
            p.pitchSemitones = 3.5f;
            p.formantSemitones = 2.5f;
            p.highShelfDb = 3.0f;
            p.presenceDb = 1.0f;
            p.compThresholdDb = -18.0f;
            p.compRatio = 2.0f;
            p.makeupDb = 1.5f;
        });

        add ("radio", "Radio Host",
             "Warm, close and punchy, like a late-night broadcast.",
             [] (VoicePreset& p) {
            p.pitchSemitones = -1.0f;
            p.formantSemitones = -1.0f;
            p.highPassHz = 70.0f;
            p.lowShelfDb = 3.0f;
            p.presenceDb = 3.0f;
            p.compThresholdDb = -24.0f;
            p.compRatio = 4.0f;
            p.makeupDb = 5.0f;
        });

        add ("telephone", "Telephone",
             "Narrow-band, as heard through an old handset.",
             [] (VoicePreset& p) {
            p.highPassHz = 400.0f;
            p.lowPassHz = 3200.0f;
            p.presenceDb = 4.0f;
            p.compThresholdDb = -20.0f;
            p.compRatio = 3.0f;
            p.makeupDb = 3.0f;
        });

        // Phase 3 sound-design presets.
        using namespace fxp;

        auto addFx = [&v] (const char* id, const char* name,
                           const char* desc, auto configure)
        {
            VoicePreset p;
            p.id = id;
            p.name = name;
            p.description = desc;
            p.hasFx = true;
            configure (p.fx);
            v.push_back (std::move (p));
        };

        // Use double for initializer values to avoid implicit
        // int-to-float conversions inside std::pair construction.
        // Convert explicitly to float when passing values to EffectsSettings.
        auto on = [] (EffectsSettings& e, EffectId id,
                      std::initializer_list<std::pair<int, double>> values)
        {
            e.setEnabled (id, true);

            for (const auto& kv : values)
                e.set (id, kv.first, static_cast<float> (kv.second));
        };

        addFx ("clean", "Clean Voice",
               "Tidy and natural: background noise reduced, a little clarity and gentle levelling.",
               [&] (EffectsSettings& e) {
            on (e, EffectId::noiseReduction, {
                { nrIntensity, 45 }, { nrSensitivity, 40 }
            });
            on (e, EffectId::eq, {
                { eqHighPass, 80 }, { eqPresGain, 1.5 }
            });
            on (e, EffectId::compressor, {
                { compThreshold, -20 }, { compRatio, 2 },
                { compKnee, 8 }, { compMakeup, 2 }
            });
        });

        addFx ("studio", "Studio Voice",
               "Polished and present, with a hint of room.",
               [&] (EffectsSettings& e) {
            on (e, EffectId::noiseReduction, {
                { nrIntensity, 40 }
            });
            on (e, EffectId::eq, {
                { eqHighPass, 80 }, { eqLowGain, 1.5 },
                { eqLowFreq, 200 }, { eqPresGain, 2.5 },
                { eqPresFreq, 4000 }, { eqHighGain, 1.5 }
            });
            on (e, EffectId::compressor, {
                { compThreshold, -22 }, { compRatio, 3 },
                { compKnee, 8 }, { compMakeup, 4 }
            });
            on (e, EffectId::reverb, {
                { revSize, 30 }, { revDecay, 0.7 },
                { revWet, 9 }
            });
        });

        addFx ("podcast", "Podcast Voice",
               "Close, even and clear for speech: gate, strong levelling and a lift in the mids.",
               [&] (EffectsSettings& e) {
            on (e, EffectId::noiseReduction, {
                { nrIntensity, 55 }
            });
            on (e, EffectId::eq, {
                { eqHighPass, 90 }, { eqLowGain, 2.5 },
                { eqLowFreq, 150 }, { eqPresGain, 3.0 },
                { eqPresFreq, 3500 }
            });
            on (e, EffectId::gate, {
                { gateThreshold, -55 }, { gateRange, 30 }
            });
            on (e, EffectId::compressor, {
                { compThreshold, -24 }, { compRatio, 4 },
                { compKnee, 8 }, { compMakeup, 5 }
            });
        });

        addFx ("warm", "Warm Voice",
               "Rounder and softer: more body, less edge.",
               [&] (EffectsSettings& e) {
            on (e, EffectId::eq, {
                { eqLowGain, 3.5 }, { eqLowFreq, 200 },
                { eqPresGain, 1.0 }, { eqPresFreq, 2500 },
                { eqHighGain, -2.5 }, { eqHighFreq, 6000 }
            });
            on (e, EffectId::compressor, {
                { compThreshold, -20 }, { compRatio, 2.5 },
                { compKnee, 8 }, { compMakeup, 2.5 }
            });
            on (e, EffectId::reverb, {
                { revSize, 35 }, { revDecay, 0.8 },
                { revDamping, 70 }, { revWet, 10 }
            });
        });

        addFx ("broadcast", "Broadcast Voice",
               "Big and punchy, like a radio station: tight dynamics, strong presence.",
               [&] (EffectsSettings& e) {
            on (e, EffectId::noiseReduction, {
                { nrIntensity, 40 }
            });
            on (e, EffectId::eq, {
                { eqHighPass, 70 }, { eqLowGain, 3.0 },
                { eqLowFreq, 120 }, { eqMidGain, -1.5 },
                { eqMidFreq, 400 }, { eqMidQ, 1.2 },
                { eqPresGain, 3.5 }, { eqPresFreq, 4000 },
                { eqHighGain, 2.0 }, { eqHighFreq, 10000 }
            });
            on (e, EffectId::gate, {
                { gateThreshold, -52 }, { gateRange, 25 }
            });
            on (e, EffectId::compressor, {
                { compThreshold, -26 }, { compRatio, 5 },
                { compKnee, 4 }, { compMakeup, 6 }
            });
        });

        addFx ("echo", "Echo Voice",
               "Clear repeats that fade into the distance.",
               [&] (EffectsSettings& e) {
            on (e, EffectId::compressor, {
                { compThreshold, -20 }, { compRatio, 2.5 },
                { compMakeup, 2 }
            });
            on (e, EffectId::delay, {
                { delTime, 380 }, { delFeedback, 40 },
                { delTone, 4500 }, { delWet, 35 }
            });
            on (e, EffectId::reverb, {
                { revSize, 40 }, { revDecay, 1.2 },
                { revWet, 12 }
            });
        });

        addFx ("dreamy", "Dreamy Voice",
               "Soft, wide and floating: chorus, long repeats and a large dark room.",
               [&] (EffectsSettings& e) {
            on (e, EffectId::eq, {
                { eqHighGain, 2.0 }, { eqHighFreq, 9000 }
            });
            on (e, EffectId::chorus, {
                { choRate, 0.5 }, { choDepth, 60 },
                { choWet, 50 }
            });
            on (e, EffectId::delay, {
                { delTime, 500 }, { delFeedback, 45 },
                { delTone, 3500 }, { delWet, 30 }
            });
            on (e, EffectId::reverb, {
                { revSize, 80 }, { revDecay, 4.0 },
                { revDamping, 60 }, { revWet, 40 }
            });
        });

        addFx ("cinematic", "Cinematic Voice",
               "Deep, weighty and spacious, like a movie trailer.",
               [&] (EffectsSettings& e) {
            on (e, EffectId::pitch, {
                { pitchSemitones, -2 }, { formantSemitones, -1.5 }
            });
            on (e, EffectId::eq, {
                { eqLowGain, 4.0 }, { eqLowFreq, 150 },
                { eqPresGain, 2.0 }
            });
            on (e, EffectId::compressor, {
                { compThreshold, -22 }, { compRatio, 3.5 },
                { compKnee, 6 }, { compMakeup, 4 }
            });
            on (e, EffectId::delay, {
                { delTime, 120 }, { delFeedback, 20 },
                { delWet, 12 }
            });
            on (e, EffectId::reverb, {
                { revSize, 80 }, { revDecay, 3.2 },
                { revDamping, 45 }, { revWet, 28 }
            });
        });

        addFx ("distorted", "Distorted Voice",
               "Gritty and aggressive: band-limited, overdriven and gated.",
               [&] (EffectsSettings& e) {
            on (e, EffectId::eq, {
                { eqHighPass, 150 }, { eqLowPass, 6000 },
                { eqPresGain, 3.0 }, { eqPresFreq, 2000 }
            });
            on (e, EffectId::gate, {
                { gateThreshold, -50 }, { gateRange, 30 }
            });
            on (e, EffectId::compressor, {
                { compThreshold, -20 }, { compRatio, 4 },
                { compMakeup, 3 }
            });
            on (e, EffectId::distortion, {
                { distDrive, 22 }, { distIntensity, 70 },
                { distTone, 5000 }, { distWet, 85 },
                { distDry, 15 }
            });
        });

        addFx ("custom", "Custom Effects",
               "A blank chain. Switch on and adjust any effects below to build your own sound.",
               [] (EffectsSettings&) {});

        return v;
    }();

    return list;
}

const VoicePreset* findById (const juce::String& id)
{
    for (const auto& p : all())
        if (p.id == id)
            return &p;

    return nullptr;
}
}
}