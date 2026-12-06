#pragma once
#include "Theme.h"
#include "Audio/AudioDeviceService.h"
#include <functional>

namespace amm
{
/** Logo, current project, live audio-device status, Save and Settings. */
class TopBarComponent : public juce::Component
{
public:
    static constexpr int height = 64;

    TopBarComponent();
    ~TopBarComponent() override;

    std::function<void()> onSettingsClicked;
    std::function<void()> onSaveClicked;

    void setDeviceStatus (const DeviceStatus&);
    /** Empty name means no project is open. */
    void setProjectName (const juce::String&);
    void setSaveEnabled (bool, const juce::String& reasonWhenDisabled = {});

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    class SettingsButton;
    class StatusPill;

    juce::TextButton saveButton { "Save" };
    std::unique_ptr<SettingsButton> settingsButton;
    std::unique_ptr<StatusPill> pill;
    juce::String projectName;
    juce::Rectangle<int> projectArea;
};
}
