#include "VoiceLibraryPage.h"
#include "Dialogs.h"

namespace amm
{
using namespace theme;

namespace
{
constexpr double maxPreviewSourceSeconds = 20.0;
const char* const kSentence = "Hello. This is how my voice sounds.";
}

// ---------------------------------------------------------------------------------------------------------------
class VoiceLibraryPage::Worker : public juce::Thread
{
public:
    Worker (const SpeechEngine& e, EffectsSettings f, std::shared_ptr<const juce::AudioBuffer<float>> src, double sr,
            std::function<void (ProcessedAudio, juce::String, std::shared_ptr<const juce::AudioBuffer<float>>, double)> done)
        : juce::Thread ("Voice preview"), engine (e), fx (std::move (f)), source (std::move (src)), rate (sr), onDone (std::move (done)) {}

    void run() override
    {
        juce::String errorMessage;
        if (source == nullptr)
        {
            juce::String voice;
            for (const auto& v : engine.voices())
                if (v.language.startsWithIgnoreCase ("en")) { voice = v.id; break; }
            if (voice.isEmpty() && ! engine.voices().empty())
                voice = engine.voices().front().id;
            auto r = engine.synthesize (kSentence, voice, SpeechSettings(), cancel);
            if (! r.ok())
                errorMessage = r.cancelled ? juce::String() : (r.error.isNotEmpty() ? r.error : juce::String ("The offline voice produced no sound."));
            else
            {
                source = std::make_shared<const juce::AudioBuffer<float>> (std::move (r.audio));
                rate = r.sampleRate;
            }
        }
        ProcessedAudio out;
        if (errorMessage.isEmpty() && source != nullptr && ! cancel.load())
            out = VoiceProcessor::process (*source, rate, fx, &cancel);
        onDone (std::move (out), errorMessage, source, rate);
    }

    std::atomic<bool> cancel { false };

private:
    const SpeechEngine& engine;
    EffectsSettings fx;
    std::shared_ptr<const juce::AudioBuffer<float>> source;
    double rate;
    std::function<void (ProcessedAudio, juce::String, std::shared_ptr<const juce::AudioBuffer<float>>, double)> onDone;
};

// ---------------------------------------------------------------------------------------------------------------
class VoiceLibraryPage::Model : public juce::ListBoxModel
{
public:
    explicit Model (VoiceLibraryPage& o) : owner (o) {}
    int getNumRows() override { return (int) owner.visible.size(); }

    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected) override
    {
        if (row < 0 || row >= (int) owner.visible.size())
            return;
        const auto& e = owner.visible[(size_t) row];
        if (selected)
        {
            g.setColour (accent.withAlpha (0.28f));
            g.fillRoundedRectangle (4.0f, 2.0f, (float) w - 8.0f, (float) h - 4.0f, 8.0f);
        }
        g.setColour (e.favourite ? accentSoft : inkDim.withAlpha (0.5f));
        g.setFont (font (20.0f));
        g.drawText (e.favourite ? juce::String::fromUTF8 ("\xe2\x98\x85") : juce::String::fromUTF8 ("\xe2\x98\x86"), 8, 0, 34, h, juce::Justification::centred);
        g.setColour (ink);
        g.setFont (font (15.0f, true));
        g.drawText (e.name, 46, 4, w - 56, h / 2 - 2, juce::Justification::bottomLeft, true);
        g.setColour (inkDim);
        g.setFont (font (12.5f));
        g.drawText ((e.builtIn ? "Built-in " : "Yours ") + dot + " " + e.fx.summary(), 46, h / 2 + 1, w - 56, h / 2 - 4, juce::Justification::topLeft, true);
    }

    void listBoxItemClicked (int row, const juce::MouseEvent& e) override
    {
        if (row < 0 || row >= (int) owner.visible.size())
            return;
        if (e.x < 44)
            owner.toggleFavourite (owner.visible[(size_t) row].id);
    }

