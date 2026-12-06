#pragma once
#include "Theme.h"
#include "EffectPanel.h"
#include "LevelMeter.h"
#include "ScopeView.h"
#include "Audio/AudioDeviceService.h"
#include "Audio/ClipIO.h"
#include "Effects/VoicePreset.h"
#include "Live/LiveEngine.h"
#include "Settings/AppSettings.h"

namespace amm
{
/** Live microphone studio: hear yourself through the effects chain in real time, watch the levels, mute, and record
    both the processed and the untouched take. Reuses the Voice Changer's effect processors, presets and cards.
    Safety first: the microphone is only open while "Start live" is on, monitoring starts OFF, a runaway feedback loop
    switches the monitor off by itself, and leaving the page closes the microphone (unless a take is being recorded). */
class LiveMicrophonePage : public juce::Component,
                           private juce::Timer,
                           private juce::ChangeListener
{
public:
    enum class Severity { info, good, warning, problem };

    LiveMicrophonePage (AudioDeviceService&, AppSettings&);
    ~LiveMicrophonePage() override;

    // ---- actions (what the buttons call; public so they can be driven without a mouse)
    juce::String startLive();                       // returns an error message, or empty
    void stopLive();
    juce::String toggleRecording();
    void setMonitor (bool);
    void setMuted (bool);
    void selectPreset (const juce::String&);
    void setEffectParam (EffectId, int, float);
    void setEffectEnabled (EffectId, bool);
    void setEffectBypassed (EffectId, bool);
    void resetEffect (EffectId);
    void resetChain();
    void moveEffect (EffectId, int direction);
    /** Loads a whole chain (from the Voice Library). Noise reduction is offline only and is switched off here. */
    void applyExternalEffects (const EffectsSettings&, const juce::String& name);
    void setSolo (std::optional<EffectId>);

    // ---- state
    LiveEngine& engine() noexcept { return live; }
    const EffectsSettings& effects() const noexcept { return fx; }
    EffectPanel* effectPanel (EffectId id);         // nullptr for noise reduction, which has no live card
    juce::String presetId() const { return preset->id; }
    bool isModifiedPreset() const noexcept { return customised; }
    std::optional<EffectId> solo() const noexcept { return soloId; }
    juce::String statusText() const { return status; }
    Severity statusSeverity() const noexcept { return statusLevel; }
    juce::String recordStatusText() const { return recordStatus; }
    juce::String warningText() const { return warning; }
    bool isButtonEnabled (const juce::String& name) const;   // "live", "monitor", "mute", "record"
    bool keepsDryTake() const noexcept { return dryToggle.getToggleState(); }
    void setKeepDryTake (bool on) { dryToggle.setToggleState (on, juce::dontSendNotification); }

    void paint (juce::Graphics&) override;
    void resized() override;
    void visibilityChanged() override;

private:
    struct Canvas;
    void timerCallback() override;
    void changeListenerCallback (juce::ChangeBroadcaster*) override;

    void layoutCanvas();
    void refreshControls();
    void refreshText();
    void syncPanels();
    void applyPresetToChain();
    juce::String externalName;
    EffectsSettings externalFx;
    void settingsChanged();
    void pushSettings();
    void setStatus (const juce::String&, Severity);
    static juce::String formatTime (double);

    AudioDeviceService& audio;
    AppSettings& settings;
    LiveEngine live;
    EffectsSettings fx;
    const VoicePreset* preset = nullptr;
    bool customised = false;
    std::optional<EffectId> soloId;
    int pushTicks = 0;

    juce::String status, recordStatus, warning;
    Severity statusLevel = Severity::info;
    bool startedBefore = false;
    bool lastHasInput = false;

    std::unique_ptr<Canvas> canvas;
    juce::Viewport viewport;
    juce::TextButton liveButton { "Start live" }, monitorButton { "Hear myself" }, muteButton { "Mute mic" };
    juce::Label deviceLabel, statusLabel, warningLabel, latencyLabel, inLabel, outLabel, gainLabel, volumeLabel, elapsedLabel, recordLabel, presetDescription, chainLabel;
    LevelMeter inMeter, outMeter;
    ScopeView scopeView;
    juce::Slider gainSlider, volumeSlider;
    juce::TextButton recordButton { "Record" }, folderButton { "Open recordings folder" };
    juce::ToggleButton dryToggle { "Also keep the unprocessed take" };
    std::vector<std::unique_ptr<juce::TextButton>> presetButtons;
    juce::TextButton resetChainButton { "Reset chain" };
    std::vector<std::unique_ptr<EffectPanel>> panels;   // indexed by EffectId; the noise reduction slot is null

    struct Card { juce::Rectangle<int> bounds; juce::String step, title; };
    std::vector<Card> cards;
    juce::Rectangle<int> headerBounds;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LiveMicrophonePage)
};
}
