#include "EditorWaveform.h"

namespace amm
{
using namespace theme;

EditorWaveform::EditorWaveform()
{
    setOpaque (false);
    setMouseCursor (juce::MouseCursor::IBeamCursor);
}

juce::Rectangle<float> EditorWaveform::plot() const
{
    return getLocalBounds().toFloat().reduced (6.0f, 0.0f).withTrimmedTop ((float) rulerHeight).withTrimmedBottom (8.0f);
}

void EditorWaveform::setClip (std::shared_ptr<const juce::AudioBuffer<float>> mono, double sr, bool keepView)
{
    clip = std::move (mono);
    rate = sr > 0 ? sr : 44100.0;
    blocks.clear();
    const double oldStart = viewBegin, oldLen = viewLen;
    if (clip != nullptr && clip->getNumSamples() > 0)
    {
        const int n = clip->getNumSamples();
        const float* d = clip->getReadPointer (0);
        blocks.resize ((size_t) ((n + blockSize - 1) / blockSize));
        for (size_t b = 0; b < blocks.size(); ++b)
        {
            const int from = (int) b * blockSize, to = juce::jmin (n, from + blockSize);
            float lo = 0.0f, hi = 0.0f;
            for (int i = from; i < to; ++i) { lo = juce::jmin (lo, d[i]); hi = juce::jmax (hi, d[i]); }
            blocks[b] = { lo, hi };
        }
    }
    else
        clip.reset();

    if (keepView && clip != nullptr)
    {
        viewBegin = oldStart; viewLen = oldLen;
        clampView();
    }
    else
    {
        viewBegin = 0.0;
        viewLen = clip != nullptr ? (double) clip->getNumSamples() : 1.0;
        cursorSample = 0;
        sel = {};
    }
    cursorSample = juce::jlimit<juce::int64> (0, numSamples(), cursorSample);
    if (sel.end > numSamples()) sel = {};
    repaint();
}

void EditorWaveform::clampView()
{
    const double total = (double) numSamples();
    if (total <= 0.0) { viewBegin = 0.0; viewLen = 1.0; return; }
    const double minLen = juce::jmin (total, 16.0);
    viewLen = juce::jlimit (minLen, total, std::isfinite (viewLen) ? viewLen : total);
    viewBegin = juce::jlimit (0.0, juce::jmax (0.0, total - viewLen), std::isfinite (viewBegin) ? viewBegin : 0.0);
}

void EditorWaveform::setView (double start, double length)
{
    viewBegin = start; viewLen = length;
    clampView();
    repaint();
    if (onViewChanged) onViewChanged();
}

double EditorWaveform::samplesPerPixel() const noexcept
{
    return viewLen / juce::jmax (1.0f, plot().getWidth());
}

void EditorWaveform::zoom (double factor, double anchor)
{
    if (clip == nullptr || ! (factor > 0.0) || ! std::isfinite (factor))
        return;
    if (anchor < 0.0 || anchor < viewBegin || anchor > viewBegin + viewLen)
        anchor = viewBegin + viewLen * 0.5;
    const double frac = (anchor - viewBegin) / viewLen;
    const double newLen = viewLen / factor;
    const double clampedLen = juce::jlimit (juce::jmin ((double) numSamples(), 16.0), (double) numSamples(), newLen);
    setView (anchor - frac * clampedLen, clampedLen);
}

void EditorWaveform::zoomToFit() { if (clip != nullptr) setView (0.0, (double) numSamples()); }

void EditorWaveform::zoomToSelection()
{
    if (hasSelection())
    {
        const double pad = (double) sel.length() * 0.05;
        setView ((double) sel.start - pad, (double) sel.length() + 2.0 * pad);
    }
}

void EditorWaveform::ensureVisible (juce::int64 s)
{
    if ((double) s < viewBegin)
        setView ((double) s - viewLen * 0.1, viewLen);
    else if ((double) s > viewBegin + viewLen)
        setView ((double) s - viewLen * 0.9, viewLen);
}

juce::int64 EditorWaveform::sampleAtX (float x) const noexcept
{
    const auto p = plot();
    const double frac = (double) (x - p.getX()) / juce::jmax (1.0f, p.getWidth());
    return juce::jlimit<juce::int64> (0, numSamples(), (juce::int64) std::llround (viewBegin + frac * viewLen));
}

float EditorWaveform::xForSample (double s) const noexcept
{
    const auto p = plot();
    return p.getX() + (float) ((s - viewBegin) / viewLen) * p.getWidth();
}

void EditorWaveform::setCursor (juce::int64 s)
{
    s = juce::jlimit<juce::int64> (0, numSamples(), s);
    if (s != cursorSample) { cursorSample = s; repaint(); }
}

void EditorWaveform::setSelection (SampleRange r)
{
    r.start = juce::jlimit<juce::int64> (0, numSamples(), r.start);
    r.end = juce::jlimit<juce::int64> (0, numSamples(), r.end);
    if (r.end <= r.start) r = {};
    if (! (r == sel)) { sel = r; repaint(); }
}

std::pair<float, float> EditorWaveform::columnPeaks (juce::int64 from, juce::int64 to) const
{
    float lo = 0.0f, hi = 0.0f;
    const juce::int64 n = numSamples();
    from = juce::jlimit<juce::int64> (0, n, from);
    to = juce::jlimit<juce::int64> (from + 1, n, juce::jmax (to, from + 1));
    if (to - from >= 2 * blockSize)
    {
        const auto b0 = (size_t) (from / blockSize), b1 = (size_t) juce::jmin<juce::int64> ((juce::int64) blocks.size(), (to + blockSize - 1) / blockSize);
        for (size_t b = b0; b < b1; ++b) { lo = juce::jmin (lo, blocks[b].first); hi = juce::jmax (hi, blocks[b].second); }
    }
    else
    {
        const float* d = clip->getReadPointer (0);
        for (juce::int64 i = from; i < to; ++i) { lo = juce::jmin (lo, d[i]); hi = juce::jmax (hi, d[i]); }
    }
    return { lo, hi };
}

static juce::String rulerLabel (double seconds, double step)
{
    const int m = (int) (seconds / 60.0);
    const double s = seconds - m * 60.0;
    return step < 1.0 ? juce::String (m) + ":" + juce::String (s, step < 0.1 ? 2 : 1).paddedLeft ('0', step < 0.1 ? 5 : 4)
                      : juce::String (m) + ":" + juce::String ((int) std::round (s)).paddedLeft ('0', 2);
}

void EditorWaveform::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat();
    g.setColour (charcoal);
    g.fillRoundedRectangle (r, 8.0f);
    g.setColour (border);
    g.drawRoundedRectangle (r.reduced (0.5f), 8.0f, 1.0f);

