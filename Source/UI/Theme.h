#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_basics/juce_audio_basics.h>

namespace amm::theme
{
// Premium pink studio palette: near-black plum base, raised plum cards, hot-pink accent family.
inline const juce::Colour background   { 0xff110b12 };
inline const juce::Colour charcoal     { 0xff17101b };   // sidebar / top bar
inline const juce::Colour panel        { 0xff211723 };   // cards
inline const juce::Colour panelRaised  { 0xff2b1d2e };   // controls on cards
inline const juce::Colour border       { 0xff3b293b };
inline const juce::Colour ink          { 0xfffff5fa };
inline const juce::Colour inkDim       { 0xffbdaab9 };
inline const juce::Colour accent       { 0xffff3d81 };   // main pink
inline const juce::Colour accentSoft   { 0xffff75a8 };   // secondary pink: highlights, focus, selected icons
inline const juce::Colour accentDeep   { 0xffd81b60 };   // deep pink: gradients, pressed states
inline const juce::Colour ok           { 0xff34d399 };
inline const juce::Colour warn         { 0xfffbbf24 };
inline const juce::Colour error        { 0xfffb7185 };

constexpr float cornerRadius = 12.0f;

/** Middle dot separator. Non-ASCII text must go through fromUTF8, never a bare char*. */
inline const juce::String dot = juce::String::fromUTF8 ("\xc2\xb7");

inline juce::Font font (float height, bool bold = false)
{
    return juce::Font (juce::FontOptions (height, bold ? juce::Font::bold : juce::Font::plain));
}

inline juce::ColourGradient accentGradient (juce::Rectangle<float> r)
{
    return juce::ColourGradient (accent, r.getX(), r.getY(), accentDeep, r.getRight(), r.getBottom(), false);
}
}
