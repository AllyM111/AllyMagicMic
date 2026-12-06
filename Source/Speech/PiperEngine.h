#pragma once
#include "SpeechEngine.h"

namespace amm
{
/** Natural-sounding offline voices: Piper (VITS) voices run by the sherpa-onnx "sherpa-onnx-offline-tts" program, started as a
    separate executable like eSpeak NG. Layout (next to the application, or ThirdParty/ while developing):

        piper/sherpa-onnx-offline-tts.exe  (+ its DLLs, e.g. onnxruntime.dll)
        piper/voices/<any-name>/<voice>.onnx, tokens.txt, espeak-ng-data/

    Every folder under piper/voices that holds those three things becomes one voice. Drop a new voice folder in to add it. */
class PiperEngine : public SpeechEngine
{
public:
    /** @param root explicit "piper" folder, or empty to search: $AMM_PIPER, "piper/" next to the application, a ThirdParty/piper above it. */
    explicit PiperEngine (const juce::File& root = {});

    juce::String engineName() const override { return "Piper"; }
    bool isAvailable() const override { return exe != juce::File() && ! cachedVoices.empty(); }
    juce::String unavailableReason() const override;
    std::vector<SpeechVoice> voices() const override { return cachedVoices; }
    SynthResult synthesize (const juce::String&, const juce::String&, const SpeechSettings&, const std::atomic<bool>&) const override;

    static constexpr const char* idPrefix = "piper:";
    static bool isPiperVoice (const juce::String& id) noexcept { return id.startsWith (idPrefix); }

    /** "en_US-amy-low" -> name "Amy (en-US, low)", language "en-us", gender guessed from well-known voice names. */
    static SpeechVoice describe (const juce::String& folderName, const juce::String& modelBaseName);
    static juce::Array<juce::File> searchRoots();
    /** Piper length scale for a speed in words per minute (160 = the voice's natural pace). */
    static float lengthScaleForSpeed (float wpm) noexcept;

private:
    struct Entry { SpeechVoice voice; juce::File model, tokens, dataDir; };
    juce::File exe, rootDir;
    juce::String failure;
    std::vector<Entry> entries;
    std::vector<SpeechVoice> cachedVoices;
};

/** What the application uses: only the Piper voices are listed when any are installed; eSpeak NG voices are listed only when there are none.
    A voice id starting "piper:" goes to Piper; anything else (including voices saved by earlier versions) goes to eSpeak NG. */
class CombinedSpeechEngine : public SpeechEngine
{
public:
    CombinedSpeechEngine() = default;
    CombinedSpeechEngine (const juce::File& espeakExe, const juce::File& piperRoot) : espeak (espeakExe), piper (piperRoot) {}

    juce::String engineName() const override;
    bool isAvailable() const override { return espeak.isAvailable() || piper.isAvailable(); }
    juce::String unavailableReason() const override;
    std::vector<SpeechVoice> voices() const override;
    juce::String styledVoiceId (const juce::String& id, int style) const override;
    SynthResult synthesize (const juce::String&, const juce::String&, const SpeechSettings&, const std::atomic<bool>&) const override;

    const EspeakEngine& espeakEngine() const { return espeak; }
    const PiperEngine& piperEngine() const { return piper; }

private:
    EspeakEngine espeak;
    PiperEngine piper;
};
}