    if (clip == nullptr)
    {
        g.setColour (inkDim);
        g.setFont (font (14.0f));
        g.drawText ("Open an audio file to start editing", getLocalBounds().reduced (12), juce::Justification::centred);
        return;
    }

    const auto area = plot();
    const float mid = area.getCentreY(), half = area.getHeight() * 0.5f;

    // ruler
    {
        const double secondsVisible = viewLen / rate;
        const double target = secondsVisible / juce::jmax (1.0, (double) area.getWidth() / 90.0);
        double step = 0.001;
        for (double s : { 0.001, 0.002, 0.005, 0.01, 0.02, 0.05, 0.1, 0.2, 0.5, 1.0, 2.0, 5.0, 10.0, 15.0, 30.0, 60.0, 120.0, 300.0, 600.0 })
        { step = s; if (s >= target) break; }
        g.setFont (font (11.0f));
        const double first = std::ceil ((viewBegin / rate) / step) * step;
        for (double t = first; t <= (viewBegin + viewLen) / rate + 1.0e-9; t += step)
        {
            const float x = xForSample (t * rate);
            g.setColour (border);
            g.drawVerticalLine ((int) x, (float) rulerHeight - 6.0f, (float) rulerHeight);
            g.setColour (inkDim);
            g.drawText (rulerLabel (t, step), (int) x + 3, 2, 70, rulerHeight - 4, juce::Justification::centredLeft);
        }
    }

    // selection behind the waveform
    if (hasSelection())
    {
        const float x0 = juce::jmax (area.getX(), xForSample ((double) sel.start)), x1 = juce::jmin (area.getRight(), xForSample ((double) sel.end));
        if (x1 > x0)
        {
            g.setColour (accent.withAlpha (0.28f));
            g.fillRect (x0, area.getY(), x1 - x0, area.getHeight());
            g.setColour (accent);
            g.drawVerticalLine ((int) x0, area.getY(), area.getBottom());
            g.drawVerticalLine ((int) x1 - 1, area.getY(), area.getBottom());
        }
    }

