#pragma once
#include "Theme.h"
#include "Effects/EffectsSettings.h"

namespace amm
{
/** One effect of the chain as a card: name, status, On / Bypass / Solo / Reset, move earlier / later, and one slider per
    parameter (generated from the parameter table, so every control maps to a real DSP parameter).
    The panel never owns settings: it shows the page's EffectsSettings and reports edits through callbacks. */
class EffectPanel : public juce::Component
{
public:
    struct Callbacks
    {
        std::function<void (EffectId, int param, float value)> paramChanged;
        std::function<void (EffectId, bool enabled)> enabledChanged;
        std::function<void (EffectId, bool bypassed)> bypassChanged;
        std::function<void (EffectId, bool solo)> soloChanged;
        std::function<void (EffectId)> resetRequested;
        std::function<void (EffectId, int direction)> moveRequested;
        std::function<void()> layoutChanged;
    };

    EffectPanel (EffectId, const EffectsSettings&, Callbacks);

    EffectId id() const noexcept { return effect; }
    /** Brings every widget in line with the settings (without sending callbacks). */
    void refresh();
    void setSolo (bool);
    void setMovable (bool canEarlier, bool canLater);
    void setExpanded (bool);
    bool expanded() const noexcept { return isExpanded; }
    int heightForWidth (int width) const;

    juce::Slider* slider (int param) { return param >= 0 && param < (int) sliders.size() ? sliders[(size_t) param].get() : nullptr; }
    juce::TextButton& onButton() { return powerButton; }
    juce::TextButton& bypassButton() { return bypass; }
    juce::TextButton& soloButton() { return solo; }
    juce::TextButton& resetButton() { return reset; }
    juce::TextButton& earlierButton() { return earlier; }
    juce::TextButton& laterButton() { return later; }
    juce::TextButton& detailsButton() { return details; }

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    static constexpr int headerH = 34, buttonRowH = 30, rowH = 28, pad = 14;

    EffectId effect;
    const EffectsSettings& settings;
    Callbacks cb;
    bool isExpanded = false;

    juce::TextButton powerButton { "On" }, bypass { "Bypass" }, solo { "Solo" }, reset { "Reset" },
                     earlier { "Earlier" }, later { "Later" }, details { "Settings" };
    std::vector<std::unique_ptr<juce::Label>> labels;
    std::vector<std::unique_ptr<juce::Slider>> sliders;
};
}
