#include "Icons.h"

namespace amm::icons
{
namespace
{
// Every icon is authored on a 24 x 24 grid and scaled to fit.
juce::Path buildPath (Page page)
{
    juce::Path p;
    switch (page)
    {
        case Page::Dashboard:
            p.addRoundedRectangle (3.5f, 3.5f, 7.0f, 7.0f, 1.8f);
            p.addRoundedRectangle (13.5f, 3.5f, 7.0f, 7.0f, 1.8f);
            p.addRoundedRectangle (3.5f, 13.5f, 7.0f, 7.0f, 1.8f);
            p.addRoundedRectangle (13.5f, 13.5f, 7.0f, 7.0f, 1.8f);
            break;

        case Page::TextToVoice:   // speech bubble with ink lines
            p.addRoundedRectangle (3.0f, 4.0f, 18.0f, 13.0f, 3.0f);
            p.startNewSubPath (8.0f, 17.0f); p.lineTo (7.0f, 21.0f); p.lineTo (12.0f, 17.0f);
            p.startNewSubPath (7.5f, 9.0f);  p.lineTo (16.5f, 9.0f);
            p.startNewSubPath (7.5f, 12.5f); p.lineTo (13.5f, 12.5f);
            break;

        case Page::VoiceChanger:  // level bars of different height
            for (int i = 0; i < 5; ++i)
            {
                static const float h[] { 5.0f, 12.0f, 18.0f, 9.0f, 14.0f };
                const float x = 4.5f + (float) i * 3.8f;
                p.startNewSubPath (x, 12.0f - h[i] * 0.5f);
                p.lineTo (x, 12.0f + h[i] * 0.5f);
            }
            break;

        case Page::LiveMicrophone:  // drawn from micPath() in draw()
            break;

        case Page::AudioEditor:   // waveform clip with a playhead
            p.addRoundedRectangle (3.0f, 6.0f, 18.0f, 12.0f, 2.5f);
            p.startNewSubPath (12.0f, 3.0f); p.lineTo (12.0f, 21.0f);
            p.startNewSubPath (6.5f, 12.0f); p.lineTo (8.0f, 12.0f);
            p.startNewSubPath (9.5f, 9.5f);  p.lineTo (9.5f, 14.5f);
            p.startNewSubPath (15.0f, 10.5f); p.lineTo (15.0f, 13.5f);
            p.startNewSubPath (17.5f, 12.0f); p.lineTo (18.5f, 12.0f);
            break;

        case Page::VoiceLibrary:  // three books
            p.addRoundedRectangle (4.0f, 4.0f, 4.5f, 16.0f, 1.2f);
            p.addRoundedRectangle (10.0f, 4.0f, 4.5f, 16.0f, 1.2f);
            p.startNewSubPath (16.5f, 6.0f); p.lineTo (20.0f, 5.0f); p.lineTo (21.0f, 19.0f); p.lineTo (17.5f, 20.0f); p.closeSubPath();
            break;

        case Page::Projects:      // folder
            p.startNewSubPath (3.0f, 7.5f);
            p.lineTo (3.0f, 18.0f);
            p.quadraticTo (3.0f, 19.5f, 4.5f, 19.5f);
            p.lineTo (19.5f, 19.5f);
            p.quadraticTo (21.0f, 19.5f, 21.0f, 18.0f);
            p.lineTo (21.0f, 9.0f);
            p.quadraticTo (21.0f, 7.5f, 19.5f, 7.5f);
            p.lineTo (11.0f, 7.5f);
            p.lineTo (9.0f, 5.0f);
            p.lineTo (4.5f, 5.0f);
            p.quadraticTo (3.0f, 5.0f, 3.0f, 6.5f);
            p.closeSubPath();
            break;

        case Page::Settings:      // ring with eight teeth
            p.addEllipse (8.0f, 8.0f, 8.0f, 8.0f);
            for (int i = 0; i < 8; ++i)
            {
                const float a = juce::MathConstants<float>::twoPi * (float) i / 8.0f;
                p.startNewSubPath (12.0f + std::cos (a) * 6.2f, 12.0f + std::sin (a) * 6.2f);
                p.lineTo (12.0f + std::cos (a) * 9.0f, 12.0f + std::sin (a) * 9.0f);
            }
            break;
    }
    return p;
}

juce::Path micPath()
{
    juce::Path p;
    p.addRoundedRectangle (8.5f, 2.5f, 7.0f, 12.0f, 3.5f);       // capsule
    p.startNewSubPath (5.0f, 11.0f);                             // pick-up arc
    p.cubicTo (5.0f, 18.5f, 19.0f, 18.5f, 19.0f, 11.0f);
    p.startNewSubPath (12.0f, 17.5f); p.lineTo (12.0f, 21.5f);   // stand
    p.startNewSubPath (8.5f, 21.5f);  p.lineTo (15.5f, 21.5f);
    return p;
}

void strokeFitted (juce::Graphics& g, const juce::Path& path, juce::Rectangle<float> area,
                   juce::Colour colour, float strokeWidth)
{
    const float scale = juce::jmin (area.getWidth(), area.getHeight()) / 24.0f;
    const auto t = juce::AffineTransform::scale (scale)
                       .translated (area.getCentreX() - 12.0f * scale, area.getCentreY() - 12.0f * scale);
    g.setColour (colour);
    g.strokePath (path, juce::PathStrokeType (strokeWidth,
                                              juce::PathStrokeType::curved, juce::PathStrokeType::rounded), t);
}
}

void draw (juce::Graphics& g, Page page, juce::Rectangle<float> area, juce::Colour colour, float strokeWidth)
{
    if (page == Page::LiveMicrophone)
        strokeFitted (g, micPath(), area, colour, strokeWidth);
    else
        strokeFitted (g, buildPath (page), area, colour, strokeWidth);
}

void drawMicrophone (juce::Graphics& g, juce::Rectangle<float> area, juce::Colour colour, float strokeWidth)
{
    strokeFitted (g, micPath(), area, colour, strokeWidth);
}
}
