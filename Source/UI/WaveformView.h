#pragma once
#include "Theme.h"
#include <memory>

namespace amm
{
/** Draws a mono clip as a min/max waveform with a playhead. Peaks are computed once per clip (2048 buckets), so
    repainting the playhead stays cheap even for very long recordings. Click or drag to seek. */
class WaveformView : public juce::Component
{
public:
    WaveformView();

    void setClip (std::shared_ptr<const juce::AudioBuffer<float>> mono, double sampleRate);
    void setPlayhead (double seconds);
    void setEmptyMessage (const juce::String&);
    void setAccent (juce::Colour);

    double lengthSeconds() const noexcept { return length; }
    bool hasClip() const noexcept { return clip != nullptr; }

    std::function<void (double seconds)> onSeek;

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;

private:
    void seekFromMouse (const juce::MouseEvent&);

    std::shared_ptr<const juce::AudioBuffer<float>> clip;
    std::vector<std::pair<float, float>> peaks;
    double length = 0.0, playhead = 0.0;
    juce::String emptyMessage { "No audio yet" };
    juce::Colour accent { theme::accent };
};
}
