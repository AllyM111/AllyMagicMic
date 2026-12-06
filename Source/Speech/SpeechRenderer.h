#pragma once
#include <functional>
#include <map>
#include "SpeechEngine.h"
#include "Script.h"

namespace amm
{
struct RenderJob
{
    Script script;
    juce::String defaultVoice;
    std::map<int, juce::String> paragraphVoices;   // paragraph index -> voice id (overrides the default)
    SpeechSettings speech;
    PauseSettings pauses;
};

struct RenderResult
{
    juce::AudioBuffer<float> audio;     // mono
    double sampleRate = 0.0;
    juce::String error;
    bool cancelled = false;
    int synthesised = 0, reused = 0;    // how many sentences were spoken afresh / taken from the cache
    bool ok() const noexcept { return error.isEmpty() && audio.getNumSamples() > 0; }
};

/** Speaks a script sentence by sentence and joins the pieces with the requested pauses. Sentences already spoken with
    identical text, voice and settings are reused, so changing one paragraph or one pause does not re-speak everything.
    Not thread-safe: use one renderer per worker. */
class SpeechRenderer
{
public:
    explicit SpeechRenderer (const SpeechEngine& e) : engine (e) {}

    RenderResult render (const RenderJob&, const std::atomic<bool>& cancel, const std::function<void (float)>& progress = {});
    void clearCache() { cache.clear(); }
    size_t cacheSize() const noexcept { return cache.size(); }

private:
    struct Piece { juce::AudioBuffer<float> audio; double rate = 0.0; };
    const SpeechEngine& engine;
    std::map<juce::String, Piece> cache;
};
}
