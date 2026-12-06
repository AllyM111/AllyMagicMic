#pragma once
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <memory>

namespace amm
{
/** Plays a mono clip through the default output (duplicated to both ears). The clip can be swapped at any time,
    which is how the Voice Changer switches between "original" and "processed". */
class ClipPlayer
{
public:
    ClipPlayer();
    ~ClipPlayer();

    /** Registers with the device manager (call once). */
    void attach (juce::AudioDeviceManager&);
    void detach();

    /** Replaces the clip. Position is kept (clamped), playback state is kept. Pass nullptr to clear. */
    void setClip (std::shared_ptr<const juce::AudioBuffer<float>> mono, double sampleRate);

    void play();
    void pause();
    void stop();            // pause and rewind
    bool isPlaying() const;
    double position() const;
    void setPosition (double seconds);
    double length() const noexcept { return lengthSeconds; }
    bool hasFinished() const;

    /** The audio source that the device pulls from. Exposed so tests can render without a sound card. */
    juce::AudioSource& source() noexcept { return transport; }
    void prepareWithoutDevice (double deviceRate, int blockSize);

private:
    juce::AudioDeviceManager* manager = nullptr;
    juce::AudioSourcePlayer sourcePlayer;
    juce::AudioTransportSource transport;
    std::shared_ptr<juce::AudioBuffer<float>> stereo;
    std::unique_ptr<juce::MemoryAudioSource> memory;
    double lengthSeconds = 0.0;
};
}
