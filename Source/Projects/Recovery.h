#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>
#include <optional>

namespace amm
{
/** Crash recovery for the Audio Editor. While you have unsaved edits the editor writes a recovery copy here; a normal
    save, discard or opening another file clears it. If the app is closed unexpectedly the copy is still here at the next
    start and the Projects page offers it back. A copy is only offered if it was written completely. */
class RecoveryStore
{
public:
    struct Info
    {
        juce::String name;          // what the clip was called
        juce::String sourcePath;    // the file it was opened from (may be empty)
        juce::Time saved;
        double seconds = 0.0;
        double sampleRate = 0.0;
    };

    explicit RecoveryStore (const juce::File& directory) : dir (directory) {}

    /** Writes the recovery copy (audio first, then the description that makes it valid). Returns an error or empty. */
    juce::String save (const juce::AudioBuffer<float>& mono, double sampleRate, const juce::String& name, const juce::String& sourcePath);
    std::optional<Info> pending() const;
    /** Loads the audio of the pending copy. */
    std::optional<juce::AudioBuffer<float>> loadAudio() const;
    void clear();

private:
    juce::File audioFile() const { return dir.getChildFile ("editor-session.wav"); }
    juce::File infoFile() const { return dir.getChildFile ("editor-session.json"); }
    juce::File dir;
};
}
