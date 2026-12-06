#include "EffectPanel.h"

namespace amm
{
using namespace theme;

EffectPanel::EffectPanel (EffectId e, const EffectsSettings& s, Callbacks c) : effect (e), settings (s), cb (std::move (c))
{
    const auto& info = infoFor (effect);
    setTitle (info.name);
    setDescription (info.description);

    for (auto* b : { &powerButton, &bypass, &solo })
    {
        b->setClickingTogglesState (true);
        addAndMakeVisible (*b);
    }
    for (auto* b : { &reset, &earlier, &later, &details })
        addAndMakeVisible (*b);

    powerButton.setTitle (juce::String (info.name) + " on");
    powerButton.setTooltip ("Include this effect in the chain");
    bypass.setTitle (juce::String (info.name) + " bypass");
    bypass.setTooltip ("Skip the effect but keep its settings, to compare with and without");
    solo.setTitle (juce::String (info.name) + " solo");
    solo.setTooltip ("Hear only this effect (original audio + this effect). Saving is paused while Solo is on.");
    reset.setTooltip ("Put this effect's settings back to their defaults");
    earlier.setTooltip ("Process this effect earlier in the chain");
    later.setTooltip ("Process this effect later in the chain");
    details.setTooltip ("Show or hide the parameters");

    powerButton.onClick = [this] { if (cb.enabledChanged) cb.enabledChanged (effect, powerButton.getToggleState()); };
    bypass.onClick      = [this] { if (cb.bypassChanged)  cb.bypassChanged (effect, bypass.getToggleState()); };
    solo.onClick        = [this] { if (cb.soloChanged)    cb.soloChanged (effect, solo.getToggleState()); };
    reset.onClick       = [this] { if (cb.resetRequested) cb.resetRequested (effect); };
    earlier.onClick     = [this] { if (cb.moveRequested)  cb.moveRequested (effect, -1); };
    later.onClick       = [this] { if (cb.moveRequested)  cb.moveRequested (effect, +1); };
    details.onClick     = [this] { setExpanded (! isExpanded); if (cb.layoutChanged) cb.layoutChanged(); };

    for (size_t p = 0; p < info.params.size(); ++p)
    {
        const auto& pi = info.params[p];
        auto label = std::make_unique<juce::Label>();
        label->setText (pi.label, juce::dontSendNotification);
        label->setFont (font (13.0f));
        label->setColour (juce::Label::textColourId, ink);
        label->setBorderSize ({ 0, 0, 0, 0 });
        label->setInterceptsMouseClicks (false, false);
        addChildComponent (*label);

        auto sl = std::make_unique<juce::Slider> (juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight);
        sl->setRange ((double) pi.min, (double) pi.max, (double) pi.step);
        if (pi.logScale && pi.min > 0.0f)
            sl->setSkewFactorFromMidPoint (std::sqrt ((double) pi.min * (double) pi.max));
        sl->setDoubleClickReturnValue (true, (double) pi.def);
        sl->setTextBoxStyle (juce::Slider::TextBoxRight, false, 88, 22);
        sl->setTextValueSuffix (juce::String (pi.unit).isEmpty() ? juce::String() : " " + juce::String (pi.unit));
        sl->setNumDecimalPlacesToDisplay (pi.step >= 1.0f ? 0 : pi.step >= 0.1f ? 1 : 2);
        sl->setTitle (juce::String (info.name) + " " + pi.label);
        sl->setTooltip (juce::String (pi.tip) + "  (double-click to reset)");
        sl->setColour (juce::Slider::trackColourId, accent);
        sl->setColour (juce::Slider::thumbColourId, accentSoft);
        sl->setColour (juce::Slider::backgroundColourId, panelRaised);
        sl->setColour (juce::Slider::textBoxTextColourId, ink);
        sl->setColour (juce::Slider::textBoxBackgroundColourId, charcoal);
        sl->setColour (juce::Slider::textBoxOutlineColourId, border);
        const int index = (int) p;
        auto* raw = sl.get();
        sl->onValueChange = [this, index, raw] { if (cb.paramChanged) cb.paramChanged (effect, index, (float) raw->getValue()); };
        addChildComponent (*sl);

        labels.push_back (std::move (label));
        sliders.push_back (std::move (sl));
    }
    setMovable (effect != EffectId::pitch, effect != EffectId::pitch);
    refresh();
}

void EffectPanel::refresh()
{
    const auto& st = settings.state (effect);
    powerButton.setToggleState (st.enabled, juce::dontSendNotification);
    bypass.setToggleState (st.bypassed, juce::dontSendNotification);
    bypass.setEnabled (st.enabled);
    for (size_t p = 0; p < sliders.size(); ++p)
    {
        sliders[p]->setValue ((double) settings.get (effect, (int) p), juce::dontSendNotification);
        sliders[p]->setEnabled (st.enabled);
    }
    details.setToggleState (isExpanded, juce::dontSendNotification);
    repaint();
}

void EffectPanel::setSolo (bool on) { solo.setToggleState (on, juce::dontSendNotification); }

void EffectPanel::setMovable (bool canEarlier, bool canLater)
{
    earlier.setEnabled (canEarlier);
    later.setEnabled (canLater);
    earlier.setVisible (effect != EffectId::pitch);
    later.setVisible (effect != EffectId::pitch);
    resized();
}

void EffectPanel::setExpanded (bool e)
{
    isExpanded = e;
    for (size_t p = 0; p < sliders.size(); ++p)
    {
        sliders[p]->setVisible (e);
        labels[p]->setVisible (e);
    }
    details.setToggleState (e, juce::dontSendNotification);
    details.setButtonText (e ? "Hide" : "Settings");
    resized();
    repaint();
}

int EffectPanel::heightForWidth (int) const
{
    const int rows = isExpanded ? (int) sliders.size() : 0;
    return pad + headerH + buttonRowH + 8 + (isExpanded ? rows * rowH + 6 : 24) + pad - 4;
}

void EffectPanel::paint (juce::Graphics& g)
{
    const auto& st = settings.state (effect);
    const auto r = getLocalBounds().toFloat();
    g.setColour (panelRaised.darker (0.25f));
    g.fillRoundedRectangle (r, 10.0f);
    g.setColour (border);
    g.drawRoundedRectangle (r.reduced (0.5f), 10.0f, 1.0f);

    const auto stripe = ! st.enabled ? border : st.bypassed ? warn : accentSoft;
    g.setColour (stripe);
    g.fillRoundedRectangle (r.getX() + 1.0f, r.getY() + 10.0f, 3.5f, r.getHeight() - 20.0f, 1.5f);

    auto head = getLocalBounds().reduced (pad, 0).withTrimmedTop (pad - 4).removeFromTop (headerH);
    g.setColour (st.enabled ? ink : inkDim);
    g.setFont (font (15.0f, true));
    g.drawText (infoFor (effect).name, head.removeFromLeft (head.getWidth() - 90), juce::Justification::centredLeft);
    g.setColour (! st.enabled ? inkDim : st.bypassed ? warn : ok);
    g.setFont (font (12.5f, true));
    g.drawText (! st.enabled ? "OFF" : st.bypassed ? "BYPASSED" : "ACTIVE", head, juce::Justification::centredRight);

    if (! isExpanded)
    {
        auto line = getLocalBounds().reduced (pad, 0).withTrimmedTop (pad - 4 + headerH + buttonRowH + 8).removeFromTop (22);
        g.setColour (inkDim);
        g.setFont (font (12.5f));
        g.drawText (settings.describe (effect), line, juce::Justification::centredLeft, true);
    }
}

void EffectPanel::resized()
{
    auto r = getLocalBounds().reduced (pad, 0);
    r.removeFromTop (pad - 4);
    r.removeFromTop (headerH);
    auto row = r.removeFromTop (buttonRowH);
    std::vector<juce::TextButton*> buttons { &powerButton, &bypass, &solo, &reset };
    if (earlier.isVisible()) { buttons.push_back (&earlier); buttons.push_back (&later); }
    buttons.push_back (&details);
    const int gap = 5;
    const int w = (row.getWidth() - gap * ((int) buttons.size() - 1)) / (int) buttons.size();
    for (auto* b : buttons)
    {
        b->setBounds (row.removeFromLeft (w));
        row.removeFromLeft (gap);
    }
    r.removeFromTop (8);
    if (isExpanded)
    {
        for (size_t p = 0; p < sliders.size(); ++p)
        {
            auto line = r.removeFromTop (rowH);
            labels[p]->setBounds (line.removeFromLeft (112));
            sliders[p]->setBounds (line);
        }
    }
}
}
