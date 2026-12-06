#pragma once
#include "Theme.h"
#include "EditorWaveform.h"
#include "Audio/AudioDeviceService.h"
#include "Audio/ClipIO.h"
#include "Editor/EditableClip.h"
#include "Effects/VoicePreset.h"
#include "Effects/VoiceProcessor.h"
#include "Playback/ClipPlayer.h"
#include "Settings/AppSettings.h"
#include "Projects/Recovery.h"

namespace amm
{
/** Audio Editor: open a WAV (or drop one on the page), select with the mouse, then cut, trim, silence, fade, change the
    volume, normalise, reverse, insert silence, copy/paste, or run a voice effect on just the selection. Every step can be
    undone. The opened file is never changed: Save writes a new file. Edits that apply "to the selection" apply to the whole
    clip when nothing is selected, except delete, cut, trim and silence, which need a selection. */
class AudioEditorPage : public juce::Component,
                        public juce::FileDragAndDropTarget,
                        private juce::Timer,
                        private juce::ScrollBar::Listener
{
public:
    enum class Severity { info, good, warning, problem };

    AudioEditorPage (AudioDeviceService&, AppSettings&);
    ~AudioEditorPage() override;

    // ---- opening
    juce::String openFile (const juce::File&);          // returns an error message, or empty
    void openClip (juce::AudioBuffer<float> mono, double sampleRate, const juce::String& name);
    juce::Array<juce::File> recentRecordings() const;   // newest first

    // ---- crash recovery
    /** While there are unsaved edits a recovery copy is written (in the background) to this store every few seconds.
        A save, or opening another file, clears it. The store must outlive the page. */
    void setRecoveryStore (RecoveryStore*);
    /** Opens a recovered session. It counts as unsaved work until it is saved. */
    void openRecovered (juce::AudioBuffer<float> mono, double sampleRate, const juce::String& name);
    bool hasUnsavedWork() const noexcept { return edit.hasClip() && (edit.isModified() || recoveredUnsaved); }
    void setAutosaveInterval (int milliseconds) { autosaveMs = juce::jmax (0, milliseconds); }
    int autosaveInterval() const noexcept { return autosaveMs; }
    /** Off: no recovery copies are written (an existing copy is left alone). */
    void setAutosaveEnabled (bool on) { autosaveOn = on; }
    bool autosaveEnabled() const noexcept { return autosaveOn; }
    bool isAutosaving() const noexcept;

    // ---- selection, cursor, view
    void setSelection (SampleRange);
    SampleRange selection() const { return waveform.selection(); }
    void selectAll();
    void setCursor (juce::int64 sample);
    juce::int64 cursor() const { return waveform.cursor(); }
    EditorWaveform& view() noexcept { return waveform; }

    // ---- edits (each returns an error message, or empty when it worked)
    juce::String deleteSelection();
    juce::String cutSelection();
    juce::String copySelection();
    juce::String pasteAtCursor();
    juce::String trimToSelection();
    juce::String silenceSelection();
    juce::String fadeIn (FadeShape = FadeShape::smooth);
    juce::String fadeOut (FadeShape = FadeShape::smooth);
    juce::String applyGain (float dB);
    juce::String normalise (float targetDb);
    juce::String reverseSelection();
    juce::String insertSilenceAtCursor (double seconds);
    bool undo();
    bool redo();
    /** Runs a preset on the selection (or whole clip) in the background. false when it could not start. */
    bool applyEffect (const juce::String& presetId, float intensity);
    void cancelEffect();
    bool isBusy() const noexcept { return effectWorker != nullptr; }

    // ---- saving
    juce::Result exportWav (const juce::File&);
    juce::Result exportSelection (const juce::File&);
    juce::Result saveToRecordings (juce::File* savedAs = nullptr);
    juce::Result splitAtCursor (std::vector<juce::File>* written = nullptr);   // two new files; the clip is not changed

    // ---- playback
    void play();
    void playSelection();
    void pause();
    void stop();

    // ---- state
    EditableClip& clip() noexcept { return edit; }
    bool hasClip() const noexcept { return edit.hasClip(); }
    bool hasClipboard() const noexcept { return clipboard.getNumSamples() > 0; }
    ClipPlayer& player() noexcept { return clipPlayer; }
    juce::String statusText() const { return status; }
    Severity statusSeverity() const noexcept { return statusLevel; }
    juce::String readoutText() const { return cursorLabel.getText(); }
    juce::String peakText() const { return peakLabel.getText(); }
    juce::String fileLabelText() const { return fileLabel.getText(); }
    bool isButtonEnabled (const juce::String& name) const;
    void zoomIn() { waveform.zoom (2.0); }
    void zoomOut() { waveform.zoom (0.5); }

    void paint (juce::Graphics&) override;
    void resized() override;
    void visibilityChanged() override;
    bool keyPressed (const juce::KeyPress&) override;
    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int, int) override;

private:
    struct Canvas;
    class EffectWorker;
    class AutosaveWorker;
    void autosaveTick();
    void timerCallback() override;
    void scrollBarMoved (juce::ScrollBar*, double) override;
    void layoutCanvas();
    void refreshControls();
    void refreshClip (bool keepView);
    void updateScrollBar();
    void setStatus (const juce::String&, Severity);
    juce::String finishEdit (const juce::Result&, const juce::String& okMessage);
    SampleRange rangeOrAll() const;
    SampleRange selectionOrNone() const { return waveform.selection(); }
    void requestOpen();
    void chooseExport (bool selectionOnly);
    void effectFinished (ProcessedAudio, SampleRange, juce::String presetName, bool cancelled);
    static juce::String formatTime (double seconds);
    juce::String baseName() const;