    void selectedRowsChanged (int row) override
    {
        if (row >= 0 && row < (int) owner.visible.size() && owner.selectedId() != owner.visible[(size_t) row].id)
            owner.select (owner.visible[(size_t) row].id);
    }

    juce::String getNameForRow (int row) override
    {
        return row >= 0 && row < (int) owner.visible.size() ? owner.visible[(size_t) row].name : juce::String();
    }

    VoiceLibraryPage& owner;
};

// ---------------------------------------------------------------------------------------------------------------
VoiceLibraryPage::VoiceLibraryPage (AudioDeviceService& a, AppSettings& s, PresetStore& p, const SpeechEngine& speech)
    : audio (a), settings (s), store (p), engine (speech)
{
    setTitle ("Voice Library");
    setWantsKeyboardFocus (true);
    clipPlayer.attach (audio.manager());

    model = std::make_unique<Model> (*this);
    list.setModel (model.get());
    list.setRowHeight (52);
    list.setColour (juce::ListBox::backgroundColourId, charcoal);
    list.setColour (juce::ListBox::outlineColourId, border);
    list.setOutlineThickness (1);
    list.setTitle ("Voices");
    addAndMakeVisible (list);

    searchBox.setTextToShowWhenEmpty ("Search voices...", inkDim);
    searchBox.setTitle ("Search voices");
    searchBox.setColour (juce::TextEditor::backgroundColourId, charcoal);
    searchBox.setColour (juce::TextEditor::textColourId, ink);
    searchBox.setColour (juce::TextEditor::outlineColourId, border);
    searchBox.setFont (font (15.0f));
    searchBox.onTextChange = [this] { setSearch (searchBox.getText()); };
    addAndMakeVisible (searchBox);

    auto label = [this] (juce::Label& l, float size, bool bold, juce::Colour c)
    {
        l.setFont (font (size, bold));
        l.setColour (juce::Label::textColourId, c);
        l.setMinimumHorizontalScale (1.0f);
        l.setInterceptsMouseClicks (false, false);
        addAndMakeVisible (l);
    };
    label (nameLabel, 22.0f, true, ink);
    label (kindLabel, 13.0f, false, accentSoft);
    label (detailDescription, 14.0f, false, ink);
    label (detailEffects, 13.0f, false, inkDim);
    label (previewSource, 12.5f, false, inkDim);
    label (statusLabel, 13.5f, false, inkDim);
    label (countLabel, 12.5f, false, inkDim);
    detailDescription.setJustificationType (juce::Justification::topLeft);
    detailEffects.setJustificationType (juce::Justification::topLeft);
    statusLabel.setJustificationType (juce::Justification::topLeft);

    auto button = [this] (juce::TextButton& b, const juce::String& tip, std::function<void()> fn)
    {
        addAndMakeVisible (b);
        b.setTooltip (tip);
        b.onClick = std::move (fn);
    };
    auto asToggle = [] (juce::TextButton& b) { b.setClickingTogglesState (false); };
    button (allButton, "Show every voice", [this] { setFilter (Filter::all); });
    button (favButton, "Show only the voices you starred", [this] { setFilter (Filter::favourites); });
    button (mineButton, "Show only the voices you saved", [this] { setFilter (Filter::mine); });
    asToggle (allButton); asToggle (favButton); asToggle (mineButton);

    button (favouriteButton, "Star or unstar this voice", [this] { toggleFavourite (selectedId()); });
    button (previewButton, "Hear this voice", [this]
    {
        if (isPreviewing()) stopPreview(); else if (auto e = preview(); e.isNotEmpty()) setStatus (e, Severity::problem);
    });
    previewButton.setColour (juce::TextButton::buttonColourId, accent);
    button (useChangerButton, "Open the Voice Changer with this voice's effects", [this] { if (auto e = useInVoiceChanger(); e.isNotEmpty()) setStatus (e, Severity::problem); });
    button (useLiveButton, "Open the Live Microphone with this voice's effects", [this] { if (auto e = useInLiveMicrophone(); e.isNotEmpty()) setStatus (e, Severity::problem); });
    button (duplicateButton, "Make an editable copy of this voice", [this] { if (auto e = duplicateSelected(); e.isNotEmpty()) setStatus (e, Severity::problem); });
    button (renameButton, "Rename this voice", [this]
    {
        if (! selectedEntry) return;
        dialogs::askText (this, "Rename voice", "New name:", selectedEntry->name,
                          [safe = juce::Component::SafePointer<VoiceLibraryPage> (this)] (juce::String t)
                          { if (safe != nullptr) if (auto e = safe->renameSelected (t); e.isNotEmpty()) safe->setStatus (e, Severity::problem); });
    });
    button (describeButton, "Change the note shown under this voice", [this]
    {
        if (! selectedEntry) return;
        dialogs::askText (this, "Edit description", "A short note about this voice:", selectedEntry->description,
                          [safe = juce::Component::SafePointer<VoiceLibraryPage> (this)] (juce::String t)
                          { if (safe != nullptr) if (auto e = safe->describeSelected (t); e.isNotEmpty()) safe->setStatus (e, Severity::problem); }, true);
    });
    button (deleteButton, "Delete this voice", [this]
    {
        if (! selectedEntry) return;
        dialogs::confirm (this, "Delete voice", "Delete \"" + selectedEntry->name + "\"? This cannot be undone. A backup file can bring it back.", "Delete",
                          [safe = juce::Component::SafePointer<VoiceLibraryPage> (this)]
                          { if (safe != nullptr) if (auto e = safe->deleteSelected(); e.isNotEmpty()) safe->setStatus (e, Severity::problem); });
    });
    button (saveChainButton, "Save the effects chain that is set up in the Voice Changer as a new voice", [this]
    {
        dialogs::askText (this, "Save voice", "Name for the new voice:", "My voice",
                          [safe = juce::Component::SafePointer<VoiceLibraryPage> (this)] (juce::String t)
                          { if (safe != nullptr) if (auto e = safe->saveCurrentChainAs (t); e.isNotEmpty()) safe->setStatus (e, Severity::problem); });
    });
    button (exportButton, "Write all your saved voices to a backup file", [this]
    {
        chooser = std::make_unique<juce::FileChooser> ("Back up voices", juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Ally Magic Mic voices.json"), "*.json");
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                              [safe = juce::Component::SafePointer<VoiceLibraryPage> (this)] (const juce::FileChooser& fc)
                              { if (safe != nullptr && ! fc.getResults().isEmpty()) if (auto e = safe->exportBackup (fc.getResult()); e.isNotEmpty()) safe->setStatus (e, Severity::problem); });
    });
    button (importButton, "Add the voices from a backup file. Nothing you have is replaced.", [this]
    {
        chooser = std::make_unique<juce::FileChooser> ("Restore voices", juce::File::getSpecialLocation (juce::File::userDocumentsDirectory), "*.json");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [safe = juce::Component::SafePointer<VoiceLibraryPage> (this)] (const juce::FileChooser& fc)
                              { if (safe != nullptr && ! fc.getResults().isEmpty()) if (auto e = safe->importBackup (fc.getResult()); e.isNotEmpty()) safe->setStatus (e, Severity::problem); });
    });
    button (chooseSourceButton, "Use the first seconds of an audio file for previews instead of the spoken sentence", [this]
    {
        chooser = std::make_unique<juce::FileChooser> ("Preview audio", settings.recordingsDirectory(), "*.wav;*.aif;*.aiff;*.flac;*.ogg");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [safe = juce::Component::SafePointer<VoiceLibraryPage> (this)] (const juce::FileChooser& fc)
                              { if (safe != nullptr && ! fc.getResults().isEmpty()) if (auto e = safe->setPreviewFile (fc.getResult()); e.isNotEmpty()) safe->setStatus (e, Severity::problem); });
    });

    refresh();
    setPreviewFile ({});
    setStatus ("Pick a voice to see what it does, hear it, or send it to a studio.", Severity::info);
    startTimerHz (10);
}

