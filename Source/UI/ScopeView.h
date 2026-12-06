#pragma once
#include "Theme.h"
#include "Live/LiveEngine.h"

namespace amm
{
/** Scrolling picture of the last ~6 seconds of the processed signal (newest on the right). */
class ScopeView : public juce::Component
{
public:
    ScopeView() { setInterceptsMouseClicks (false, false); }
    void update (const LiveScope&);
    void setActive (bool a) { active = a; repaint(); }
    void paint (juce::Graphics&) override;

private:
    std::vector<std::pair<float, float>> columns;
    bool active = false;
};
}
