#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>
#include <memory>
#include <vector>

namespace amm
{
/** Half-open sample range [start, end). */
struct SampleRange
{
    juce::int64 start = 0, end = 0;
    juce::int64 length() const noexcept { return end - start; }
    bool isEmpty() const noexcept { return end <= start; }
    bool operator== (const SampleRange& o) const noexcept { return start == o.start && end == o.end; }
};

enum class FadeShape { linear, smooth };      // smooth = raised cosine (gentler start and end)

/** A mono clip that can be edited with full undo/redo. Every edit builds a new buffer and keeps the previous one, so the
    loaded file is never touched and every step can be reverted exactly. The history is limited by memory (not by count):
    when it grows past `maxHistoryBytes` the oldest steps are forgotten and `historyTrimmed()` becomes true.

    Edits that join two pieces of audio (delete, cut, paste, insert) smooth the join with a very short fade
    (`joinFadeSeconds` on each side) so no click is created. Not thread-safe: call from one thread (the message thread). */
class EditableClip
{
public:
    static constexpr double joinFadeSeconds = 0.002;
    static constexpr double maxSeconds = 30.0 * 60.0;

    void load (juce::AudioBuffer<float> mono, double sampleRate, const juce::String& name);
    void clear();
    bool hasClip() const noexcept { return current != nullptr; }
    std::shared_ptr<const juce::AudioBuffer<float>> audio() const noexcept { return current; }
    juce::int64 numSamples() const noexcept { return current != nullptr ? current->getNumSamples() : 0; }
    double sampleRate() const noexcept { return rate; }
    double seconds() const noexcept { return rate > 0 ? (double) numSamples() / rate : 0.0; }
    const juce::String& name() const noexcept { return clipName; }
    juce::int64 secondsToSample (double s) const noexcept;

    /** Highest absolute sample value in the range (whole clip when empty range is passed). */
    float peak (SampleRange r = {}) const noexcept;
    /** Copy of a range (empty buffer if the range is invalid). */
    juce::AudioBuffer<float> copy (SampleRange) const;

    // ---- edits: return ok, or a message that says why nothing was changed
    juce::Result deleteRange (SampleRange);                          // cut out and close the gap
    juce::Result keepOnly (SampleRange);                             // trim: keep just this part
    juce::Result silence (SampleRange);                              // replace with silence, same length
    juce::Result insertSilence (juce::int64 position, juce::int64 samples);
    juce::Result paste (juce::int64 position, const juce::AudioBuffer<float>& mono, double bufferRate);
    juce::Result fade (SampleRange, bool fadeIn, FadeShape);
    juce::Result gain (SampleRange, float dB);                       // may exceed 0 dBFS: check peak()
    juce::Result normalize (SampleRange, float targetPeakDb);        // scales so the loudest sample in the range hits the target
    juce::Result reverse (SampleRange);
    /** Replaces the range by audio of exactly the same length (used to apply effects to a selection). */
    juce::Result replace (SampleRange, const juce::AudioBuffer<float>& sameLength, const juce::String& label);

    // ---- history
    bool canUndo() const noexcept { return ! undoStack.empty(); }
    bool canRedo() const noexcept { return ! redoStack.empty(); }
    juce::String undoLabel() const { return undoStack.empty() ? juce::String() : undoStack.back().label; }
    juce::String redoLabel() const { return redoStack.empty() ? juce::String() : redoStack.back().label; }
    bool undo();
    bool redo();
    int undoDepth() const noexcept { return (int) undoStack.size(); }
    bool isModified() const noexcept { return modified; }
    void markSaved() noexcept { modified = false; savedVersion = version; }
    bool historyTrimmed() const noexcept { return trimmed; }
    juce::int64 historyBytes() const noexcept;
    void setMaxHistoryBytes (juce::int64 b) { maxHistoryBytes = juce::jmax<juce::int64> (0, b); trimHistory(); }
    /** Labels of the undo steps, oldest first. */
    juce::StringArray historyLabels() const;

private:
    using Buffer = std::shared_ptr<const juce::AudioBuffer<float>>;
    struct Step { Buffer before; juce::String label; juce::int64 version; };
    juce::Result validate (SampleRange, bool allowEmpty = false) const;
    void commit (juce::AudioBuffer<float> next, const juce::String& label);
    void smoothJoin (juce::AudioBuffer<float>& b, juce::int64 at) const;
    void trimHistory();

    Buffer current;
    double rate = 44100.0;
    juce::String clipName;
    std::vector<Step> undoStack, redoStack;
    juce::int64 maxHistoryBytes = 512ll * 1024 * 1024;
    juce::int64 version = 0, savedVersion = 0;
    bool modified = false, trimmed = false;
};
}
