#pragma once
#include <juce_core/juce_core.h>
#include <juce_audio_basics/juce_audio_basics.h>
#include <atomic>
#include <vector>

namespace amm
{
struct SpeechVoice
{
    enum class Gender { unknown, male, female };
    juce::String id;          // what the engine needs to select it (e.g. "en-us" or "en-us+f3")
    juce::String name;        // for people: "English (America)"
    juce::String language;    // language code, e.g. "en-us"
    Gender gender = Gender::unknown;
};

struct SpeechSettings
{
    float speed = 160.0f;     // words per minute, 80..400
    float pitch = 50.0f;      // 0..99, 50 = the voice's own pitch
    float volume = 100.0f;    // 0..200 percent of the engine's normal level

    static constexpr float minSpeed = 80.0f, maxSpeed = 400.0f;
    SpeechSettings clamped() const noexcept;
    bool operator== (const SpeechSettings&) const noexcept;
};

struct SynthResult
{
    juce::AudioBuffer<float> audio;    // mono
    double sampleRate = 0.0;
    juce::String error;                // non-empty when it failed or was cancelled
    bool cancelled = false;
    bool ok() const noexcept { return error.isEmpty() && audio.getNumSamples() > 0; }
};

/** Anything that can turn text into speech offline. Implementations must be safe to call from one worker thread at a
    time and must stop promptly when `cancel` becomes true. */
class SpeechEngine
{
public:
    virtual ~SpeechEngine() = default;
    virtual juce::String engineName() const = 0;
    virtual bool isAvailable() const = 0;
    virtual juce::String unavailableReason() const = 0;     // empty when available
    virtual std::vector<SpeechVoice> voices() const = 0;
    /** Voice id for a voice "style" (0 = as is, 1 = male-sounding, 2 = female-sounding). Engines without such a notion return the id unchanged. */
    virtual juce::String styledVoiceId (const juce::String& id, int style) const { juce::ignoreUnused (style); return id; }
    virtual SynthResult synthesize (const juce::String& text, const juce::String& voiceId,
                                    const SpeechSettings&, const std::atomic<bool>& cancel) const = 0;
};

/** eSpeak NG run as a separate program (espeak-ng / espeak-ng.exe) rather than linked into this application.
    eSpeak NG is GPL-3.0: keeping it a separate executable keeps the licence boundary clear. See Documentation/LICENSING.md. */
class EspeakEngine : public SpeechEngine
{
public:
    /** @param executable explicit path, or empty to search (never relative to the working directory): $AMM_ESPEAK,
        "espeak-ng/" next to the application, a ThirdParty/espeak-ng folder above the application (development builds),
        the standard Program Files install, then PATH. */
    explicit EspeakEngine (const juce::File& executable = {});

    juce::String engineName() const override { return "eSpeak NG"; }
    bool isAvailable() const override { return exe != juce::File(); }
    juce::String unavailableReason() const override;
    std::vector<SpeechVoice> voices() const override { return cachedVoices; }
    SynthResult synthesize (const juce::String&, const juce::String&, const SpeechSettings&, const std::atomic<bool>&) const override;
    /** eSpeak NG "variants": +m3 / +f3 reshape the same voice to sound lower or higher. They are formant tweaks, not different recorded speakers. */
    juce::String styledVoiceId (const juce::String& id, int style) const override
    { return style == 1 ? id + "+m3" : style == 2 ? id + "+f3" : id; }

    juce::File executable() const { return exe; }
    juce::String version() const { return versionText; }
    static std::vector<SpeechVoice> parseVoiceList (const juce::String& output);
    /** The folders searched for the engine, in order (for error messages and tests). */
    static juce::Array<juce::File> searchLocations();

private:
    juce::File exe;
    bool passDataPath = false;      // true only if the engine needed an explicit --path to find espeak-ng-data
    juce::String failure;           // why the engine is unavailable: where it looked, or what was wrong with the file it found
    juce::String versionText;
    std::vector<SpeechVoice> cachedVoices;
};
}