    AudioDeviceService& audio;
    AppSettings& settings;
    EditableClip edit;
    ClipPlayer clipPlayer;
    juce::AudioBuffer<float> clipboard;
    double clipboardRate = 44100.0;
    juce::String status;
    Severity statusLevel = Severity::info;
    double stopAtSeconds = -1.0;
    bool wasPlaying = false;
    std::unique_ptr<EffectWorker> effectWorker;
    RecoveryStore* recovery = nullptr;
    std::unique_ptr<AutosaveWorker> autosaver;
    std::shared_ptr<const juce::AudioBuffer<float>> lastAutosaved;
    juce::uint32 lastAutosaveTime = 0;
    int autosaveMs = 10000;
    bool autosaveOn = true;
    bool recoveredUnsaved = false;
    bool autosavePausedNotified = false;
    bool autosaveFailedNotified = false;
    bool recoveryOwned = false;          // a recovery copy exists that this page must clear once the work is saved
    std::atomic<bool> effectCancel { false };
    double effectProgress = 0.0;

    std::unique_ptr<Canvas> canvas;
    juce::Viewport viewport;
    EditorWaveform waveform;
    juce::ScrollBar scrollBar { false };
    juce::Label fileLabel, cursorLabel, peakLabel, statusLabel, gainLabel, normLabel, silenceLabel, effectLabel, intensityLabel, saveLabel, hint, shapeLabel;
    juce::TextButton openButton { "Open audio..." }, zoomInButton { "Zoom in" }, zoomOutButton { "Zoom out" }, fitButton { "Fit all" }, zoomSelButton { "Zoom to selection" },
                     playButton { "Play" }, playSelButton { "Play selection" }, stopButton { "Stop" },
                     undoButton { "Undo" }, redoButton { "Redo" }, cutButton { "Cut" }, copyButton { "Copy" }, pasteButton { "Paste" },
                     deleteButton { "Delete" }, trimButton { "Trim to selection" }, silenceButton { "Silence" }, reverseButton { "Reverse" },
                     fadeInButton { "Fade in" }, fadeOutButton { "Fade out" }, gainButton { "Apply gain" }, normButton { "Normalise" },
                     insertButton { "Insert silence" }, effectButton { "Apply effect" }, effectCancelButton { "Cancel" },
                     saveButton { "Save to Recordings" }, exportButton { "Export WAV..." }, exportSelButton { "Export selection..." },
                     splitButton { "Split at cursor" }, folderButton { "Open recordings folder" };
    juce::ComboBox recentBox, shapeBox, presetBox;
    juce::Slider gainSlider, normSlider, silenceSlider, intensitySlider;
    juce::ProgressBar progressBar { effectProgress };
    std::unique_ptr<juce::FileChooser> chooser;

    struct Card { juce::Rectangle<int> bounds; juce::String step, title; };
    std::vector<Card> cards;
    juce::Rectangle<int> headerBounds;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AudioEditorPage)
};
}
