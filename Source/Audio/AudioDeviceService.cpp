#include "AudioDeviceService.h"

namespace amm
{
juce::String DeviceStatus::pillText() const
{
    if (! initialised)
        return "No audio device";

    if (! hasInput())
        return "No microphone";

    return "Mic: " + inputName;
}

AudioDeviceService::AudioDeviceService (bool openDefaultDevices, const juce::String& savedState)
{
    if (openDefaultDevices)
    {
        // 1 input (mono mic is enough for voice work), 2 outputs. An empty string means success.
        // A missing microphone or sound card is reported, never fatal.
        std::unique_ptr<juce::XmlElement> xml;
        if (savedState.isNotEmpty())
            xml = juce::XmlDocument::parse (savedState);
        openError = xml != nullptr ? deviceManager.initialise (1, 2, xml.get(), true)
                                   : deviceManager.initialiseWithDefaultDevices (1, 2);
        if (xml != nullptr && deviceManager.getCurrentAudioDevice() == nullptr && openError.isEmpty())
            openError = deviceManager.initialiseWithDefaultDevices (1, 2);
    }

    deviceManager.addChangeListener (this);
}

AudioDeviceService::~AudioDeviceService()
{
    deviceManager.removeChangeListener (this);
}

DeviceStatus AudioDeviceService::status() const
{
    return describe (const_cast<juce::AudioDeviceManager&> (deviceManager), openError);
}

DeviceChoices AudioDeviceService::choices() const
{
    DeviceChoices c;
    auto& m = const_cast<juce::AudioDeviceManager&> (deviceManager);
    for (auto* t : m.getAvailableDeviceTypes())
        c.types.add (t->getTypeName());
    if (auto* t = m.getCurrentDeviceTypeObject())
    {
        c.type = t->getTypeName();
        c.inputs = t->getDeviceNames (true);
        c.outputs = t->getDeviceNames (false);
    }
    if (auto* d = m.getCurrentAudioDevice())
    {
        c.open = true;
        c.sampleRates = d->getAvailableSampleRates();
        c.bufferSizes = d->getAvailableBufferSizes();
        c.sampleRate = d->getCurrentSampleRate();
        c.bufferSize = d->getCurrentBufferSizeSamples();
        const auto setup = m.getAudioDeviceSetup();
        c.input = setup.inputDeviceName;
        c.output = setup.outputDeviceName;
    }
    return c;
}

juce::String AudioDeviceService::apply (const DeviceRequest& r)
{
    if (r.type.isNotEmpty() && r.type != deviceManager.getCurrentAudioDeviceType())
        deviceManager.setCurrentAudioDeviceType (r.type, true);
    auto setup = deviceManager.getAudioDeviceSetup();
    const auto before = setup;
    if (r.input.isNotEmpty() || r.type.isNotEmpty()) setup.inputDeviceName = r.input.isNotEmpty() ? r.input : setup.inputDeviceName;
    if (r.output.isNotEmpty() || r.type.isNotEmpty()) setup.outputDeviceName = r.output.isNotEmpty() ? r.output : setup.outputDeviceName;
    if (r.sampleRate > 0.0) setup.sampleRate = r.sampleRate;
    if (r.bufferSize > 0) setup.bufferSize = r.bufferSize;
    setup.useDefaultInputChannels = true;
    setup.useDefaultOutputChannels = true;
    const auto err = deviceManager.setAudioDeviceSetup (setup, true);
    if (err.isNotEmpty())
        deviceManager.setAudioDeviceSetup (before, true);       // never leave the person without sound because of a bad choice
    else
        openError.clear();
    return err;
}

juce::String AudioDeviceService::stateXml() const
{
    if (auto xml = deviceManager.createStateXml())
        return xml->toString();
    return {};
}

int AudioDeviceService::dropouts() const
{
    auto* d = const_cast<juce::AudioDeviceManager&> (deviceManager).getCurrentAudioDevice();
    return d != nullptr ? d->getXRunCount() : 0;
}

void AudioDeviceService::changeListenerCallback (juce::ChangeBroadcaster*)
{
    // The manager changed (device opened/closed/unplugged); the old error no longer applies.
    openError.clear();
    sendChangeMessage();
}

DeviceStatus AudioDeviceService::describe (juce::AudioDeviceManager& manager, const juce::String& openError)
{
    DeviceStatus s;
    s.error = openError;

    if (auto* type = manager.getCurrentDeviceTypeObject())
    {
        s.typeName = type->getTypeName();
        s.inputDeviceCount = type->getDeviceNames (true).size();
        s.outputDeviceCount = type->getDeviceNames (false).size();
    }

    if (auto* device = manager.getCurrentAudioDevice())
    {
        s.initialised = true;
        s.sampleRate = device->getCurrentSampleRate();
        s.bufferSize = device->getCurrentBufferSizeSamples();
        s.inputChannels = device->getActiveInputChannels().countNumberOfSetBits();
        s.outputChannels = device->getActiveOutputChannels().countNumberOfSetBits();

        const auto setup = manager.getAudioDeviceSetup();
        s.inputName = setup.inputDeviceName;
        s.outputName = setup.outputDeviceName;
    }

    return s;
}
}
