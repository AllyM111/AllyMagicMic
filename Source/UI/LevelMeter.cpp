#include "LevelMeter.h"

namespace amm
{
void LevelMeter::setPeak (float linearPeak)
{
    const float db = juce::jlimit (-60.0f, 6.0f, juce::Decibels::gainToDecibels (linearPeak, -60.0f));
    shownDb = db > shownDb ? db : juce::jmax (-60.0f, shownDb - 2.5f);   // instant attack, smooth fall
    if (linearPeak >= 0.99f)
        clipLatched = true;
    repaint();
}

void LevelMeter::reset()
{
    shownDb = -60.0f;
    clipLatched = false;
    repaint();
}

void LevelMeter::paint (juce::Graphics& g)
{
    using namespace theme;
    auto r = getLocalBounds().toFloat();
    g.setColour (charcoal);
    g.fillRoundedRectangle (r, 4.0f);
    g.setColour (border);
    g.drawRoundedRectangle (r.reduced (0.5f), 4.0f, 1.0f);

    auto bar = r.reduced (2.0f);
    const auto clipLamp = bar.removeFromRight (10.0f);
    bar.removeFromRight (3.0f);

    const float frac = juce::jlimit (0.0f, 1.0f, (shownDb + 60.0f) / 60.0f);
    auto filled = bar.withWidth (bar.getWidth() * frac);
    const float greenEnd = bar.getWidth() * (42.0f / 60.0f), amberEnd = bar.getWidth() * (54.0f / 60.0f);
    auto piece = [&] (float from, float to, juce::Colour c)
    {
        const float a = bar.getX() + from, b = bar.getX() + juce::jmin (to, filled.getWidth());
        if (b > a) { g.setColour (c); g.fillRect (a, bar.getY(), b - a, bar.getHeight()); }
    };
    piece (0.0f, greenEnd, ok);
    piece (greenEnd, amberEnd, warn);
    piece (amberEnd, bar.getWidth(), error);

    g.setColour (clipLatched ? error : border);
    g.fillRoundedRectangle (clipLamp, 2.0f);
}
}
