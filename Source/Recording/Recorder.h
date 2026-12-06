#pragma once
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <atomic>

namespace amm
{
/** Records the first input channel of the audio device to a 24-bit mono WAV file.
    The audio callback only copies samples into a lock-free FIFO (juce::AudioFormatWriter::ThreadedWriter);
    a background thread does the disk writes, so the callback never allocates, locks or touches the disk.
    Notifies listeners (async, message thread) when recording starts/stops, including when a device disappears. */
class Recorder : public juce::AudioIODeviceCallback,
                 public juce::ChangeBroadcaster
{
public:
    Recorder();
    ~Recorder() override;

    /** Starts writing to `file` (overwrites). Returns an error message, or empty on success.
        Fails with a clear message when there is no input device. */
    juce::String start (const juce::File& file);

    /** Stops and finalises the file. Returns the file that was recorded (empty File if nothing was recording). */
    juce::File stop();

    bool isRecording() const noexcept { return recording.load(); }
    double elapsedSeconds() const noexcept;
    double sampleRate() const noexcept { return rate; }
    bool hasInput() const noexcept { return inputAvailable.load(); }

    /** Peak since the last call (0..1). Used by the level meter. */
    float takePeak() noexcept { return peak.exchange (0.0f); }

    /** Set when recording ended because the device stopped or changed, not because the user pressed stop. */
    bool wasInterrupted() const noexcept { return interrupted.load(); }
    juce::File lastFile() const { return lastRecorded; }

    /** Samples that could not be written because the disk fell behind (the 10 s buffer overflowed). Normally 0. */
    juce::int64 droppedSamples() const noexcept { return dropped.load(); }

    // AudioIODeviceCallback
    void audioDeviceAboutToStart (juce::AudioIODevice*) override;
    void audioDeviceStopped() override;
    void audioDeviceIOCallbackWithContext (const float* const* in, int numIn, float* const* out, int numOut,
                                           int numSamples, const juce::AudioIODeviceCallbackContext&) override;

    /** For tests and tools: behave as if a device with this rate and channel count had been opened. */
    void prepareWithoutDevice (double sampleRate, bool hasInputChannel);

private:
    juce::File finish();

    juce::TimeSliceThread writerThread { "Ally Magic Mic recorder" };
    std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter> threaded;
    juce::CriticalSection writerLock;                 // guards `threaded` between start/stop and the callback
    std::atomic<juce::AudioFormatWriter::ThreadedWriter*> activeWriter { nullptr };
    std::atomic<bool> inCallback { false };   // lets finish() wait for a callback that is still writing

    double rate = 44100.0;
    std::atomic<bool> recording { false }, inputAvailable { false }, interrupted { false };
    std::atomic<float> peak { 0.0f };
    std::atomic<juce::int64> samplesWritten { 0 }, dropped { 0 };
    juce::File currentFile, lastRecorded;
};
}
