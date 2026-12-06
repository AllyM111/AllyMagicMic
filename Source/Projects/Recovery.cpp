#include "Recovery.h"
#include "Audio/ClipIO.h"

namespace amm
{
juce::String RecoveryStore::save (const juce::AudioBuffer<float>& mono, double sampleRate, const juce::String& name, const juce::String& sourcePath)
{
    if (mono.getNumSamples() == 0)
        return "There is nothing to save.";
    // 1. write the new audio next to the old copy: if this fails (disk full, no permission) the old copy is still complete
    const auto fresh = dir.getChildFile ("editor-session.new.wav");
    if (auto r = clipio::writeWav (fresh, mono, sampleRate, 16); r.failed())
    {
        fresh.deleteFile();
        return r.getErrorMessage();
    }
    // 2. invalidate the old description before swapping the audio, so a crash in the middle never pairs old text with new audio
    infoFile().deleteFile();
    audioFile().deleteFile();
    if (! fresh.moveFileTo (audioFile()))
    {
        fresh.deleteFile();
        return "The recovery audio could not be finished.";
    }
    auto* o = new juce::DynamicObject();
    o->setProperty ("name", name);
    o->setProperty ("sourcePath", sourcePath);
    o->setProperty ("saved", juce::Time::currentTimeMillis());
    o->setProperty ("sampleRate", sampleRate);
    o->setProperty ("samples", mono.getNumSamples());
    const auto temp = dir.getChildFile ("editor-session.json.tmp");
    if (! temp.replaceWithText (juce::JSON::toString (juce::var (o), true), false, false, "\n"))
        return "The recovery description could not be written.";
    infoFile().deleteFile();
    if (! temp.moveFileTo (infoFile()))
    {
        temp.deleteFile();
        return "The recovery description could not be finished.";
    }
    return {};
}

std::optional<RecoveryStore::Info> RecoveryStore::pending() const
{
    if (! infoFile().existsAsFile() || ! audioFile().existsAsFile())
        return std::nullopt;
    juce::var v;
    if (juce::JSON::parse (infoFile().loadFileAsString(), v).failed())
        return std::nullopt;
    auto* o = v.getDynamicObject();
    if (o == nullptr)
        return std::nullopt;
    Info i;
    i.name = o->getProperty ("name").toString();
    i.sourcePath = o->getProperty ("sourcePath").toString();
    i.saved = juce::Time ((juce::int64) o->getProperty ("saved"));
    i.sampleRate = (double) o->getProperty ("sampleRate");
    const auto samples = (juce::int64) o->getProperty ("samples");
    if (i.sampleRate <= 0.0 || samples <= 0)
        return std::nullopt;
    // 16-bit mono WAV: a complete file is header + 2 bytes per sample
    if (audioFile().getSize() < samples * 2)
        return std::nullopt;
    i.seconds = (double) samples / i.sampleRate;
    return i;
}

std::optional<juce::AudioBuffer<float>> RecoveryStore::loadAudio() const
{
    if (! pending().has_value())
        return std::nullopt;
    auto r = clipio::load (audioFile());
    if (! r.clip.has_value())
        return std::nullopt;
    return std::move (r.clip->audio);
}

void RecoveryStore::clear()
{
    infoFile().deleteFile();
    audioFile().deleteFile();
    dir.getChildFile ("editor-session.new.wav").deleteFile();
    dir.getChildFile ("editor-session.json.tmp").deleteFile();
}
}
