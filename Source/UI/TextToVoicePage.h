#pragma once
#include <map>
#include "Theme.h"
#include "WaveformView.h"
#include "Audio/AudioDeviceService.h"
#include "Audio/ClipIO.h"
#include "Playback/ClipPlayer.h"
#include "Settings/AppSettings.h"
#include "Speech/SpeechRenderer.h"

namespace amm
{
/** Text to Voice: type or paste a script, choose an offline voice, speed, pitch, volume and pauses, hear one sentence
    or the whole script, and save the narration as WAV. Speech comes from a SpeechEngine (Piper voices); the page itself
    never fakes audio: with no engine installed every speaking control is disabled and says why. */
class TextToVoicePage : public juce::Component, private juce::Timer
{
public:
    enum class Severity { info, good, warning, problem };

    TextToVoicePage (AudioDeviceService&, AppSettings&, const SpeechEngine&);
    ~TextToVoicePage() override;

    // ---- actions
    void setScript (const juce::String&);
    juce::String script() const { return editor.getText(); }
    void setVoice (const juce::String& voiceId);
    void setVoiceStyle (int style);                         // 0 default, 1 male-sounding, 2 female-sounding
    void setSpeed (float wpm);
    void setPitch (float pitch);
    void setVolume (float percent);
    void setPauses (float sentenceSeconds, float paragraphSeconds);
    void setParagraphVoice (int paragraph, const juce::String& voiceId);   // empty id: back to the default voice
    void resetSettings();
    bool generate();                                        // whole script; false if it could not start
    bool previewSentence (int caretPosition = -1);          // the sentence at the caret (default: the editor's caret)
    void cancel();
    juce::Result exportWav (const juce::File&);
    juce::Result saveToRecordings (juce::File* savedAs = nullptr);

    // ---- state
    bool isBusy() const noexcept { return worker != nullptr; }
    bool hasResult() const noexcept { return result != nullptr; }
    std::shared_ptr<const juce::AudioBuffer<float>> resultAudio() const { return result; }
    double resultRate() const noexcept { return resultSampleRate; }
    bool resultIsCurrent() const noexcept { return resultStamp == settingsStamp; }   // false once script/voice/settings changed after generating
    const Script& parsedScript() const noexcept { return parsed; }
    juce::String statusText() const { return status; }
    Severity statusSeverity() const noexcept { return statusLevel; }
    juce::String countsText() const { return counts.getText(); }
    juce::String effectiveVoice() const;
    const SpeechSettings& speech() const noexcept { return speechSettings; }
    const PauseSettings& pauses() const noexcept { return pauseSettings; }
    ClipPlayer& player() noexcept { return clipPlayer; }
    bool isButtonEnabled (const juce::String& name) const;  // "generate", "preview", "cancel", "play", "stop", "save", "export"
    int caretParagraph() const;
    juce::String paragraphVoice (int paragraph) const;
    juce::TextEditor& scriptEditor() noexcept { return editor; }
    int numRenderedSentences() const noexcept { return lastSynthesised + lastReused; }
    int lastSynthesisedCount() const noexcept { return lastSynthesised; }
    int lastReusedCount() const noexcept { return lastReused; }

    void paint (juce::Graphics&) override;
    void resized() override;
    void visibilityChanged() override;

private:
    struct Canvas;
    class Worker;
    void timerCallback() override;
    void layoutCanvas();
    void refreshControls();
    void scriptEdited();
    void setStatus (const juce::String&, Severity);
    void startJob (RenderJob, bool isPreview);
    void jobFinished (RenderResult, bool isPreview, juce::int64 stamp);
    void setPlayable (std::shared_ptr<const juce::AudioBuffer<float>>, double rate);
    RenderJob makeJob (const Script&) const;
    void touched() { ++settingsStamp; refreshControls(); }
    static juce::String formatTime (double);

    AudioDeviceService& audio;
    AppSettings& settings;
    const SpeechEngine& engine;
    SpeechRenderer renderer;
    ClipPlayer clipPlayer;

    Script parsed;
    juce::String voiceId;
    int style = 0;
    SpeechSettings speechSettings;
    PauseSettings pauseSettings;
    std::map<int, juce::String> paragraphVoices;

    std::unique_ptr<Worker> worker;
    std::atomic<bool> cancelFlag { false };
    std::shared_ptr<const juce::AudioBuffer<float>> result;     // the generated narration
    double resultSampleRate = 0.0;
    juce::int64 settingsStamp = 0, resultStamp = -1;
    int lastSynthesised = 0, lastReused = 0;
    bool showingPreview = false;
    float progressValue = 0.0f;
    double progressBar = 0.0;
    int lastCaretParagraph = -2;

    juce::String status;
    Severity statusLevel = Severity::info;
    std::vector<SpeechVoice> voiceList;

    std::unique_ptr<Canvas> canvas;
    juce::Viewport viewport;
    juce::TextEditor editor;
    juce::Label counts, engineLabel, voiceLabel, styleLabel, paragraphLabel, speedLabel, pitchLabel, volumeLabel, sentencePauseLabel, paragraphPauseLabel,
                statusLabel, timeLabel, exportLabel, mp3Note;
    juce::ComboBox voiceBox, styleBox, paragraphVoiceBox;
    juce::Slider speedSlider, pitchSlider, volumeSlider, sentencePauseSlider, paragraphPauseSlider;
    juce::TextButton generateButton { "Generate narration" }, previewButton { "Speak this sentence" }, cancelButton { "Cancel" },
                     playButton { "Play" }, stopButton { "Stop" }, saveButton { "Save to Recordings" }, exportButton { "Export WAV..." },
                     folderButton { "Open recordings folder" }, resetButton { "Reset voice settings" }, clearButton { "Clear script" };
    juce::ProgressBar progressBar_ { progressBar };
    WaveformView waveform;
    std::unique_ptr<juce::FileChooser> chooser;

    struct Card { juce::Rectangle<int> bounds; juce::String step, title; };
    std::vector<Card> cards;
    juce::Rectangle<int> headerBounds;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TextToVoicePage)
};
}
