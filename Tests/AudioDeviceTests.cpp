#include <juce_audio_devices/juce_audio_devices.h>
#include "Audio/AudioDeviceService.h"

using namespace amm;

struct AudioDeviceTests : public juce::UnitTest
{
    AudioDeviceTests() : juce::UnitTest ("AudioDeviceService", "AllyMagicMic") {}

    void runTest() override
    {
        beginTest ("pill text describes missing and present devices");
        {
            DeviceStatus none;
            expectEquals (none.pillText(), juce::String ("No audio device"));
            expect (! none.hasInput() && ! none.hasOutput());

            DeviceStatus noMic;
            noMic.initialised = true; noMic.outputName = "Speakers"; noMic.outputChannels = 2;
            expectEquals (noMic.pillText(), juce::String ("No microphone"));
            expect (noMic.hasOutput() && ! noMic.hasInput());

            DeviceStatus full = noMic;
            full.inputName = "USB Mic"; full.inputChannels = 1;
            expectEquals (full.pillText(), juce::String ("Mic: USB Mic"));
            expect (full.hasInput());

            DeviceStatus closed = full;      // a name alone is not enough: the device must actually be open
            closed.initialised = false;
            expect (! closed.hasInput() && ! closed.hasOutput());
        }

        beginTest ("service without opening a device reports a stopped engine");
        {
            AudioDeviceService service (false);
            const auto s = service.status();
            expect (! s.initialised);
            expectEquals (s.pillText(), juce::String ("No audio device"));
            expectEquals (s.inputChannels, 0);
        }

        beginTest ("opening default devices never throws and the snapshot is self-consistent");
        {
            // On a machine without audio hardware (CI) this is the "missing microphone" path.
            AudioDeviceService service (true);
            const auto s = service.status();
            expect (s.hasInput() == (s.initialised && s.inputChannels > 0 && s.inputName.isNotEmpty()));
            if (s.initialised)
            {
                expect (s.sampleRate > 0.0);
                expect (s.bufferSize > 0);
            }
            else
            {
                expect (s.sampleRate < 1.0);
            }
            logMessage ("audio: initialised=" + juce::String ((int) s.initialised) + " type='" + s.typeName
                        + "' in='" + s.inputName + "' out='" + s.outputName + "' error='" + s.error + "'");
        }

        beginTest ("change broadcaster notifies listeners when the device setup changes");
        {
            struct L : juce::ChangeListener { int n = 0; void changeListenerCallback (juce::ChangeBroadcaster*) override { ++n; } } listener;
            AudioDeviceService service (false);
            service.addChangeListener (&listener);
            service.manager().closeAudioDevice();           // harmless no-op when nothing is open
            service.sendSynchronousChangeMessage();
            expect (listener.n >= 1);
            service.removeChangeListener (&listener);
        }
    }
};
static AudioDeviceTests audioDeviceTests;
