#pragma once
#include "Theme.h"
#include "App/Navigation.h"

namespace amm
{
/** Page for a studio whose milestone has not been completed yet. It says exactly that and lists what the page
    will contain; it has no controls that pretend to work. Removed page by page as milestones land. */
class StudioPage : public juce::Component
{
public:
    explicit StudioPage (Page);
    void paint (juce::Graphics&) override;

private:
    Page page;
};
}
