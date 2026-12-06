#pragma once
#include <juce_audio_devices/juce_audio_devices.h>

namespace amm
{
/** A plain snapshot of what the audio system currently looks like. Cheap to copy, safe to pass to UI. */
struct DeviceStatus
{
    bool initialised = false;      // an audio device is open
    juce::String error;            // why the device could not be opened, if it could not
    juce::String typeName;         // driver family, e.g. "Windows Audio", "ALSA"
    juce::String inputName, outputName;
    int inputChannels = 0, outputChannels = 0;
    int inputDeviceCount = 0, outputDeviceCount = 0;
    double sampleRate = 0.0;
    int bufferSize = 0;

    bool hasInput() const noexcept  { return initialised && inputChannels > 0 && inputName.isNotEmpty(); }
    bool hasOutput() const noexcept { return initialised && outputChannels > 0 && outputName.isNotEmpty(); }

    /** Short text for the top bar status pill. */
    juce::String pillText() const;
};

/** What the device pickers show and what the person asked for. A zero / empty field means "leave as it is". */
struct DeviceChoices
{
    juce::StringArray types, inputs, outputs;
    juce::Array<double> sampleRates;
    juce::Array<int> bufferSizes;
    juce::String type, input, output;
    double sampleRate = 0.0;
    int bufferSize = 0;
    bool open = false;
};

struct DeviceRequest
{
    juce::String type, input, output;
    double sampleRate = 0.0;
    int bufferSize = 0;
};

/** Owns the AudioDeviceManager and turns it into DeviceStatus snapshots.
    Message-thread only (like AudioDeviceManager itself). Broadcasts a change message
    whenever devices are added/removed or the open device changes, so the UI can refresh
    and nothing crashes when a microphone is unplugged. */
class AudioDeviceService : public juce::ChangeBroadcaster,
                           private juce::ChangeListener
{
public:
    /** @param openDefaultDevices when false no device is opened (used by tests and tools).
        @param savedState XML from `stateXml()` of an earlier run; falls back to the default devices when it no longer fits. */
    explicit AudioDeviceService (bool openDefaultDevices = true, const juce::String& savedState = {});
    ~AudioDeviceService() override;

    juce::AudioDeviceManager& manager() noexcept { return deviceManager; }
    DeviceStatus status() const;
    DeviceChoices choices() const;
    /** Applies the request; returns an error message, or empty. The previous setup stays when it fails. */
    juce::String apply (const DeviceRequest&);
    /** XML describing the current device choice (empty when no device is open). */
    juce::String stateXml() const;
    /** Share of the audio callback's time budget that is in use (0..1) and the number of dropouts so far. */
    double cpuLoad() const { return deviceManager.getCpuUsage(); }
    int dropouts() const;

    static DeviceStatus describe (juce::AudioDeviceManager&, const juce::String& openError = {});

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;

    juce::AudioDeviceManager deviceManager;
    juce::String openError;
};
}
