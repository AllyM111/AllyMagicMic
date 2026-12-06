#include "MainWindow.h"

namespace amm
{
MainWindow::MainWindow (AppSettings& s, AudioDeviceService& a)
    : juce::DocumentWindow ("Ally Magic Mic", theme::background, juce::DocumentWindow::allButtons),
      settings (s)
{
    juce::LookAndFeel::setDefaultLookAndFeel (&lookAndFeel);
    setUsingNativeTitleBar (true);
    setContentOwned (new MainComponent (s, a), true);
    setResizable (true, true);
    setResizeLimits (760, 560, 4096, 2400);

    const auto saved = s.windowState();
    if (saved.isEmpty() || ! restoreWindowStateFromString (saved))
        centreWithSize (1280, 800);

    setVisible (true);
}

MainWindow::~MainWindow()
{
    saveWindowState();
    clearContentComponent();
    juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
}

void MainWindow::saveWindowState() { settings.setWindowState (getWindowStateAsString()); }

void MainWindow::closeButtonPressed()
{
    saveWindowState();
    juce::JUCEApplicationBase::quit();
}
}
