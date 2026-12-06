#include "EditableClip.h"

namespace amm
{
static juce::Result bad (const juce::String& m) { return juce::Result::fail (m); }

void EditableClip::load (juce::AudioBuffer<float> mono, double sampleRate, const juce::String& name)
{
    undoStack.clear();
    redoStack.clear();
    current = std::make_shared<const juce::AudioBuffer<float>> (std::move (mono));
    rate = sampleRate > 0 ? sampleRate : 44100.0;
    clipName = name;
    version = savedVersion = 0;
    modified = trimmed = false;
}

void EditableClip::clear()
{
    undoStack.clear();
    redoStack.clear();
    current.reset();
    modified = trimmed = false;
}

juce::int64 EditableClip::secondsToSample (double s) const noexcept
{
    if (! std::isfinite (s))
        return 0;
    return juce::jlimit<juce::int64> (0, numSamples(), (juce::int64) std::llround (s * rate));
}

float EditableClip::peak (SampleRange r) const noexcept
{
    if (current == nullptr || current->getNumSamples() == 0)
        return 0.0f;
    if (r.isEmpty())
        r = { 0, numSamples() };
    r.start = juce::jlimit<juce::int64> (0, numSamples(), r.start);
    r.end = juce::jlimit<juce::int64> (0, numSamples(), r.end);
    return r.isEmpty() ? 0.0f : current->getMagnitude (0, (int) r.start, (int) r.length());
}

juce::AudioBuffer<float> EditableClip::copy (SampleRange r) const
{
    juce::AudioBuffer<float> out;
    if (! validate (r).wasOk())
        return out;
    out.setSize (1, (int) r.length());
    out.copyFrom (0, 0, *current, 0, (int) r.start, (int) r.length());
    return out;
}

juce::Result EditableClip::validate (SampleRange r, bool allowEmpty) const
{
    if (current == nullptr)
        return bad ("There is no audio loaded.");
    if (r.start < 0 || r.end > numSamples() || r.end < r.start)
        return bad ("The selection is outside the audio.");
    if (r.isEmpty() && ! allowEmpty)
        return bad ("Select part of the audio first (drag over the waveform).");
    return juce::Result::ok();
}

void EditableClip::commit (juce::AudioBuffer<float> next, const juce::String& label)
{
    undoStack.push_back ({ current, label, version });
    redoStack.clear();
    current = std::make_shared<const juce::AudioBuffer<float>> (std::move (next));
    ++version;
    modified = true;
    trimHistory();
}

juce::int64 EditableClip::historyBytes() const noexcept
{
    juce::int64 total = 0;
    for (auto* stack : { &undoStack, &redoStack })
        for (auto& s : *stack)
            if (s.before != nullptr)
                total += (juce::int64) s.before->getNumSamples() * (juce::int64) sizeof (float);
    return total;
}

void EditableClip::trimHistory()
{
    while (! undoStack.empty() && historyBytes() > maxHistoryBytes)
    {
        undoStack.erase (undoStack.begin());
        trimmed = true;
    }
}

juce::StringArray EditableClip::historyLabels() const
{
    juce::StringArray a;
    for (auto& s : undoStack)
        a.add (s.label);
    return a;
}

bool EditableClip::undo()
{
    if (undoStack.empty())
        return false;
    auto step = std::move (undoStack.back());
    undoStack.pop_back();
    redoStack.push_back ({ current, step.label, version });
    current = std::move (step.before);
    version = step.version;
    modified = version != savedVersion;
    return true;
}

bool EditableClip::redo()
{
    if (redoStack.empty())
        return false;
    auto step = std::move (redoStack.back());
    redoStack.pop_back();
    undoStack.push_back ({ current, step.label, version });
    current = std::move (step.before);
    version = step.version;
    modified = version != savedVersion;
    return true;
}

// ---- helpers ---------------------------------------------------------------------------------------------------
/** Removes the jump at a join. The two samples either side of `at` are both moved to their midpoint, and the correction fades
    out over joinFadeSeconds on each side. A join that is already continuous (or silent) is left untouched. */
void EditableClip::smoothJoin (juce::AudioBuffer<float>& b, juce::int64 at) const
{
    const int n = b.getNumSamples();
    if (at <= 0 || at >= n)
        return;
    const int len = (int) juce::jmin<juce::int64> ((juce::int64) std::llround (joinFadeSeconds * rate), juce::jmin (at, (juce::int64) n - at));
    if (len < 2)
        return;
    float* d = b.getWritePointer (0);
    // the jump beyond what the waveform's own slope on either side explains (so a smooth wave is never altered)
    const float slopeLeft = d[at - 1] - d[at - 2], slopeRight = d[at + 1] - d[at];
    const float halfJump = 0.5f * ((d[at] - d[at - 1]) - 0.5f * (slopeLeft + slopeRight));
    for (int i = 0; i < len; ++i)
    {
        const float w = 1.0f - (float) i / (float) len;
        d[at - 1 - i] += halfJump * w;
        d[at + i] -= halfJump * w;
    }
}

// ---- edits -----------------------------------------------------------------------------------------------------
juce::Result EditableClip::deleteRange (SampleRange r)
{
    if (auto v = validate (r); v.failed()) return v;
    if (r.length() >= numSamples())
        return bad ("That would delete everything. Use a smaller selection.");
    juce::AudioBuffer<float> next (1, (int) (numSamples() - r.length()));
    if (r.start > 0)
        next.copyFrom (0, 0, *current, 0, 0, (int) r.start);
    if (r.end < numSamples())
        next.copyFrom (0, (int) r.start, *current, 0, (int) r.end, (int) (numSamples() - r.end));
    smoothJoin (next, r.start);
    commit (std::move (next), "Delete");
    return juce::Result::ok();
}

juce::Result EditableClip::keepOnly (SampleRange r)
{
    if (auto v = validate (r); v.failed()) return v;
    if (r.length() == numSamples())
        return bad ("The selection is the whole clip: nothing to trim.");
    juce::AudioBuffer<float> next (1, (int) r.length());
    next.copyFrom (0, 0, *current, 0, (int) r.start, (int) r.length());
    commit (std::move (next), "Trim to selection");
    return juce::Result::ok();
}

juce::Result EditableClip::silence (SampleRange r)
{
    if (auto v = validate (r); v.failed()) return v;
    juce::AudioBuffer<float> next (*current);
    next.clear ((int) r.start, (int) r.length());
    commit (std::move (next), "Silence");
    return juce::Result::ok();
}

juce::Result EditableClip::insertSilence (juce::int64 position, juce::int64 samples)
{
    if (current == nullptr) return bad ("There is no audio loaded.");
    if (position < 0 || position > numSamples()) return bad ("The position is outside the audio.");
    if (samples <= 0) return bad ("Enter a length greater than zero.");
    if ((double) (numSamples() + samples) > maxSeconds * rate) return bad ("The clip would be longer than 30 minutes.");
    juce::AudioBuffer<float> next (1, (int) (numSamples() + samples));
    next.clear();
    if (position > 0) next.copyFrom (0, 0, *current, 0, 0, (int) position);
    if (position < numSamples()) next.copyFrom (0, (int) (position + samples), *current, 0, (int) position, (int) (numSamples() - position));
    commit (std::move (next), "Insert silence");
    return juce::Result::ok();
}

juce::Result EditableClip::paste (juce::int64 position, const juce::AudioBuffer<float>& mono, double bufferRate)
{
    if (current == nullptr) return bad ("There is no audio loaded.");
    if (mono.getNumSamples() == 0) return bad ("There is nothing to paste. Copy or cut a selection first.");
    if (position < 0 || position > numSamples()) return bad ("The position is outside the audio.");

    juce::AudioBuffer<float> piece;
    if (bufferRate > 0 && std::abs (bufferRate - rate) > 0.5)
    {
        const int outLen = juce::jmax (1, (int) std::llround ((double) mono.getNumSamples() * rate / bufferRate));
        piece.setSize (1, outLen);
        piece.clear();
        juce::LagrangeInterpolator li;
        li.process (bufferRate / rate, mono.getReadPointer (0), piece.getWritePointer (0), outLen);
    }
    else
        piece = mono;

    if ((double) (numSamples() + piece.getNumSamples()) > maxSeconds * rate) return bad ("The clip would be longer than 30 minutes.");
    const int n = piece.getNumSamples();
    juce::AudioBuffer<float> next (1, (int) numSamples() + n);
    if (position > 0) next.copyFrom (0, 0, *current, 0, 0, (int) position);
    next.copyFrom (0, (int) position, piece, 0, 0, n);
    if (position < numSamples()) next.copyFrom (0, (int) position + n, *current, 0, (int) position, (int) (numSamples() - position));
    smoothJoin (next, position);
    smoothJoin (next, position + n);
    commit (std::move (next), "Paste");
    return juce::Result::ok();
}

juce::Result EditableClip::fade (SampleRange r, bool fadeIn, FadeShape shape)
{
    if (auto v = validate (r); v.failed()) return v;
    juce::AudioBuffer<float> next (*current);
    float* d = next.getWritePointer (0) + r.start;
    const int n = (int) r.length();
    for (int i = 0; i < n; ++i)
    {
        float t = n > 1 ? (float) i / (float) (n - 1) : 1.0f;     // 0 -> 1 along the range
        if (! fadeIn) t = 1.0f - t;
        const float g = shape == FadeShape::smooth ? 0.5f - 0.5f * std::cos (juce::MathConstants<float>::pi * t) : t;
        d[i] *= g;
    }
    commit (std::move (next), fadeIn ? "Fade in" : "Fade out");
    return juce::Result::ok();
}

juce::Result EditableClip::gain (SampleRange r, float dB)
{
    if (auto v = validate (r); v.failed()) return v;
    if (! std::isfinite (dB)) return bad ("The gain is not a number.");
    if (dB < -60.0f || dB > 36.0f) return bad ("Choose a gain between -60 dB and +36 dB.");
    juce::AudioBuffer<float> next (*current);
    next.applyGain (0, (int) r.start, (int) r.length(), juce::Decibels::decibelsToGain (dB));
    commit (std::move (next), "Gain " + juce::String (dB, 1) + " dB");
    return juce::Result::ok();
}

juce::Result EditableClip::normalize (SampleRange r, float targetPeakDb)
{
    if (r.isEmpty() && current != nullptr)
        r = { 0, numSamples() };
    if (auto v = validate (r); v.failed()) return v;
    if (! std::isfinite (targetPeakDb) || targetPeakDb > 0.0f || targetPeakDb < -60.0f)
        return bad ("Choose a target between -60 dB and 0 dB.");
    const float* data = current->getReadPointer (0);
    for (juce::int64 i = r.start; i < r.end; ++i)
        if (! std::isfinite (data[i]))
            return bad ("The audio contains invalid values, so it cannot be normalised.");
    const float p = peak (r);
    if (! std::isfinite (p))
        return bad ("The audio contains invalid values, so it cannot be normalised.");
    if (p < 1.0e-6f)
        return bad ("That part is silent, so there is nothing to normalise.");
    juce::AudioBuffer<float> next (*current);
    next.applyGain (0, (int) r.start, (int) r.length(), juce::Decibels::decibelsToGain (targetPeakDb) / p);
    commit (std::move (next), "Normalise");
    return juce::Result::ok();
}

juce::Result EditableClip::reverse (SampleRange r)
{
    if (auto v = validate (r); v.failed()) return v;
    juce::AudioBuffer<float> next (*current);
    std::reverse (next.getWritePointer (0) + r.start, next.getWritePointer (0) + r.end);
    commit (std::move (next), "Reverse");
    return juce::Result::ok();
}

juce::Result EditableClip::replace (SampleRange r, const juce::AudioBuffer<float>& same, const juce::String& label)
{
    if (auto v = validate (r); v.failed()) return v;
    if (same.getNumSamples() != r.length())
        return bad ("Internal error: the replacement has a different length.");
    juce::AudioBuffer<float> next (*current);
    next.copyFrom (0, (int) r.start, same, 0, 0, (int) r.length());
    commit (std::move (next), label);
    return juce::Result::ok();
}
}
