#include "ScopeView.h"

namespace amm
{
void ScopeView::update (const LiveScope& s)
{
    s.snapshot (columns);
    repaint();
}

void ScopeView::paint (juce::Graphics& g)
{
    using namespace theme;
    const auto r = getLocalBounds().toFloat();
    g.setColour (charcoal);
    g.fillRoundedRectangle (r, 8.0f);
    g.setColour (border);
    g.drawRoundedRectangle (r.reduced (0.5f), 8.0f, 1.0f);

    const auto area = r.reduced (6.0f, 8.0f);
    const float mid = area.getCentreY(), half = area.getHeight() * 0.5f;
    g.drawHorizontalLine ((int) mid, area.getX(), area.getRight());

    if (columns.empty() || ! active)
    {
        g.setColour (inkDim);
        g.setFont (font (14.0f));
        g.drawText (active ? "Waiting for sound..." : "Start the live microphone to see your voice here", getLocalBounds().reduced (12), juce::Justification::centred);
        return;
    }

    const int w = juce::jmax (1, (int) area.getWidth());
    const int n = (int) columns.size();
    g.setGradientFill (juce::ColourGradient (accent, 0.0f, area.getY(), accentSoft, 0.0f, area.getBottom(), false));
    for (int x = 0; x < w; ++x)
    {
        const int c0 = x * n / w, c1 = juce::jmax (c0 + 1, (x + 1) * n / w);
        float lo = 0.0f, hi = 0.0f;
        for (int c = c0; c < juce::jmin (c1, n); ++c)
        {
            lo = juce::jmin (lo, columns[(size_t) c].first);
            hi = juce::jmax (hi, columns[(size_t) c].second);
        }
        const float top = mid - juce::jlimit (0.0f, 1.0f, hi) * half;
        const float bottom = mid - juce::jlimit (-1.0f, 0.0f, lo) * half;
        g.fillRect (area.getX() + (float) x, top, 1.0f, juce::jmax (1.0f, bottom - top));
    }
}
}