VoiceLibraryPage::~VoiceLibraryPage()
{
    stopTimer();
    list.setModel (nullptr);
    if (worker != nullptr)
    {
        worker->cancel = true;
        worker->stopThread (15000);
        worker.reset();
    }
    clipPlayer.detach();
}

// ---------------------------------------------------------------------------------------------------------------
void VoiceLibraryPage::refresh()
{
    entries = store.all();
    applyFilter();
}

void VoiceLibraryPage::applyFilter()
{
    const auto previousId = selectedId();
    visible.clear();
    for (const auto& e : entries)
    {
        if (filter == Filter::favourites && ! e.favourite) continue;
        if (filter == Filter::mine && e.builtIn) continue;
        if (searchText.isNotEmpty()
            && ! (e.name.containsIgnoreCase (searchText) || e.description.containsIgnoreCase (searchText) || e.fx.summary().containsIgnoreCase (searchText)))
            continue;
        visible.push_back (e);
    }
    list.updateContent();
    countLabel.setText (juce::String ((int) visible.size()) + " of " + juce::String ((int) entries.size()) + " voices", juce::dontSendNotification);
    allButton.setToggleState (filter == Filter::all, juce::dontSendNotification);
    favButton.setToggleState (filter == Filter::favourites, juce::dontSendNotification);
    mineButton.setToggleState (filter == Filter::mine, juce::dontSendNotification);
    for (auto* b : { &allButton, &favButton, &mineButton })
        b->setColour (juce::TextButton::buttonColourId, b->getToggleState() ? accent : panelRaised);

    // keep the selection when it is still listed
    int row = -1;
    for (int i = 0; i < (int) visible.size(); ++i)
        if (visible[(size_t) i].id == previousId) row = i;
    list.selectRow (row, false, false);
    list.repaint();
    showSelected();
}

