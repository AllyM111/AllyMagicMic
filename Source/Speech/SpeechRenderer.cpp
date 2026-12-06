#include "SpeechRenderer.h"
#include "Audio/ClipIO.h"
#include <juce_audio_basics/juce_audio_basics.h>

namespace amm
{
static juce::AudioBuffer<float> resampled (const juce::AudioBuffer<float>& in, double from, double to)
{
    if (juce::approximatelyEqual (from, to) || in.getNumSamples() == 0)
        return in;
    const int outLen = juce::jmax (1, (int) std::llround (in.getNumSamples() * to / from));
    juce::AudioBuffer<float> out (1, outLen);
    out.clear();
    juce::LagrangeInterpolator li;
    li.process (from / to, in.getReadPointer (0), out.getWritePointer (0), outLen);
    return out;
}

RenderResult SpeechRenderer::render (const RenderJob& job, const std::atomic<bool>& cancel, const std::function<void (float)>& progress)
{
    RenderResult r;
    if (! engine.isAvailable())
    {
        r.error = engine.unavailableReason();
        return r;
    }
    if (job.script.sentences.empty())
    {
        r.error = "The script is empty. Type or paste some text first.";
        return r;
    }

    const auto speech = job.speech.clamped();
    const auto pauses = job.pauses.clamped();
    std::vector<Piece> pieces;
    pieces.reserve (job.script.sentences.size());

    const float total = (float) job.script.sentences.size();
    int done = 0;
    for (const auto& sentence : job.script.sentences)
    {
        if (cancel.load()) { r.cancelled = true; r.error = "Cancelled."; return r; }

        const auto it = job.paragraphVoices.find (sentence.paragraph);
        const auto voice = it != job.paragraphVoices.end() && it->second.isNotEmpty() ? it->second : job.defaultVoice;
        const auto key = voice + "|" + juce::String (speech.speed) + "|" + juce::String (speech.pitch) + "|" + juce::String (speech.volume) + "|" + sentence.text;

        auto found = cache.find (key);
        if (found == cache.end())
        {
            auto s = engine.synthesize (sentence.text, voice, speech, cancel);
            if (s.cancelled) { r.cancelled = true; r.error = "Cancelled."; return r; }
            if (! s.ok())
            {
                r.error = "Could not speak sentence " + juce::String (done + 1) + " (\"" + sentence.text.substring (0, 40) + "\"): " + s.error;
                return r;
            }
            found = cache.emplace (key, Piece { std::move (s.audio), s.sampleRate }).first;
            ++r.synthesised;
        }
        else
            ++r.reused;

        pieces.push_back (found->second);
        ++done;
        if (progress) progress ((float) done / total);
    }

    const double rate = pieces.front().rate;
    r.sampleRate = rate;
    // total length first, then one allocation
    juce::int64 length = 0;
    std::vector<juce::AudioBuffer<float>> ready;
    ready.reserve (pieces.size());
    for (auto& p : pieces)
        ready.push_back (resampled (p.audio, p.rate, rate));
    for (size_t i = 0; i < ready.size(); ++i)
    {
        length += ready[i].getNumSamples();
        if (i + 1 < ready.size())
        {
            const bool newPara = job.script.sentences[i + 1].paragraph != job.script.sentences[i].paragraph;
            length += (juce::int64) std::llround ((newPara ? pauses.paragraph : pauses.sentence) * rate);
        }
    }
    if (length > (juce::int64) (clipio::maxSeconds * rate))
    {
        r.error = "The result would be longer than 30 minutes. Split the script into parts.";
        return r;
    }
    r.audio.setSize (1, (int) length);
    r.audio.clear();
    int pos = 0;
    for (size_t i = 0; i < ready.size(); ++i)
    {
        r.audio.copyFrom (0, pos, ready[i], 0, 0, ready[i].getNumSamples());
        pos += ready[i].getNumSamples();
        if (i + 1 < ready.size())
        {
            const bool newPara = job.script.sentences[i + 1].paragraph != job.script.sentences[i].paragraph;
            pos += (int) std::llround ((newPara ? pauses.paragraph : pauses.sentence) * rate);
        }
    }
    return r;
}
}
