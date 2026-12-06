#pragma once
#include "Theme.h"
#include "Editor/EditableClip.h"
#include <functional>
#include <memory>

namespace amm
{
/** Zoomable waveform with a time ruler, a draggable selection and a playhead.
    Peaks are summarised in blocks of 64 samples when the clip is set, so drawing stays cheap for very long clips;
    when zoomed in far enough, the real samples are drawn. Mouse: click = move the cursor, drag = select,
    shift+click = extend the selection, double-click = select all, wheel = scroll, Ctrl/Cmd+wheel = zoom at the pointer. */
class EditorWaveform : public juce::Component
{
public:
    EditorWaveform();

    void setClip (std::shared_ptr<const juce::AudioBuffer<float>> mono, double sampleRate, bool keepView);
    bool hasClip() const noexcept { return clip != nullptr; }
    juce::int64 numSamples() const noexcept { return clip != nullptr ? clip->getNumSamples() : 0; }

    void setCursor (juce::int64 sample);
    juce::int64 cursor() const noexcept { return cursorSample; }
    void setSelection (SampleRange);           // empty range clears it
    SampleRange selection() const noexcept { return sel; }
    bool hasSelection() const noexcept { return ! sel.isEmpty(); }

    // view, in samples
    double viewStart() const noexcept { return viewBegin; }
    double viewLength() const noexcept { return viewLen; }
    void setView (double start, double length);
    void zoom (double factor, double anchorSample = -1.0);     // factor > 1 zooms in
    void zoomToFit();
    void zoomToSelection();
    void ensureVisible (juce::int64 sample);                   // scroll just enough to show this sample
    double samplesPerPixel() const noexcept;
    juce::int64 sampleAtX (float x) const noexcept;
    float xForSample (double s) const noexcept;

    std::function<void (juce::int64)> onCursor;                // user moved the cursor
    std::function<void (SampleRange)> onSelection;             // user changed the selection
    std::function<void()> onViewChanged;
    std::function<void()> onInteraction;                       // any mouse use (the page takes keyboard focus)

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    static constexpr int blockSize = 64;
    static constexpr int rulerHeight = 22;

private:
    juce::Rectangle<float> plot() const;
    void clampView();
    std::pair<float, float> columnPeaks (juce::int64 from, juce::int64 to) const;

    std::shared_ptr<const juce::AudioBuffer<float>> clip;
    double rate = 44100.0;
    std::vector<std::pair<float, float>> blocks;
    double viewBegin = 0.0, viewLen = 1.0;
    juce::int64 cursorSample = 0;
    SampleRange sel;
    juce::int64 dragAnchor = 0;
    bool dragging = false;
};
}