void VoiceLibraryPage::setSearch (const juce::String& t)
{
    const auto trimmed = t.trim();
    if (searchBox.getText() != t)
        searchBox.setText (t, juce::dontSendNotification);
    if (trimmed == searchText)
        return;
    searchText = trimmed;
    applyFilter();
}

void VoiceLibraryPage::setFilter (Filter f)
{
    filter = f;
    applyFilter();
}

void VoiceLibraryPage::select (const juce::String& id)
{
    selectedEntry.reset();
    for (const auto& e : entries)
        if (e.id == id) selectedEntry = e;
    int row = -1;
    for (int i = 0; i < (int) visible.size(); ++i)
        if (visible[(size_t) i].id == id) row = i;
    list.selectRow (row, false, false);
    showSelected();
}

juce::StringArray VoiceLibraryPage::visibleIds() const
{
    juce::StringArray ids;
    for (const auto& e : visible) ids.add (e.id);
    return ids;
}

void VoiceLibraryPage::showSelected()
{
    // re-read the selected entry so the detail panel never shows stale data
    if (selectedEntry)
    {
        const auto id = selectedEntry->id;
        selectedEntry.reset();
        for (const auto& e : entries)
            if (e.id == id) selectedEntry = e;
    }
    if (selectedEntry)
    {
        nameLabel.setText (selectedEntry->name, juce::dontSendNotification);
        kindLabel.setText ((selectedEntry->builtIn ? "Built-in voice (read-only; duplicate it to change it)" : "Your voice")
                               + juce::String (selectedEntry->favourite ? "  " + dot + "  Favourite" : ""), juce::dontSendNotification);
        detailDescription.setText (selectedEntry->description.isEmpty() ? "No description." : selectedEntry->description, juce::dontSendNotification);
        detailEffects.setText ("Effects, in processing order: " + selectedEntry->fx.summary() + ".", juce::dontSendNotification);
    }
    else
    {
        nameLabel.setText ("No voice selected", juce::dontSendNotification);
        kindLabel.setText ({}, juce::dontSendNotification);
        detailDescription.setText ({}, juce::dontSendNotification);
        detailEffects.setText ({}, juce::dontSendNotification);
    }
    refreshControls();
}

