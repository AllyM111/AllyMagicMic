#pragma once
#include "Theme.h"

namespace amm
{
/** Dark premium look for standard JUCE widgets. Buttons with the property "primary" = true get the accent gradient. */
class AmmLookAndFeel : public juce::LookAndFeel_V4
{
public:
    AmmLookAndFeel();

    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&,
                               bool highlighted, bool down) override;
    juce::Font getTextButtonFont (juce::TextButton&, int buttonHeight) override;
    void drawScrollbar (juce::Graphics&, juce::ScrollBar&, int x, int y, int w, int h,
                        bool isVertical, int thumbStart, int thumbSize, bool mouseOver, bool mouseDown) override;
    int getDefaultScrollbarWidth() override { return 10; }
};
}
