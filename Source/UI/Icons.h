#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "App/Navigation.h"

namespace amm::icons
{
/** Draws the vector icon for a page, fitted inside `area`, stroked with `colour`. */
void draw (juce::Graphics&, Page, juce::Rectangle<float> area, juce::Colour colour, float strokeWidth = 1.8f);

/** The microphone glyph used by the logo. */
void drawMicrophone (juce::Graphics&, juce::Rectangle<float> area, juce::Colour colour, float strokeWidth = 1.8f);
}
