#pragma once
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <array>
#include <atomic>
#include <memory>
#include <vector>
#include "Effects/EffectProcessors.h"

namespace amm
{
/** Rolling min/max picture of the processed signal, written by the audio thread, read by the UI.
    Single writer, lock-free (plain atomics); a reader may see a column that is one write old, which is fine for drawing. */
class LiveScope
{
public:
    static constexpr int columns = 600;
    void configure (double sampleRate) noexcept;                 // ~10 ms per column
    void push (float lo, float hi) noexcept;
    /** Oldest column first. Fills `out` with `columns` pairs. */
    void snapshot (std::vector<std::pair<float, float>>& out) const;
    int samplesPerColumn() const noexcept { return perColumn.load(); }
    void clear() noexcept;

private:
    std::array<std::atomic<float>, columns> mins {}, maxs {};
    std::atomic<int> writeIndex { 0 }, perColumn { 441 };
};

/** Real-time voice processing: microphone -> gain -> effects chain -> output limiter -> monitor and/or recording.

    Audio thread rules (checked by tests): no allocation, no locks, no file access, no UI. Everything the callback needs
    is preallocated or handed over through lock-free single-producer queues:
      - a new effects chain is built on the message thread and passed to the audio thread, which crossfades from the old
        chain over ~10 ms and hands the old one back for deletion on the message thread;
      - gain, volume, monitor, mute and run flags are atomics;
      - meters, the scope and the feedback flag are atomics read by the UI timer.
    Noise reduction is whole-clip and cannot run live; it is skipped (see skippedEffects()). */
class LiveEngine : public juce::AudioIODeviceCallback
{
public:
    static constexpr float ceilingDb = -1.0f;
    static constexpr int maxBlock = EffectProcessor::maxBlock;

    LiveEngine();
    ~LiveEngine() override;

    // ---- message thread ----------------------------------------------------------------------------------
    void setSettings (const EffectsSettings&);
    EffectsSettings settings() const;
    void setRunning (bool);
    void setInputGainDb (float db);
    void setMonitorVolume (float zeroToOne);
    void setMonitorEnabled (bool);
    void setMuted (bool);
    bool running() const noexcept        { return isRunning.load(); }
    bool monitorEnabled() const noexcept { return monitor.load(); }
    bool muted() const noexcept          { return micMuted.load(); }
    float inputGainDb() const noexcept   { return gainDb.load(); }
    float monitorVolume() const noexcept { return volume.load(); }
    bool hasInput() const noexcept       { return inputAvailable.load(); }
    double sampleRate() const noexcept   { return rate.load(); }

    /** Effects that are switched on but cannot run live (noise reduction). */
    juce::StringArray skippedEffects() const;
    /** Delay added by the effects chain itself (pitch shifting, gate look-ahead). Excludes the device buffer. */
    double chainLatencyMs() const noexcept;

    /** Starts writing the processed signal (and, if `dryFile` is not empty, the unprocessed microphone signal) as
        24-bit mono WAV. Returns an error message, or empty on success. */
    juce::String startRecording (const juce::File& processedFile, const juce::File& dryFile);
    struct Take { juce::File processed, dry; double seconds = 0.0; juce::int64 droppedSamples = 0; bool interrupted = false; };
    Take stopRecording();
    bool isRecording() const noexcept { return recording.load(); }
    double recordedSeconds() const noexcept;

    float takeInputPeak() noexcept   { return inPeak.exchange (0.0f); }
    float takeOutputPeak() noexcept  { return outPeak.exchange (0.0f); }
    bool inputClipped() const noexcept { return clipped.load(); }
    void clearClip() noexcept { clipped = false; }
    /** True after a sustained, tone-like, loud input while monitoring: the monitor was switched off automatically. */
    bool feedbackSuspected() const noexcept { return feedback.load(); }
    void clearFeedback() noexcept { feedback = false; }
    const LiveScope& scope() const noexcept { return liveScope; }

    /** Chains handed to the audio thread and not yet freed (the one in use counts). For tests and diagnostics. */
    int chainsInFlight() const;

    /** Message thread housekeeping: frees chains the audio thread has finished with; retries a deferred update. */
    void service();

    // ---- device ------------------------------------------------------------------------------------------
    void audioDeviceAboutToStart (juce::AudioIODevice*) override;
    void audioDeviceStopped() override;
    void audioDeviceIOCallbackWithContext (const float* const* in, int numIn, float* const* out, int numOut,
                                           int numSamples, const juce::AudioIODeviceCallbackContext&) override;

    /** For tests and tools: behave as if a device with this rate had been opened. */
    void prepareWithoutDevice (double sampleRate, bool hasInputChannel);

private:
    struct Chain;
    struct PtrQueue;
    void publish (const EffectsSettings&);
    void finishRecording();
    void waitForCallbackBoundary();

    // chain hand-over
    std::unique_ptr<PtrQueue> incoming, graveyard;
    Chain* current = nullptr;       // audio thread only (after construction)
    Chain* fading = nullptr;        // audio thread only
    int fadeLeft = 0;
    mutable juce::CriticalSection publishLock;
    EffectsSettings stored;
    bool hasDeferred = false;
    int outstanding = 0;            // chains handed to the audio thread and not yet returned (message thread)
    std::atomic<int> latencySamples { 0 };
    juce::StringArray skipped;

    std::atomic<double> rate { 44100.0 };
    std::atomic<bool> isRunning { false }, monitor { false }, micMuted { false }, inputAvailable { false };
    std::atomic<float> gainDb { 0.0f }, volume { 1.0f };
    std::atomic<float> inPeak { 0.0f }, outPeak { 0.0f };
    std::atomic<bool> clipped { false }, feedback { false };
    std::atomic<bool> inCallback { false };
    LiveScope liveScope;

    // audio-thread state (preallocated)
    std::vector<float> dryBuf, wetA, wetB;
    float limiterGain = 1.0f;
    float scopeLo = 0.0f, scopeHi = 0.0f;
    int scopeCount = 0;
    double fbSumSq = 0.0;
    float fbPeak = 0.0f;
    int fbCount = 0, fbRun = 0;

    // recording
    juce::TimeSliceThread writerThread { "Ally Magic Mic live recorder" };
    std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter> procWriter, dryWriter;
    std::atomic<juce::AudioFormatWriter::ThreadedWriter*> activeProc { nullptr }, activeDry { nullptr };
    std::atomic<bool> recording { false }, interrupted { false };
    std::atomic<juce::int64> recorded { 0 }, dropped { 0 };
    juce::File procFile, dryFile;
    juce::CriticalSection recordLock;
};
}