bool VoiceLibraryPage::isButtonEnabled (const juce::String& name) const
{
    const bool has = selectedEntry.has_value();
    const bool mine = has && ! selectedEntry->builtIn;
    if (name == "favourite" || name == "useChanger" || name == "useLive" || name == "duplicate") return has;
    if (name == "rename" || name == "describe" || name == "delete") return mine;
    if (name == "preview") return isPreviewing() || (has && (previewClip != nullptr || engine.isAvailable()));
    if (name == "saveChain") return static_cast<bool> (currentChain);
    if (name == "export") return store.userPresetCount() > 0;
    if (name == "import" || name == "chooseSource") return true;
    return false;
}

void VoiceLibraryPage::refreshControls()
{
    auto set = [this] (juce::TextButton& b, const char* key, const juce::String& why)
    {
        const bool on = isButtonEnabled (key);
        b.setEnabled (on);
        if (! on && why.isNotEmpty()) b.setTooltip (why);
    };
    set (favouriteButton, "favourite", "Select a voice first.");
    favouriteButton.setButtonText (selectedEntry && selectedEntry->favourite ? "Remove from favourites" : "Add to favourites");
    set (previewButton, "preview", selectedEntry ? engine.isAvailable() ? juce::String ("Preview is not available right now.") : juce::String ("No offline voice could be loaded, so previews need an audio file: choose one below. The Text to Voice page says what is missing.") : "Select a voice first.");
    previewButton.setButtonText (isPreviewing() ? "Stop preview" : "Preview");
    set (useChangerButton, "useChanger", "Select a voice first.");
    set (useLiveButton, "useLive", "Select a voice first.");
    set (duplicateButton, "duplicate", "Select a voice first.");
    set (renameButton, "rename", "Built-in voices cannot be renamed. Duplicate it first.");
    set (describeButton, "describe", "Built-in voices cannot be changed. Duplicate it first.");
    set (deleteButton, "delete", "Built-in voices cannot be deleted.");
    set (saveChainButton, "saveChain", "Open the Voice Changer first.");
    set (exportButton, "export", "You have not saved any voices of your own yet.");
}

void VoiceLibraryPage::setStatus (const juce::String& t, Severity s)
{
    status = t;
    statusLevel = s;
    statusLabel.setText (t, juce::dontSendNotification);
    statusLabel.setColour (juce::Label::textColourId, s == Severity::good ? ok : s == Severity::warning ? warn : s == Severity::problem ? error : inkDim);
}

juce::String VoiceLibraryPage::finish (const juce::Result& r, const juce::String& okMessage)
{
    if (r.failed())
    {
        setStatus (r.getErrorMessage(), Severity::problem);
        return r.getErrorMessage();
    }
    setStatus (okMessage, Severity::good);
    return {};
}

// ---------------------------------------------------------------------------------------------------------------
juce::String VoiceLibraryPage::toggleFavourite (const juce::String& id)
{
    const auto e = store.find (id);
    if (! e) return finish (juce::Result::fail ("That voice no longer exists."), {});
    const auto r = store.setFavourite (id, ! e->favourite);
    entries = store.all();
    applyFilter();
    return finish (r, e->favourite ? "Removed " + e->name + " from your favourites." : "Added " + e->name + " to your favourites.");
}

