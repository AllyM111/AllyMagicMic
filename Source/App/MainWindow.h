#pragma once
#include "MainComponent.h"
#include "UI/AmmLookAndFeel.h"

namespace amm
{
class MainWindow : public juce::DocumentWindow
{
public:
    MainWindow (AppSettings&, AudioDeviceService&);
    ~MainWindow() override;

    void closeButtonPressed() override;

private:
    void saveWindowState();

    AppSettings& settings;
    AmmLookAndFeel lookAndFeel;
};
}
