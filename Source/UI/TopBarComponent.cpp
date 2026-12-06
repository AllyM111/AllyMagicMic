#include "TopBarComponent.h"
#include "Icons.h"

namespace amm
{
class TopBarComponent::SettingsButton : public juce::Button
{
public:
    SettingsButton() : juce::Button ("Settings")
    {
        setTooltip ("Settings");
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }
    void paintButton (juce::Graphics& g, bool hover, bool down) override
    {
        using namespace theme;
        auto r = getLocalBounds().toFloat().reduced (1.0f);
        g.setColour (down ? panelRaised.darker (0.2f) : hover ? panelRaised.brighter (0.1f) : panelRaised);
        g.fillRoundedRectangle (r, 8.0f);
        g.setColour (border);
        g.drawRoundedRectangle (r, 8.0f, 1.0f);
        if (hasKeyboardFocus (true))
        {
            g.setColour (accentSoft);
            g.drawRoundedRectangle (r.expanded (1.0f), 9.0f, 1.5f);
        }
        icons::draw (g, Page::Settings, r.withSizeKeepingCentre (20.0f, 20.0f), hover ? ink : inkDim);
    }
};

class TopBarComponent::StatusPill : public juce::Component,
                                    public juce::SettableTooltipClient
{
public:
    StatusPill() { setInterceptsMouseClicks (true, false); }

    void set (const DeviceStatus& s)
    {
        status = s;
        label = s.pillText();
        colour = ! s.initialised ? theme::error : ! s.hasInput() ? theme::warn : theme::ok;
        tip = "Audio driver: " + (s.typeName.isEmpty() ? juce::String ("none") : s.typeName)
              + "\nInput: " + (s.hasInput() ? s.inputName : juce::String ("none"))
              + "\nOutput: " + (s.hasOutput() ? s.outputName : juce::String ("none"));
        setTooltip (tip);
        setTitle ("Audio device status");
        setDescription (label);
        repaint();
    }

    int idealWidth() const
    {
        juce::GlyphArrangement glyphs;
        glyphs.addLineOfText (theme::font (13.0f), label, 0.0f, 0.0f);
        return 44 + (int) std::ceil (glyphs.getBoundingBox (0, -1, true).getWidth());
    }

    void paint (juce::Graphics& g) override
    {
        using namespace theme;
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (panel);
        g.fillRoundedRectangle (r, r.getHeight() / 2);
        g.setColour (border);
        g.drawRoundedRectangle (r, r.getHeight() / 2, 1.0f);
        g.setColour (colour);
        g.fillEllipse (14.0f, r.getCentreY() - 4.0f, 8.0f, 8.0f);
        g.setColour (ink);
        g.setFont (font (13.0f));
        g.drawText (label, 30, 0, getWidth() - 40, getHeight(), juce::Justification::centredLeft, true);
    }

private:
    DeviceStatus status;
    juce::String label, tip;
    juce::Colour colour = theme::warn;
};

TopBarComponent::TopBarComponent()
{
    settingsButton = std::make_unique<SettingsButton>();
    pill = std::make_unique<StatusPill>();

    saveButton.getProperties().set ("primary", true);
    saveButton.onClick = [this] { if (onSaveClicked) onSaveClicked(); };
    settingsButton->onClick = [this] { if (onSettingsClicked) onSettingsClicked(); };

    addAndMakeVisible (saveButton);
    addAndMakeVisible (*settingsButton);
    addAndMakeVisible (*pill);
    setSaveEnabled (false, "No project is open");
    pill->set (DeviceStatus {});
}

TopBarComponent::~TopBarComponent() = default;

void TopBarComponent::setDeviceStatus (const DeviceStatus& s) { pill->set (s); resized(); }

void TopBarComponent::setProjectName (const juce::String& n) { projectName = n; repaint(); }

void TopBarComponent::setSaveEnabled (bool enabled, const juce::String& reason)
{
    saveButton.setEnabled (enabled);
    saveButton.setTooltip (enabled ? juce::String ("Save project") : reason);
}

void TopBarComponent::resized()
{
    auto r = getLocalBounds().reduced (16, 12);
    settingsButton->setBounds (r.removeFromRight (40));
    r.removeFromRight (10);
    saveButton.setBounds (r.removeFromRight (88));
    r.removeFromRight (12);
    pill->setBounds (r.removeFromRight (juce::jmin (pill->idealWidth(), 280)));
    r.removeFromLeft (230);                       // logo
    projectArea = r.withTrimmedRight (12);
    repaint();
}

void TopBarComponent::paint (juce::Graphics& g)
{
    using namespace theme;
    g.fillAll (charcoal);
    g.setColour (border);
    g.fillRect (0, getHeight() - 1, getWidth(), 1);

    // Logo mark
    const auto mark = juce::Rectangle<float> (20.0f, (float) getHeight() / 2 - 17.0f, 34.0f, 34.0f);
    g.setGradientFill (accentGradient (mark));
    g.fillRoundedRectangle (mark, 10.0f);
    icons::drawMicrophone (g, mark.reduced (6.0f), juce::Colours::white, 1.9f);

    // Wordmark: ALLY (white) MAGIC (pink) MIC (soft pink)
    juce::AttributedString name;
    name.append ("ALLY ", font (15.0f, true), ink);
    name.append ("MAGIC ", font (15.0f, true), accent);
    name.append ("MIC", font (15.0f, true), accentSoft);
    name.setJustification (juce::Justification::centredLeft);
    name.draw (g, juce::Rectangle<float> (64.0f, 0.0f, 170.0f, (float) getHeight()));

    // Current project: small caption above the name, vertically centred as a pair.
    if (projectArea.getWidth() > 120)
    {
        const int top = (getHeight() - 36) / 2;
        g.setColour (inkDim);
        g.setFont (font (11.0f, true));
        g.drawText ("PROJECT", projectArea.getX(), top, projectArea.getWidth(), 14, juce::Justification::centredLeft);
        g.setColour (projectName.isEmpty() ? inkDim : ink);
        g.setFont (font (15.0f, projectName.isNotEmpty()));
        g.drawText (projectName.isEmpty() ? juce::String ("No project open") : projectName,
                    projectArea.getX(), top + 15, projectArea.getWidth(), 21, juce::Justification::centredLeft, true);
    }
}
}
