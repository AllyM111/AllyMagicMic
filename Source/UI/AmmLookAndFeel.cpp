#include "AmmLookAndFeel.h"

namespace amm
{
AmmLookAndFeel::AmmLookAndFeel()
{
    using namespace theme;
    setColour (juce::ResizableWindow::backgroundColourId, background);
    setColour (juce::DocumentWindow::textColourId, ink);
    setColour (juce::Label::textColourId, ink);
    setColour (juce::TextButton::buttonColourId, panelRaised);
    setColour (juce::TextButton::textColourOffId, ink);
    setColour (juce::TextButton::textColourOnId, ink);
    setColour (juce::ToggleButton::textColourId, ink);
    setColour (juce::ToggleButton::tickColourId, accent);
    setColour (juce::ToggleButton::tickDisabledColourId, inkDim.withAlpha (0.4f));
    setColour (juce::TooltipWindow::backgroundColourId, panelRaised);
    setColour (juce::TooltipWindow::textColourId, ink);
    setColour (juce::TooltipWindow::outlineColourId, accent.withAlpha (0.6f));
    setColour (juce::ScrollBar::thumbColourId, accent.withAlpha (0.45f));

    // Sliders, progress bars, inputs, menus and dialogs
    setColour (juce::Slider::thumbColourId, accentSoft);
    setColour (juce::Slider::trackColourId, accent);
    setColour (juce::Slider::backgroundColourId, panelRaised);
    setColour (juce::Slider::textBoxTextColourId, ink);
    setColour (juce::Slider::textBoxBackgroundColourId, panelRaised);
    setColour (juce::Slider::textBoxOutlineColourId, border);
    setColour (juce::Slider::textBoxHighlightColourId, accent.withAlpha (0.4f));
    setColour (juce::ProgressBar::foregroundColourId, accent);
    setColour (juce::ProgressBar::backgroundColourId, panelRaised);
    setColour (juce::TextEditor::backgroundColourId, charcoal);
    setColour (juce::TextEditor::textColourId, ink);
    setColour (juce::TextEditor::outlineColourId, border);
    setColour (juce::TextEditor::focusedOutlineColourId, accentSoft);
    setColour (juce::TextEditor::highlightColourId, accent.withAlpha (0.4f));
    setColour (juce::TextEditor::highlightedTextColourId, ink);
    setColour (juce::CaretComponent::caretColourId, accentSoft);
    setColour (juce::ComboBox::backgroundColourId, panelRaised);
    setColour (juce::ComboBox::textColourId, ink);
    setColour (juce::ComboBox::outlineColourId, border);
    setColour (juce::ComboBox::arrowColourId, accentSoft);
    setColour (juce::ComboBox::focusedOutlineColourId, accentSoft);
    setColour (juce::PopupMenu::backgroundColourId, panel);
    setColour (juce::PopupMenu::textColourId, ink);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, accent);
    setColour (juce::PopupMenu::highlightedTextColourId, juce::Colours::white);
    setColour (juce::PopupMenu::headerTextColourId, accentSoft);
    setColour (juce::AlertWindow::backgroundColourId, panel);
    setColour (juce::AlertWindow::textColourId, ink);
    setColour (juce::AlertWindow::outlineColourId, accent.withAlpha (0.6f));
    setColour (juce::ListBox::backgroundColourId, charcoal);
    setColour (juce::ListBox::outlineColourId, border);
    setColour (juce::TextButton::buttonOnColourId, accent);
}

juce::Font AmmLookAndFeel::getTextButtonFont (juce::TextButton&, int buttonHeight)
{
    return theme::font (juce::jmin (15.0f, (float) buttonHeight * 0.45f), true);
}

void AmmLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&,
                                           bool highlighted, bool down)
{
    using namespace theme;
    const auto r = b.getLocalBounds().toFloat().reduced (0.5f);
    const bool primary = (bool) b.getProperties().getWithDefault ("primary", false);
    const float dim = b.isEnabled() ? 1.0f : 0.4f;

    if (primary)
    {
        auto grad = accentGradient (r);
        if (highlighted) grad = juce::ColourGradient (accentSoft, r.getX(), r.getY(),
                                                      accent, r.getRight(), r.getBottom(), false);
        if (down) grad = juce::ColourGradient (accentDeep, r.getX(), r.getY(),
                                               accentDeep.darker (0.25f), r.getRight(), r.getBottom(), false);
        if (b.isEnabled())
            g.setGradientFill (grad);
        else
            g.setColour (panelRaised.brighter (0.05f));       // disabled: flat plum, clearly not pink
        g.fillRoundedRectangle (r, 8.0f);
        if (! b.isEnabled())
        {
            g.setColour (border);
            g.drawRoundedRectangle (r, 8.0f, 1.0f);
        }
    }
    else if (b.getToggleState())
    {
        g.setColour (accent.withAlpha (0.30f * dim));
        g.fillRoundedRectangle (r, 8.0f);
        g.setColour (accent.withMultipliedAlpha (dim));
        g.drawRoundedRectangle (r, 8.0f, 1.6f);
    }
    else
    {
        g.setColour ((down ? panelRaised.darker (0.2f) : highlighted ? panelRaised.brighter (0.12f) : panelRaised).withMultipliedAlpha (dim));
        g.fillRoundedRectangle (r, 8.0f);
        g.setColour (border.withMultipliedAlpha (dim));
        g.drawRoundedRectangle (r, 8.0f, 1.0f);
    }

    if (b.hasKeyboardFocus (true))
    {
        g.setColour (accentSoft);
        g.drawRoundedRectangle (r.expanded (1.5f), 9.0f, 1.5f);
    }
}

void AmmLookAndFeel::drawScrollbar (juce::Graphics& g, juce::ScrollBar&, int x, int y, int w, int h,
                                    bool isVertical, int thumbStart, int thumbSize, bool mouseOver, bool mouseDown)
{
    juce::ignoreUnused (x, y, w, h);
    auto thumb = isVertical ? juce::Rectangle<int> (x + 2, thumbStart, w - 4, thumbSize)
                            : juce::Rectangle<int> (thumbStart, y + 2, thumbSize, h - 4);
    g.setColour (theme::border.brighter (mouseDown ? 0.7f : mouseOver ? 0.5f : 0.3f));
    g.fillRoundedRectangle (thumb.toFloat(), 4.0f);
}
}