    g.setColour (border);
    g.drawHorizontalLine ((int) mid, area.getX(), area.getRight());

    const int w = juce::jmax (1, (int) area.getWidth());
    const double spp = viewLen / (double) w;
    g.setGradientFill (juce::ColourGradient (accent, 0.0f, area.getY(), accentSoft, 0.0f, area.getBottom(), false));
    for (int x = 0; x < w; ++x)
    {
        const auto from = (juce::int64) std::floor (viewBegin + x * spp), to = (juce::int64) std::ceil (viewBegin + (x + 1) * spp);
        if (from >= numSamples()) break;
        const auto [lo, hi] = columnPeaks (from, to);
        const float top = mid - juce::jlimit (0.0f, 1.0f, hi) * half;
        const float bottom = mid - juce::jlimit (-1.0f, 0.0f, lo) * half;
        g.fillRect (area.getX() + (float) x, top, 1.0f, juce::jmax (1.0f, bottom - top));
        if (hi > 1.0f || lo < -1.0f)
        {
            g.setColour (error);                      // audio beyond full scale will clip when saved
            g.fillRect (area.getX() + (float) x, area.getY(), 1.0f, 2.0f);
            g.setGradientFill (juce::ColourGradient (accent, 0.0f, area.getY(), accentSoft, 0.0f, area.getBottom(), false));
        }
    }

    if ((double) cursorSample >= viewBegin && (double) cursorSample <= viewBegin + viewLen)
    {
        g.setColour (accentSoft);
        g.fillRect (xForSample ((double) cursorSample) - 1.0f, (float) rulerHeight - 2.0f, 2.0f, r.getHeight() - (float) rulerHeight);
    }
}

void EditorWaveform::resized() { clampView(); if (onViewChanged) onViewChanged(); }

void EditorWaveform::mouseDown (const juce::MouseEvent& e)
{
    if (onInteraction) onInteraction();
    if (clip == nullptr) return;
    const auto s = sampleAtX ((float) e.x);
    dragging = false;
    if (e.mods.isShiftDown())
    {
        const juce::int64 anchor = hasSelection() ? (std::abs (s - sel.start) < std::abs (s - sel.end) ? sel.end : sel.start) : cursorSample;
        dragAnchor = anchor;
        const SampleRange r { juce::jmin (anchor, s), juce::jmax (anchor, s) };
        setSelection (r);
        if (onSelection) onSelection (sel);
        dragging = true;
        return;
    }
    dragAnchor = s;
}

void EditorWaveform::mouseDrag (const juce::MouseEvent& e)
{
    if (clip == nullptr) return;
    if (! dragging && e.getDistanceFromDragStart() < 4)
        return;
    dragging = true;
    const auto s = sampleAtX ((float) e.x);
    setSelection ({ juce::jmin (dragAnchor, s), juce::jmax (dragAnchor, s) });
    if (onSelection) onSelection (sel);
}

void EditorWaveform::mouseUp (const juce::MouseEvent& e)
{
    if (clip == nullptr) return;
    if (! dragging && e.getDistanceFromDragStart() < 4)
    {
        setSelection ({});
        setCursor (dragAnchor);
        if (onSelection) onSelection ({});
        if (onCursor) onCursor (cursorSample);
    }
    dragging = false;
}

void EditorWaveform::mouseDoubleClick (const juce::MouseEvent&)
{
    if (clip == nullptr) return;
    setSelection ({ 0, numSamples() });
    if (onSelection) onSelection (sel);
}

void EditorWaveform::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (clip == nullptr) return;
    if (e.mods.isCommandDown() || e.mods.isCtrlDown())
        zoom (std::pow (1.5, (double) w.deltaY * 4.0), (double) sampleAtX ((float) e.x));
    else
    {
        const float d = std::abs (w.deltaX) > std::abs (w.deltaY) ? w.deltaX : -w.deltaY;
        setView (viewBegin + (double) d * viewLen * 0.5, viewLen);
    }
}
}
