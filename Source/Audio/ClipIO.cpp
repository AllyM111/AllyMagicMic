#include "ClipIO.h"
#include "Mp3Encoder.h"

namespace amm::clipio
{
LoadResult load (const juce::File& file)
{
    LoadResult r;
    if (! file.existsAsFile())
    {
        r.error = "The file does not exist: " + file.getFileName();
        return r;
    }

    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    if (reader == nullptr)
    {
        r.error = "\"" + file.getFileName() + "\" is not an audio file this version can read. Try a WAV file.";
        return r;
    }
    if (reader->lengthInSamples <= 0 || reader->sampleRate <= 0.0 || reader->numChannels == 0)
    {
        r.error = "\"" + file.getFileName() + "\" contains no audio.";
        return r;
    }
    if ((double) reader->lengthInSamples / reader->sampleRate > maxSeconds)
    {
        r.error = "\"" + file.getFileName() + "\" is longer than 30 minutes. Import a shorter file.";
        return r;
    }

    const int length = (int) reader->lengthInSamples;
    const int channels = (int) reader->numChannels;
    juce::AudioBuffer<float> raw (channels, length);
    if (! reader->read (&raw, 0, length, 0, true, true))
    {
        r.error = "\"" + file.getFileName() + "\" could not be decoded (it may be damaged).";
        return r;
    }

    AudioClip clip;
    clip.sampleRate = reader->sampleRate;
    clip.name = file.getFileNameWithoutExtension();
    clip.audio.setSize (1, length);
    clip.audio.copyFrom (0, 0, raw, 0, 0, length);
    for (int c = 1; c < channels; ++c)
        clip.audio.addFrom (0, 0, raw, c, 0, length);
    if (channels > 1)
        clip.audio.applyGain (1.0f / (float) channels);

    r.clip = std::move (clip);
    return r;
}

juce::Result writeWav (const juce::File& target, const juce::AudioBuffer<float>& mono, double sampleRate, int bits)
{
    if (mono.getNumSamples() == 0 || mono.getNumChannels() == 0)
        return juce::Result::fail ("There is no audio to save.");

    const auto dir = target.getParentDirectory();
    if (! dir.exists() && ! dir.createDirectory().wasOk())
        return juce::Result::fail ("The folder could not be created: " + dir.getFullPathName());

    const auto temp = dir.getNonexistentChildFile (target.getFileNameWithoutExtension() + ".writing", ".tmp", false);
    {
        auto stream = temp.createOutputStream();
        if (stream == nullptr)
            return juce::Result::fail ("Cannot write to " + dir.getFullPathName() + ". Check the folder permissions.");

        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatWriter> writer (wav.createWriterFor (stream.get(), sampleRate, 1, bits, {}, 0));
        if (writer == nullptr)
            return juce::Result::fail ("The WAV writer could not be created.");
        stream.release();   // owned by the writer now

        const float* chans[1] = { mono.getReadPointer (0) };
        if (! writer->writeFromFloatArrays (chans, 1, mono.getNumSamples()))
        {
            writer.reset();
            temp.deleteFile();
            return juce::Result::fail ("Writing failed. The disk may be full.");
        }
    }   // writer flushed and closed here

    if (target.existsAsFile() && ! target.deleteFile())
    {
        temp.deleteFile();
        return juce::Result::fail ("The existing file could not be replaced: " + target.getFileName());
    }
    if (! temp.moveFileTo (target))
    {
        temp.deleteFile();
        return juce::Result::fail ("The file could not be saved as " + target.getFileName());
    }
    return juce::Result::ok();
}

bool canWriteFormat (const juce::File& f)
{
    return f.hasFileExtension ("wav") || (f.hasFileExtension ("mp3") && mp3::available());
}

juce::Result writeAudio (const juce::File& f, const juce::AudioBuffer<float>& mono, double rate, int kbps)
{
    if (f.hasFileExtension ("mp3"))
        return mp3::write (f, mono, rate, kbps);
    return writeWav (f, mono, rate, 24);
}

juce::String mp3NoteText (int kbps)
{
    return mp3::available() ? "Save as .wav (24-bit) or .mp3 (" + juce::String (kbps) + " kbps, change it in Settings)."
                            : "WAV (24-bit) only: the MP3 encoder (LAME) was not found next to the program.";
}

juce::String exportPattern() { return mp3::available() ? "*.wav;*.mp3" : "*.wav"; }

juce::File withExportExtension (const juce::File& f)
{
    if (f.hasFileExtension ("mp3") && mp3::available()) return f;
    return f.hasFileExtension ("wav") ? f : f.withFileExtension ("wav");
}

juce::String safeName (const juce::String& s)
{
    auto cleaned = juce::File::createLegalFileName (s).trim();
    return cleaned.isEmpty() ? juce::String ("audio") : cleaned;
}

juce::File uniqueFile (const juce::File& dir, const juce::String& baseName, const juce::String& extension)
{
    return dir.getNonexistentChildFile (safeName (baseName), extension, true);
}
}