juce::String VoiceLibraryPage::saveCurrentChainAs (const juce::String& name)
{
    if (! currentChain) return finish (juce::Result::fail ("The Voice Changer is not available."), {});
    juce::String id;
    const auto r = store.create (name, {}, currentChain(), &id);
    entries = store.all();
    if (r.wasOk())
    {
        if (filter == Filter::favourites) filter = Filter::all;
        searchText.clear();
        searchBox.setText ({}, juce::dontSendNotification);
        applyFilter();
        select (id);
    }
    return finish (r, "Saved the voice \"" + name.trim() + "\".");
}

juce::String VoiceLibraryPage::renameSelected (const juce::String& name)
{
    if (! selectedEntry) return finish (juce::Result::fail ("Select a voice first."), {});
    const auto id = selectedEntry->id;
    const auto r = store.rename (id, name);
    entries = store.all();
    applyFilter();
    return finish (r, "Renamed to \"" + name.trim() + "\".");
}

juce::String VoiceLibraryPage::describeSelected (const juce::String& d)
{
    if (! selectedEntry) return finish (juce::Result::fail ("Select a voice first."), {});
    const auto r = store.setDescription (selectedEntry->id, d);
    entries = store.all();
    applyFilter();
    return finish (r, "Description saved.");
}

juce::String VoiceLibraryPage::duplicateSelected()
{
    if (! selectedEntry) return finish (juce::Result::fail ("Select a voice first."), {});
    juce::String id;
    const auto r = store.duplicate (selectedEntry->id, &id);
    entries = store.all();
    if (r.wasOk())
    {
        if (filter == Filter::favourites) filter = Filter::all;
        searchText.clear();
        searchBox.setText ({}, juce::dontSendNotification);
        applyFilter();
        select (id);
    }
    return finish (r, "Made a copy. You can rename and change it.");
}

juce::String VoiceLibraryPage::deleteSelected()
{
    if (! selectedEntry) return finish (juce::Result::fail ("Select a voice first."), {});
    const auto name = selectedEntry->name;
    const auto r = store.remove (selectedEntry->id);
    if (r.wasOk()) selectedEntry.reset();
    entries = store.all();
    applyFilter();
    return finish (r, "Deleted \"" + name + "\".");
}

juce::String VoiceLibraryPage::exportBackup (const juce::File& f)
{
    const auto n = store.userPresetCount();
    if (n == 0) return finish (juce::Result::fail ("You have not saved any voices of your own yet, so there is nothing to back up."), {});
    return finish (store.exportToFile (f), "Backed up " + juce::String (n) + (n == 1 ? " voice to " : " voices to ") + f.getFullPathName());
}

juce::String VoiceLibraryPage::importBackup (const juce::File& f)
{
    int n = 0;
    const auto r = store.importFromFile (f, &n);
    entries = store.all();
    applyFilter();
    return finish (r, "Added " + juce::String (n) + (n == 1 ? " voice" : " voices") + " from the backup. Nothing was replaced.");
}

juce::String VoiceLibraryPage::useInVoiceChanger()
{
    if (! selectedEntry) return finish (juce::Result::fail ("Select a voice first."), {});
    if (! onUseInVoiceChanger) return finish (juce::Result::fail ("The Voice Changer is not available."), {});
    stopPreview();
    onUseInVoiceChanger (selectedEntry->fx, selectedEntry->name);
    return {};
}

juce::String VoiceLibraryPage::useInLiveMicrophone()
{
    if (! selectedEntry) return finish (juce::Result::fail ("Select a voice first."), {});
    if (! onUseInLiveMicrophone) return finish (juce::Result::fail ("The Live Microphone is not available."), {});
    stopPreview();
    onUseInLiveMicrophone (selectedEntry->fx, selectedEntry->name);
    return {};
}

