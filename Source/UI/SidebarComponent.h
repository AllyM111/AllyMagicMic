#pragma once
#include "Theme.h"
#include "App/Navigation.h"
#include <functional>
#include <memory>

namespace amm
{
/** Left navigation. One accessible, keyboard-focusable button per page, with an animated accent indicator.
    Collapses to icons only on narrow windows. */
class SidebarComponent : public juce::Component,
                         private juce::Timer
{
public:
    static constexpr int expandedWidth = 232;
    static constexpr int collapsedWidth = 72;

    SidebarComponent();
    ~SidebarComponent() override;

    std::function<void (Page)> onPageSelected;

    /** Highlights a page. Fires onPageSelected only when notify is true. */
    void setSelectedPage (Page, bool notify);
    Page selectedPage() const noexcept { return selected; }

    void setCollapsed (bool);
    bool isCollapsed() const noexcept { return collapsed; }

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    class NavButton;
    class SocialButton;
    void timerCallback() override;
    juce::Rectangle<int> buttonBoundsFor (Page) const;

    std::vector<std::unique_ptr<NavButton>> buttons;
    std::unique_ptr<SocialButton> youtubeButton, instagramButton, websiteButton;
    Page selected = Page::Dashboard;
    bool collapsed = false;
    bool indicatorPlaced = false;
    float indicatorY = 0.0f, indicatorTargetY = 0.0f, indicatorH = 40.0f;
};
}
