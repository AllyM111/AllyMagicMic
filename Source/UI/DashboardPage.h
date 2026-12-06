#pragma once
#include "Theme.h"
#include "App/Navigation.h"
#include "Audio/AudioDeviceService.h"
#include <functional>

namespace amm
{
/** Dashboard: real audio-device status, one-click access to every studio, recent projects. */
class DashboardPage : public juce::Component
{
public:
    DashboardPage();
    ~DashboardPage() override;

    std::function<void (Page)> onOpenPage;

    void setDeviceStatus (const DeviceStatus&);

    void resized() override;
    void paint (juce::Graphics&) override;

private:
    class Content;
    juce::Viewport viewport;
    std::unique_ptr<Content> content;
};
}