// ---------------------------------------------------------------------------------------------------------------
juce::String VoiceLibraryPage::setPreviewFile (const juce::File& f)
{
    if (f == juce::File())
    {
        previewFile = juce::File();
        previewClip.reset();
        previewSource.setText (engine.isAvailable() ? "Preview sentence: spoken by " + engine.engineName() + "."
                                                     : "No offline voice is installed (" + engine.unavailableReason() + "). Choose an audio file to preview with.",
                               juce::dontSendNotification);
        refreshControls();
        return {};
    }
    auto r = clipio::load (f);
    if (! r.clip.has_value())
    {
        const auto msg = r.error.isNotEmpty() ? r.error : "That file could not be opened.";
        setStatus (msg, Severity::problem);
        return msg;
    }
    auto& buf = r.clip->audio;
    const int keep = (int) std::min<double> ((double) buf.getNumSamples(), maxPreviewSourceSeconds * r.clip->sampleRate);
    juce::AudioBuffer<float> head (1, keep);
    head.copyFrom (0, 0, buf, 0, 0, keep);
    previewClip = std::make_shared<const juce::AudioBuffer<float>> (std::move (head));
    previewRate = r.clip->sampleRate;
    previewFile = f;
    previewSource.setText ("Preview audio: " + f.getFileName() + (keep < buf.getNumSamples() ? " (first 20 seconds)" : ""), juce::dontSendNotification);
    refreshControls();
    return {};
}

juce::String VoiceLibraryPage::preview()
{
    if (! selectedEntry)
        return "Select a voice first.";
    if (previewClip == nullptr && ! engine.isAvailable())
        return "There is nothing to preview with: " + engine.unavailableReason() + ' ' + "You can choose an audio file to preview instead.";
    stopPreview();
    const auto id = ++jobId;
    previewSilent = false;
    worker = std::make_unique<Worker> (engine, selectedEntry->fx, previewClip, previewRate,
        [safe = juce::Component::SafePointer<VoiceLibraryPage> (this), id] (ProcessedAudio out, juce::String err, std::shared_ptr<const juce::AudioBuffer<float>> src, double rate)
        {
            juce::MessageManager::callAsync ([safe, id, o = std::move (out), err = std::move (err), src = std::move (src), rate]() mutable
            {
                if (safe != nullptr)
                    safe->previewFinished (id, std::move (o), std::move (err), std::move (src), rate);
            });
        });
    worker->startThread();
    setStatus ("Preparing the preview of " + selectedEntry->name + "...", Severity::info);
    refreshControls();
    return {};
}

void VoiceLibraryPage::previewFinished (juce::uint32 job, ProcessedAudio out, juce::String errorMessage, std::shared_ptr<const juce::AudioBuffer<float>> src, double rate)
{
    if (job != jobId)
        return;                     // a newer preview replaced this one
    if (worker != nullptr)
    {
        worker->stopThread (15000);
        worker.reset();
    }
    if (errorMessage.isNotEmpty())
    {
        setStatus ("The preview could not be made: " + errorMessage, Severity::problem);
        refreshControls();
        return;
    }
    if (out.cancelled || out.audio.getNumSamples() == 0)
    {
        refreshControls();
        return;
    }
    if (previewClip == nullptr && previewFile == juce::File() && src != nullptr)
    {
        previewClip = src;          // the spoken sentence is made once and kept
        previewRate = rate;
    }
    previewPeak = out.outputPeak;
    previewSilent = out.outputPeak < 1.0e-4f;
    clipPlayer.setClip (std::make_shared<const juce::AudioBuffer<float>> (std::move (out.audio)), rate);
    clipPlayer.setPosition (0.0);
    clipPlayer.play();
    setStatus (previewSilent ? "The preview is silent: this voice's settings remove all the sound."
                             : "Playing the preview of " + (selectedEntry ? selectedEntry->name : juce::String ("this voice")) + ".",
               previewSilent ? Severity::warning : Severity::good);
    refreshControls();
}

void VoiceLibraryPage::stopPreview()
{
    ++jobId;                         // anything still in flight is stale
    if (worker != nullptr)
    {
        worker->cancel = true;
        worker->stopThread (15000);
        worker.reset();
    }
    clipPlayer.stop();
    refreshControls();
}

