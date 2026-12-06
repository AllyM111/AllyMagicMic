#include "WaveformView.h"

namespace amm
{
namespace { constexpr int bucketCount = 2048; }

WaveformView::WaveformView()
{
    setOpaque (false);
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

void WaveformView::setClip (std::shared_ptr<const juce::AudioBuffer<float>> mono, double sr)
{
    clip = std::move (mono);
    peaks.clear();
    length = 0.0;
    playhead = 0.0;

    if (clip != nullptr && clip->getNumSamples() > 0 && sr > 0.0)
    {
        const int n = clip->getNumSamples();
        length = n / sr;
        const float* d = clip->getReadPointer (0);
        peaks.resize (bucketCount, { 0.0f, 0.0f });
        for (int b = 0; b < bucketCount; ++b)
        {
            const int from = (int) ((juce::int64) n * b / bucketCount);
            const int to = juce::jmax (from + 1, (int) ((juce::int64) n * (b + 1) / bucketCount));
            float lo = 0.0f, hi = 0.0f;
            for (int i = from; i < juce::jmin (to, n); ++i)
            {
                lo = juce::jmin (lo, d[i]);
                hi = juce::jmax (hi, d[i]);
            }
            peaks[(size_t) b] = { lo, hi };
        }
    }
    else
    {
        clip.reset();
    }
    repaint();
}

void WaveformView::setPlayhead (double s)
{
    if (std::abs (s - playhead) > 1.0e-4)
    {
        playhead = s;
        repaint();
    }
}

void WaveformView::setEmptyMessage (const juce::String& m) { emptyMessage = m; repaint(); }
void WaveformView::setAccent (juce::Colour c) { accent = c; repaint(); }

void WaveformView::paint (juce::Graphics& g)
{
    using namespace theme;
    const auto r = getLocalBounds().toFloat();
    g.setColour (charcoal);
    g.fillRoundedRectangle (r, 8.0f);
    g.setColour (border);
    g.drawRoundedRectangle (r.reduced (0.5f), 8.0f, 1.0f);

    if (peaks.empty())
    {
        g.setColour (inkDim);
        g.setFont (font (14.0f));
        g.drawText (emptyMessage, getLocalBounds().reduced (12), juce::Justification::centred);
        return;
    }

    const auto area = r.reduced (6.0f, 8.0f);
    const float mid = area.getCentreY();
    g.setColour (border);
    g.drawHorizontalLine ((int) mid, area.getX(), area.getRight());

    const int w = juce::jmax (1, (int) area.getWidth());
    const float half = area.getHeight() * 0.5f;
    g.setGradientFill (juce::ColourGradient (accent, 0.0f, area.getY(), accentSoft, 0.0f, area.getBottom(), false));
    for (int x = 0; x < w; ++x)
    {
        const int b0 = x * bucketCount / w;
        const int b1 = juce::jmax (b0 + 1, (x + 1) * bucketCount / w);
        float lo = 0.0f, hi = 0.0f;
        for (int b = b0; b < juce::jmin (b1, bucketCount); ++b)
        {
            lo = juce::jmin (lo, peaks[(size_t) b].first);
            hi = juce::jmax (hi, peaks[(size_t) b].second);
        }
        const float top = mid - juce::jlimit (0.0f, 1.0f, hi) * half;
        const float bottom = mid - juce::jlimit (-1.0f, 0.0f, lo) * half;
        g.fillRect (area.getX() + (float) x, top, 1.0f, juce::jmax (1.0f, bottom - top));
    }

    if (length > 0.0)
    {
        const float x = area.getX() + (float) (playhead / length) * area.getWidth();
        g.setColour (accentSoft);
        g.fillRect (x - 1.0f, r.getY() + 3.0f, 2.0f, r.getHeight() - 6.0f);
    }
}

void WaveformView::seekFromMouse (const juce::MouseEvent& e)
{
    if (length <= 0.0 || ! onSeek)
        return;
    const float frac = juce::jlimit (0.0f, 1.0f, (float) (e.x - 6) / juce::jmax (1.0f, (float) getWidth() - 12.0f));
    onSeek ((double) frac * length);
}

void WaveformView::mouseDown (const juce::MouseEvent& e) { seekFromMouse (e); }
void WaveformView::mouseDrag (const juce::MouseEvent& e) { seekFromMouse (e); }
}
