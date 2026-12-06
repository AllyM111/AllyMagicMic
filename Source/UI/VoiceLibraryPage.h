#pragma once
#include "Theme.h"
#include <functional>
#include <optional>
#include "Audio/AudioDeviceService.h"
#include "Audio/ClipIO.h"
#include "Effects/VoiceProcessor.h"
#include "Library/PresetStore.h"
#include "Playback/ClipPlayer.h"
#include "Settings/AppSettings.h"
#include "Speech/SpeechEngine.h"

namespace amm
{
/** Voice Library: every built-in voice preset and every voice you saved, with search, favourites, a short audible preview,
    and one-click hand-off to the Voice Changer or the Live Microphone. Built-in voices are read-only (duplicate one to edit
    it). Your voices are stored in the application database and can be backed up to, and restored from, a JSON file. */
class VoiceLibraryPage : public juce::Component,
                         private juce::Timer
{
public:
    enum class Filter { all, favourites, mine };
    enum class Severity { info, good, warning, problem };

    VoiceLibraryPage (AudioDeviceService&, AppSettings&, PresetStore&, const SpeechEngine&);
    ~VoiceLibraryPage() override;

    // ---- what the owner connects
    std::function<void (const EffectsSettings&, const juce::String& name)> onUseInVoiceChanger, onUseInLiveMicrophone;
    /** The chain currently set up in the Voice Changer (for "Save current chain"). */
    std::function<EffectsSettings()> currentChain;

    // ---- actions (what the buttons call)
    void refresh();
    void setSearch (const juce::String&);
    void setFilter (Filter);
    void select (const juce::String& id);
    juce::String toggleFavourite (const juce::String& id);          // returns an error message, or empty
    juce::String saveCurrentChainAs (const juce::String& name);
    juce::String renameSelected (const juce::String& name);
    juce::String describeSelected (const juce::String& description);
    juce::String duplicateSelected();
    juce::String deleteSelected();
    juce::String exportBackup (const juce::File&);
    juce::String importBackup (const juce::File&);
    juce::String useInVoiceChanger();
    juce::String useInLiveMicrophone();
    /** Starts the preview: a short sentence spoken by the offline voice (or the chosen audio file), processed with this voice. */
    juce::String preview();
    void stopPreview();
    juce::String setPreviewFile (const juce::File&);                 // empty file: back to the spoken sentence
    bool isPreviewing() const noexcept { return worker != nullptr || clipPlayer.isPlaying(); }

    // ---- state
    juce::StringArray visibleIds() const;
    juce::String selectedId() const { return selectedEntry ? selectedEntry->id : juce::String(); }
    std::optional<PresetEntry> selected() const { return selectedEntry; }
    int totalCount() const noexcept { return (int) entries.size(); }
    /** Shows a message from the owner (for example, that the database could not be opened). */
    void notify (const juce::String& message, bool isProblem) { setStatus (message, isProblem ? Severity::problem : Severity::info); }
    juce::String statusText() const { return status; }
    Severity statusSeverity() const noexcept { return statusLevel; }
    juce::String previewSourceText() const { return previewSource.getText(); }
    juce::String detailText() const { return detailEffects.getText(); }
    bool isButtonEnabled (const juce::String& name) const;
    ClipPlayer& player() noexcept { return clipPlayer; }
    bool lastPreviewWasSilent() const noexcept { return previewSilent; }
    float lastPreviewPeak() const noexcept { return previewPeak; }

    void paint (juce::Graphics&) override;
    void resized() override;
    void visibilityChanged() override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    class Worker;
    class Model;
    void timerCallback() override;
    void applyFilter();
    void showSelected();
    void refreshControls();
    void setStatus (const juce::String&, Severity);
    void previewFinished (juce::uint32 job, ProcessedAudio, juce::String error, std::shared_ptr<const juce::AudioBuffer<float>> source, double rate);
    juce::String finish (const juce::Result&, const juce::String& okMessage);

    AudioDeviceService& audio;
    AppSettings& settings;
    PresetStore& store;
    const SpeechEngine& engine;
    ClipPlayer clipPlayer;

    std::vector<PresetEntry> entries, visible;
    std::optional<PresetEntry> selectedEntry;
    Filter filter = Filter::all;
    juce::String searchText;

    std::shared_ptr<const juce::AudioBuffer<float>> previewClip;   // cached source for the preview
    double previewRate = 44100.0;
    juce::File previewFile;
    std::unique_ptr<Worker> worker;
    juce::uint32 jobId = 0;
    bool previewSilent = false;
    float previewPeak = 0.0f;
    juce::String status;
    Severity statusLevel = Severity::info;

    std::unique_ptr<Model> model;
    juce::ListBox list;
    juce::TextEditor searchBox;
    juce::TextButton allButton { "All" }, favButton { "Favourites" }, mineButton { "My voices" };
    juce::Label nameLabel, kindLabel, detailDescription, detailEffects, previewSource, statusLabel, countLabel;
    juce::TextButton favouriteButton { "Favourite" }, previewButton { "Preview" }, useChangerButton { "Use in Voice Changer" },
                     useLiveButton { "Use in Live Microphone" }, duplicateButton { "Duplicate" }, renameButton { "Rename..." },
                     describeButton { "Description..." }, deleteButton { "Delete" }, saveChainButton { "Save Voice Changer chain..." },
                     exportButton { "Back up my voices..." }, importButton { "Restore from backup..." }, chooseSourceButton { "Preview with a file..." };
    std::unique_ptr<juce::FileChooser> chooser;

    juce::Rectangle<int> headerBounds, detailCard, listCard;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VoiceLibraryPage)
};
}
