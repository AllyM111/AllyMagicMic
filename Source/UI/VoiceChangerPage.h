#pragma once
#include "Theme.h"
#include "WaveformView.h"
#include "LevelMeter.h"
#include "EffectPanel.h"
#include <optional>
#include "Audio/AudioDeviceService.h"
#include "Audio/ClipIO.h"
#include "Effects/VoicePreset.h"
#include "Effects/VoiceProcessor.h"
#include "Playback/ClipPlayer.h"
#include "Recording/Recorder.h"
#include "Settings/AppSettings.h"

namespace amm
{
/** Milestones 2-3: record or import audio, listen, build a voice with a preset and/or the effects chain (pitch/formant, EQ,
    noise reduction, gate, compressor, distortion, chorus, delay, reverb), hear the result, save / export WAV.
    Every control on this page does real work; controls that cannot work right now (no microphone, nothing to play,
    nothing processed yet) are disabled and say why in their tooltip. */
class VoiceChangerPage : public juce::Component,
                         private juce::Timer,
                         private juce::ChangeListener
{
public:
    enum class Mode { original, processed };
    enum class Severity { info, good, warning, problem };

    VoiceChangerPage (AudioDeviceService&, AppSettings&);
    ~VoiceChangerPage() override;

    // ---- actions (what the buttons call; public so they can be driven without a mouse)
    /** Starts or stops recording. Returns an error message when recording could not start. */
    juce::String toggleRecording();
    bool importFile (const juce::File&);
    void selectPreset (const juce::String& presetId);
    void setIntensity (float zeroToOne);
    void startProcessing (bool isLivePreviewRefresh = false);
    void cancelProcessing();

    // ---- Phase 3: the effects chain
    const EffectsSettings& effects() const noexcept { return fx; }
    void setEffectParam (EffectId, int param, float value);
    void setEffectEnabled (EffectId, bool);
    void setEffectBypassed (EffectId, bool);
    void resetEffect (EffectId);
    void resetChain();                                  // everything off, default order (the "Custom Effects" starting point)
    void moveEffect (EffectId, int direction);          // -1 earlier, +1 later
    /** Loads a whole chain (from the Voice Library) at full intensity. The preset name is shown as the voice in use. */
    void applyExternalEffects (const EffectsSettings&, const juce::String& name);
    void setSolo (std::optional<EffectId>);             // hear only this effect; saving is paused while on
    std::optional<EffectId> solo() const noexcept { return soloId; }
    void setAutoPreview (bool);                         // re-render automatically when a setting changes (default on)
    bool autoPreview() const noexcept { return autoPreviewOn; }
    bool isPreviewStale() const noexcept { return previewStale || pendingTicks > 0; }
    bool isModifiedPreset() const noexcept { return customised; }
    EffectPanel* effectPanel (EffectId);
    const juce::AudioBuffer<float>* originalBuffer() const noexcept { return original.get(); }
    void setMode (Mode);
    void togglePlayback();
    void stopPlayback();
    juce::Result saveProcessedToRecordings (juce::File* savedAs = nullptr);
    juce::Result exportProcessed (const juce::File&);

    // ---- state
    bool hasOriginal() const noexcept { return original != nullptr; }
    bool hasProcessed() const noexcept { return processed != nullptr; }
    bool isProcessing() const noexcept { return worker != nullptr; }
    Mode mode() const noexcept { return viewMode; }
    juce::String presetId() const { return preset->id; }
    float intensity() const noexcept { return intensityValue; }
    double originalSeconds() const;
    double processedSeconds() const;
    float lastOutputPeak() const noexcept { return processedPeak; }
    juce::String statusText() const { return status; }
    Severity statusSeverity() const noexcept { return statusLevel; }
    juce::String exportStatusText() const { return exportStatus; }
    bool isButtonEnabled (const juce::String& name) const;   // "record", "import", "play", "stop", "process", "save", "export"
    juce::File recordingsFolder() const { return settings.recordingsDirectory(); }
    Recorder& recorder() noexcept { return recorderService; }
    ClipPlayer& player() noexcept { return clipPlayer; }
    const juce::AudioBuffer<float>* processedBuffer() const noexcept { return processed.get(); }

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    void visibilityChanged() override;

private:
    struct Canvas;
    class Worker;

    void timerCallback() override;
    void changeListenerCallback (juce::ChangeBroadcaster*) override;

    void layoutCanvas();
    void refreshControls();
    void refreshPresetText();
    void applyPresetToChain();
    void settingsChanged (const juce::String& reason);
    void syncPanels();
    void layoutPanelStates();
    EffectsSettings effectiveSettings() const;
    juce::String presetLabel() const;
    EffectsSettings externalFx;
    juce::String externalName;           // set by applyExternalEffects; cleared when a preset is chosen
    void setStatus (const juce::String&, Severity);
    void setExportStatus (const juce::String&, Severity);

    void setOriginal (AudioClip&&);
    void showCurrentClip();
    void stopRecordingAndLoad();
    void finishRecording (const juce::File&);
    void processingFinished (juce::uint32 job, std::shared_ptr<ProcessedAudio>);
    void chooseImportFile();
    void chooseExportFile();
    static juce::String formatTime (double seconds);

    AudioDeviceService& audio;
    AppSettings& settings;
    Recorder recorderService;
    ClipPlayer clipPlayer;

    // data
    std::shared_ptr<const juce::AudioBuffer<float>> original, processed;
    double rate = 44100.0;
    juce::String originalName, originalDetail;
    const VoicePreset* preset = nullptr;
    float intensityValue = 1.0f;
    EffectsSettings fx;                  // the chain being edited; every processing job gets its own copy
    bool customised = false;             // settings differ from the selected preset
    std::optional<EffectId> soloId;
    bool autoPreviewOn = true, autoSession = false, previewStale = false, jobIsLive = false;
    int pendingTicks = 0;
    Mode viewMode = Mode::original;
    juce::String processedWith;
    float processedPeak = 0.0f;
    juce::String status, exportStatus;
    Severity statusLevel = Severity::info, exportLevel = Severity::info;
    bool uiRecording = false;
    juce::uint32 jobId = 0;
    std::unique_ptr<Worker> worker;
    double progressValue = 0.0;

    // widgets (children of the scrolling canvas)
    std::unique_ptr<Canvas> canvas;
    juce::Viewport viewport;
    juce::TextButton recordButton { "Record" }, importButton { "Import audio..." };
    juce::Label elapsedLabel, statusLabel;
    LevelMeter meter;
    WaveformView waveform;
    juce::TextButton playButton { "Play" }, stopButton { "Stop" };
    juce::Label timeLabel;
    juce::TextButton originalButton { "Original" }, processedButton { "Processed" };
    std::vector<std::unique_ptr<juce::TextButton>> presetButtons;
    juce::Label presetDescription, presetEffects, intensityLabel;
    juce::Slider intensitySlider;
    juce::TextButton processButton { "Process" };
    juce::ProgressBar progressBar { progressValue };
    juce::TextButton autoButton { "Auto preview" }, resetChainButton { "Reset chain" };
    juce::Label chainLabel;
    std::vector<std::unique_ptr<EffectPanel>> panels;
    juce::TextButton saveButton { "Save to Recordings" }, exportButton { "Export WAV..." }, folderButton { "Open recordings folder" };
    juce::Label exportLabel, mp3Note;

    std::unique_ptr<juce::FileChooser> chooser;
    juce::File lastImportDir;

    // card geometry computed by layoutCanvas(), painted by the canvas
    struct Card { juce::Rectangle<int> bounds; juce::String step, title; };
    std::vector<Card> cards;
    juce::Rectangle<int> headerBounds;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VoiceChangerPage)
};
}
