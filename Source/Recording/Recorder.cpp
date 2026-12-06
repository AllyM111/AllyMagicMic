#include "Recorder.h"

namespace amm
{
Recorder::Recorder() { writerThread.startThread(); }

Recorder::~Recorder()
{
    finish();
    writerThread.stopThread (2000);
}

void Recorder::prepareWithoutDevice (double sr, bool hasInputChannel)
{
    rate = sr;
    inputAvailable = hasInputChannel;
}

void Recorder::audioDeviceAboutToStart (juce::AudioIODevice* device)
{
    if (device != nullptr)
    {
        rate = device->getCurrentSampleRate();
        inputAvailable = device->getActiveInputChannels().countNumberOfSetBits() > 0;
    }
    sendChangeMessage();
}

void Recorder::audioDeviceStopped()
{
    inputAvailable = false;
    if (recording.load())
    {
        interrupted = true;      // the file written so far is kept
        finish();
    }
    sendChangeMessage();
}

juce::String Recorder::start (const juce::File& file)
{
    if (recording.load())
        return "Already recording.";
    if (! inputAvailable.load())
        return "No microphone is available. Connect one and check Windows sound settings.";
    if (rate <= 0.0)
        return "The audio device is not ready.";

    const auto dir = file.getParentDirectory();
    if (! dir.exists() && ! dir.createDirectory().wasOk())
        return "The recordings folder could not be created: " + dir.getFullPathName();

    file.deleteFile();
    auto stream = file.createOutputStream();
    if (stream == nullptr)
        return "Cannot write to " + file.getFullPathName() + ". Check the folder permissions and free disk space.";

    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatWriter> writer (wav.createWriterFor (stream.get(), rate, 1, 24, {}, 0));
    if (writer == nullptr)
        return "The WAV writer could not be created.";
    stream.release();

    interrupted = false;
    samplesWritten = 0;
    dropped = 0;
    peak = 0.0f;
    currentFile = file;
    {
        const juce::ScopedLock sl (writerLock);
        threaded = std::make_unique<juce::AudioFormatWriter::ThreadedWriter> (writer.release(), writerThread,
                                                                                 (int) (rate * 10.0));
        activeWriter = threaded.get();
    }
    recording = true;
    sendChangeMessage();
    return {};
}

juce::File Recorder::finish()
{
    if (! recording.exchange (false))
        return {};

    {
        const juce::ScopedLock sl (writerLock);
        activeWriter = nullptr;
        const auto end = juce::Time::getMillisecondCounter() + 100;
        while (inCallback.load() && juce::Time::getMillisecondCounter() < end)   // a callback may still be using the writer
            juce::Thread::sleep (1);
        threaded.reset();           // flushes the FIFO and closes the file
    }
    lastRecorded = currentFile;
    return currentFile;
}

juce::File Recorder::stop()
{
    const auto f = finish();
    sendChangeMessage();
    return f;
}

double Recorder::elapsedSeconds() const noexcept
{
    return rate > 0.0 ? (double) samplesWritten.load() / rate : 0.0;
}

void Recorder::audioDeviceIOCallbackWithContext (const float* const* in, int numIn, float* const* out, int numOut,
                                                 int numSamples, const juce::AudioIODeviceCallbackContext&)
{
    struct Guard { std::atomic<bool>& f; explicit Guard (std::atomic<bool>& x) : f (x) { f = true; } ~Guard() { f = false; } } guard (inCallback);

    for (int c = 0; c < numOut; ++c)
        if (out[c] != nullptr)
            juce::FloatVectorOperations::clear (out[c], numSamples);   // this callback adds no output

    if (numIn < 1 || in[0] == nullptr || numSamples <= 0)
        return;

    float p = 0.0f;
    for (int i = 0; i < numSamples; ++i)
        p = juce::jmax (p, std::abs (in[0][i]));
    float previous = peak.load();
    while (p > previous && ! peak.compare_exchange_weak (previous, p)) {}

    if (auto* w = activeWriter.load())
    {
        samplesWritten += numSamples;
        if (! w->write (in, numSamples))    // only the first channel is passed: the writer has 1 channel
            dropped += numSamples;
    }
}
}