void VoiceLibraryPage::timerCallback()
{
    if (clipPlayer.hasFinished() && clipPlayer.length() > 0.0 && ! clipPlayer.isPlaying())
    {
        clipPlayer.stop();
        refreshControls();
    }
    previewButton.setButtonText (isPreviewing() ? "Stop preview" : "Preview");
}

void VoiceLibraryPage::visibilityChanged()
{
    if (! isVisible())
        stopPreview();
}

bool VoiceLibraryPage::keyPressed (const juce::KeyPress& k)
{
    if (k == juce::KeyPress::spaceKey && ! searchBox.hasKeyboardFocus (true) && isButtonEnabled ("preview"))
    {
        previewButton.triggerClick();
        return true;
    }
    return false;
}

// ---------------------------------------------------------------------------------------------------------------
void VoiceLibraryPage::paint (juce::Graphics& g)
{
    g.fillAll (background);
    auto h = headerBounds;
    g.setColour (ink);
    g.setFont (font (26.0f, true));
    g.drawText (infoFor (Page::VoiceLibrary).title, h.removeFromTop (36), juce::Justification::centredLeft);
    g.setColour (inkDim);
    g.setFont (font (14.0f));
    g.drawText ("Every voice in one place: hear it, star it, and send it to a studio. Everything stays on this computer.", h.removeFromTop (24), juce::Justification::centredLeft, true);
    for (auto r : { listCard, detailCard })
    {
        g.setColour (panel);
        g.fillRoundedRectangle (r.toFloat(), cornerRadius);
        g.setColour (border);
        g.drawRoundedRectangle (r.toFloat().reduced (0.5f), cornerRadius, 1.0f);
    }
}

void VoiceLibraryPage::resized()
{
    auto r = getLocalBounds().reduced (28, 20);
    headerBounds = r.removeFromTop (64);
    r.removeFromTop (8);
    listCard = r.removeFromLeft (juce::jlimit (300, 460, r.getWidth() * 2 / 5));
    r.removeFromLeft (16);
    detailCard = r;

    auto l = listCard.reduced (14);
    searchBox.setBounds (l.removeFromTop (34));
    l.removeFromTop (8);
    auto filters = l.removeFromTop (30);
    const int fw = (filters.getWidth() - 12) / 3;
    allButton.setBounds (filters.removeFromLeft (fw)); filters.removeFromLeft (6);
    favButton.setBounds (filters.removeFromLeft (fw)); filters.removeFromLeft (6);
    mineButton.setBounds (filters);
    l.removeFromTop (8);
    countLabel.setBounds (l.removeFromBottom (22));
    list.setBounds (l);

    auto d = detailCard.reduced (22, 18);
    nameLabel.setBounds (d.removeFromTop (32));
    kindLabel.setBounds (d.removeFromTop (22));
    d.removeFromTop (8);
    detailDescription.setBounds (d.removeFromTop (juce::jmin (64, d.getHeight())));
    detailEffects.setBounds (d.removeFromTop (44));
    d.removeFromTop (6);

    auto row = [&d] (std::initializer_list<juce::Component*> items)
    {
        auto line = d.removeFromTop (36);
        const int n = (int) items.size();
        const int gap = 8;
        const int w = (line.getWidth() - gap * (n - 1)) / n;
        for (auto* c : items) { c->setBounds (line.removeFromLeft (w)); line.removeFromLeft (gap); }
        d.removeFromTop (8);
    };
    row ({ &previewButton, &favouriteButton });
    row ({ &useChangerButton, &useLiveButton });
    row ({ &duplicateButton, &renameButton, &describeButton, &deleteButton });
    d.removeFromTop (6);
    previewSource.setBounds (d.removeFromTop (22));
    row ({ &chooseSourceButton, &saveChainButton });
    row ({ &exportButton, &importButton });
    statusLabel.setBounds (d.removeFromTop (juce::jmax (40, d.getHeight())));
}
}


