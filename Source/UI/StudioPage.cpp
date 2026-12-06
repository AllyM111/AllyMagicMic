#include "StudioPage.h"
#include "Icons.h"

namespace amm
{
StudioPage::StudioPage (Page p) : page (p)
{
    setTitle (infoFor (p).title);
    setDescription ("Not available yet. Planned for milestone " + juce::String (infoFor (p).milestone));
}

void StudioPage::paint (juce::Graphics& g)
{
    using namespace theme;
    const auto& info = infoFor (page);
    auto area = getLocalBounds().reduced (32, 28);

    g.setColour (ink);
    g.setFont (font (26.0f, true));
    g.drawText (info.title, area.removeFromTop (36), juce::Justification::centredLeft);
    g.setColour (inkDim);
    g.setFont (font (14.0f));
    g.drawText (info.tagline, area.removeFromTop (24), juce::Justification::centredLeft);
    area.removeFromTop (20);

    auto card = area.removeFromTop (juce::jmin (area.getHeight(), 116 + (int) info.planned.size() * 26)).toFloat();
    card = card.withWidth (juce::jmin (card.getWidth(), 720.0f));
    g.setColour (panel);
    g.fillRoundedRectangle (card, cornerRadius);
    g.setColour (border);
    g.drawRoundedRectangle (card.reduced (0.5f), cornerRadius, 1.0f);

    auto inner = card.reduced (24.0f, 20.0f);
    icons::draw (g, page, inner.removeFromLeft (28.0f).withHeight (28.0f), accent);
    inner.removeFromLeft (14.0f);

    g.setColour (accentSoft);
    g.setFont (font (12.5f, true));
    g.drawText ("NOT AVAILABLE YET  " + dot + "  MILESTONE " + juce::String (info.milestone),
                inner.removeFromTop (28.0f).toNearestInt(), juce::Justification::centredLeft);
    inner.removeFromTop (6.0f);

    g.setColour (inkDim);
    g.setFont (font (13.5f));
    g.drawText ("This studio is built in a later milestone. It will contain:",
                inner.removeFromTop (22.0f).toNearestInt(), juce::Justification::centredLeft);
    inner.removeFromTop (6.0f);

    g.setColour (ink);
    for (const auto* line : info.planned)
    {
        const auto row = inner.removeFromTop (26.0f);
        g.setColour (accentSoft);
        g.fillEllipse (row.getX(), row.getCentreY() - 2.5f, 5.0f, 5.0f);
        g.setColour (ink);
        g.drawText (line, row.withTrimmedLeft (16.0f).toNearestInt(), juce::Justification::centredLeft, true);
    }
}
}
