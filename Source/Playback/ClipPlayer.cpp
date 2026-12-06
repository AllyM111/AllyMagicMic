#include "ClipPlayer.h"

namespace amm
{
ClipPlayer::ClipPlayer() { sourcePlayer.setSource (&transport); }

ClipPlayer::~ClipPlayer()
{
    detach();
    sourcePlayer.setSource (nullptr);
    transport.setSource (nullptr);
}

void ClipPlayer::attach (juce::AudioDeviceManager& m)
{
    detach();
    manager = &m;
    manager->addAudioCallback (&sourcePlayer);
}

void ClipPlayer::detach()
{
    if (manager != nullptr)
        manager->removeAudioCallback (&sourcePlayer);
    manager = nullptr;
}

void ClipPlayer::prepareWithoutDevice (double rate, int block)
{
    transport.prepareToPlay (block, rate);
}

void ClipPlayer::setClip (std::shared_ptr<const juce::AudioBuffer<float>> mono, double sampleRate)
{
    const double keep = position();
    const bool wasPlaying = isPlaying();

    transport.stop();
    transport.setSource (nullptr);
    memory.reset();
    stereo.reset();
    lengthSeconds = 0.0;

    if (mono == nullptr || mono->getNumSamples() == 0 || sampleRate <= 0.0)
        return;

    stereo = std::make_shared<juce::AudioBuffer<float>> (2, mono->getNumSamples());
    stereo->copyFrom (0, 0, *mono, 0, 0, mono->getNumSamples());
    stereo->copyFrom (1, 0, *mono, 0, 0, mono->getNumSamples());
    memory = std::make_unique<juce::MemoryAudioSource> (*stereo, false, false);
    transport.setSource (memory.get(), 0, nullptr, sampleRate, 2);
    lengthSeconds = mono->getNumSamples() / sampleRate;

    transport.setPosition (juce::jlimit (0.0, lengthSeconds, keep));
    if (wasPlaying)
        transport.start();
}

void ClipPlayer::play()
{
    if (lengthSeconds <= 0.0)
        return;
    if (hasFinished())
        transport.setPosition (0.0);
    transport.start();
}

void ClipPlayer::pause() { transport.stop(); }

void ClipPlayer::stop()
{
    transport.stop();
    transport.setPosition (0.0);
}

bool ClipPlayer::isPlaying() const { return transport.isPlaying(); }
double ClipPlayer::position() const { return transport.getCurrentPosition(); }
void ClipPlayer::setPosition (double s) { transport.setPosition (juce::jlimit (0.0, lengthSeconds, s)); }
bool ClipPlayer::hasFinished() const { return lengthSeconds > 0.0 && transport.hasStreamFinished(); }
}
