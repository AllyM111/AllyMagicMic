#include "VoiceChangerPage.h"

namespace amm
{
using namespace theme;

// ---------------------------------------------------------------------------------------------------------------
// The scrolling surface that carries every widget and paints the card backgrounds.
// ---------------------------------------------------------------------------------------------------------------
struct VoiceChangerPage::Canvas : public juce::Component
{
    explicit Canvas (VoiceChangerPage& o) : owner (o) {}
    void resized() override { owner.layoutCanvas(); }
    void paint (juce::Graphics& g) override
    {
        const auto& head = owner.headerBounds;
        auto h = head;
        g.setColour (ink);
        g.setFont (font (26.0f, true));
        g.drawText (infoFor (Page::VoiceChanger).title, h.removeFromTop (36), juce::Justification::centredLeft);
        g.setColour (inkDim);
        g.setFont (font (14.0f));
        g.drawText ("Record or import a voice, pick a preset, then hear and save the result. Everything stays on this computer.",
                    h.removeFromTop (24), juce::Justification::centredLeft, true);

        for (const auto& c : owner.cards)
        {
            const auto r = c.bounds.toFloat();
            g.setColour (panel);
            g.fillRoundedRectangle (r, cornerRadius);
            g.setColour (border);
            g.drawRoundedRectangle (r.reduced (0.5f), cornerRadius, 1.0f);

            auto t = c.bounds.reduced (20, 14).removeFromTop (22);
            g.setColour (accentSoft);
            g.setFont (font (12.5f, true));
            g.drawText (c.step, t.removeFromLeft (22), juce::Justification::centredLeft);
            g.setColour (ink);
            g.setFont (font (15.0f, true));
            g.drawText (c.title, t, juce::Justification::centredLeft);
        }
    }
    VoiceChangerPage& owner;
};

// ---------------------------------------------------------------------------------------------------------------
// Background processing so the window never freezes.
// ---------------------------------------------------------------------------------------------------------------
class VoiceChangerPage::Worker : public juce::Thread
{
public:
    Worker (std::shared_ptr<const juce::AudioBuffer<float>> in, double sr, EffectsSettings p,
            std::function<void (std::shared_ptr<ProcessedAudio>)> done)
        : juce::Thread ("Voice processing"), input (std::move (in)), rate (sr), scaled (std::move (p)), onDone (std::move (done)) {}

    void run() override
    {
        auto result = std::make_shared<ProcessedAudio> (VoiceProcessor::process (*input, rate, scaled, &cancel,
                                                        [this] (float p) { progress = p; }));
        onDone (std::move (result));
    }

    std::atomic<bool> cancel { false };
    std::atomic<float> progress { 0.0f };

private:
    std::shared_ptr<const juce::AudioBuffer<float>> input;
    double rate;
    EffectsSettings scaled;
    std::function<void (std::shared_ptr<ProcessedAudio>)> onDone;
};

// ---------------------------------------------------------------------------------------------------------------
VoiceChangerPage::VoiceChangerPage (AudioDeviceService& a, AppSettings& s) : audio (a), settings (s)
{
    setTitle ("Voice Changer");
    setWantsKeyboardFocus (true);
    preset = presets::findById (presets::defaultId);
    lastImportDir = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);

    canvas = std::make_unique<Canvas> (*this);
    viewport.setViewedComponent (canvas.get(), false);
    viewport.setScrollBarsShown (true, false);
    viewport.setScrollBarThickness (10);
    addAndMakeVisible (viewport);

    auto label = [this] (juce::Label& l, float size, juce::Colour c, bool bold = false,
                         juce::Justification j = juce::Justification::centredLeft)
    {
        l.setFont (font (size, bold));
        l.setColour (juce::Label::textColourId, c);
        l.setJustificationType (j);
        l.setBorderSize ({ 0, 0, 0, 0 });
        l.setMinimumHorizontalScale (1.0f);
        l.setInterceptsMouseClicks (false, false);
        canvas->addAndMakeVisible (l);
    };
    auto primary = [] (juce::Button& b) { b.getProperties().set ("primary", true); };

    // 1 - source
    canvas->addAndMakeVisible (recordButton);
    primary (recordButton);
    recordButton.setTitle ("Record from microphone");
    recordButton.onClick = [this] { toggleRecording(); };
    canvas->addAndMakeVisible (importButton);
    importButton.setTitle ("Import an audio file");
    importButton.onClick = [this] { chooseImportFile(); };
    canvas->addAndMakeVisible (meter);
    label (elapsedLabel, 13.0f, inkDim, false, juce::Justification::centredRight);
    label (statusLabel, 13.5f, inkDim);
    statusLabel.setMinimumHorizontalScale (1.0f);

    // 2 - listen
    canvas->addAndMakeVisible (waveform);
    waveform.setTitle ("Waveform");
    waveform.onSeek = [this] (double t) { clipPlayer.setPosition (t); waveform.setPlayhead (t); };
    canvas->addAndMakeVisible (playButton);
    playButton.onClick = [this] { togglePlayback(); };
    canvas->addAndMakeVisible (stopButton);
    stopButton.onClick = [this] { stopPlayback(); };
    label (timeLabel, 13.5f, inkDim);
    for (auto* b : { &originalButton, &processedButton })
    {
        canvas->addAndMakeVisible (*b);
        b->setClickingTogglesState (true);
        b->setRadioGroupId (4201);
    }
    originalButton.setToggleState (true, juce::dontSendNotification);
    originalButton.setTooltip ("Listen to the untouched audio");
    originalButton.onClick = [this] { setMode (Mode::original); };
    processedButton.onClick = [this] { setMode (Mode::processed); };

    // 3 - voice
    for (const auto& p : presets::all())
    {
        auto b = std::make_unique<juce::TextButton> (p.name);
        b->setClickingTogglesState (true);
        b->setRadioGroupId (4202);
        b->setTitle ("Preset " + p.name);
        b->setTooltip (p.description);
        b->setToggleState (p.id == presets::defaultId, juce::dontSendNotification);
        const auto id = p.id;
        b->onClick = [this, id] { selectPreset (id); };
        canvas->addAndMakeVisible (*b);
        presetButtons.push_back (std::move (b));
    }
    label (presetDescription, 14.0f, ink);
    label (presetEffects, 12.5f, inkDim);
    label (intensityLabel, 13.5f, ink, true);
    intensityLabel.setText ("Intensity", juce::dontSendNotification);
    canvas->addAndMakeVisible (intensitySlider);
    intensitySlider.setSliderStyle (juce::Slider::LinearHorizontal);
    intensitySlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 64, 24);
    intensitySlider.setRange (0.0, 100.0, 1.0);
    intensitySlider.setValue (100.0, juce::dontSendNotification);
    intensitySlider.setTextValueSuffix (" %");
    intensitySlider.setTitle ("Preset intensity");
    intensitySlider.setTooltip ("0 % leaves your voice untouched, 100 % is the preset as designed");
    intensitySlider.setColour (juce::Slider::trackColourId, accent);
    intensitySlider.setColour (juce::Slider::thumbColourId, accentSoft);
    intensitySlider.setColour (juce::Slider::backgroundColourId, panelRaised);
    intensitySlider.setColour (juce::Slider::textBoxTextColourId, ink);
    intensitySlider.setColour (juce::Slider::textBoxBackgroundColourId, charcoal);
    intensitySlider.setColour (juce::Slider::textBoxOutlineColourId, border);
    intensitySlider.onValueChange = [this] { setIntensity ((float) intensitySlider.getValue() / 100.0f); };
    canvas->addAndMakeVisible (processButton);
    primary (processButton);
    processButton.onClick = [this] { isProcessing() ? cancelProcessing() : startProcessing(); };
    canvas->addChildComponent (progressBar);
    progressBar.setColour (juce::ProgressBar::foregroundColourId, accent);
    progressBar.setColour (juce::ProgressBar::backgroundColourId, panelRaised);
    progressBar.setPercentageDisplay (true);

    // 4 - effects & sound design
    canvas->addAndMakeVisible (autoButton);
    autoButton.setClickingTogglesState (true);
    autoButton.setToggleState (true, juce::dontSendNotification);
    autoButton.setTitle ("Auto preview");
    autoButton.setTooltip ("Re-render the processed audio a moment after you change a setting, so you hear changes without pressing Process");
    autoButton.onClick = [this] { setAutoPreview (autoButton.getToggleState()); };
    canvas->addAndMakeVisible (resetChainButton);
    resetChainButton.setTooltip ("Switch every effect off and restore every parameter and the processing order to the defaults");
    resetChainButton.onClick = [this] { resetChain(); };
    label (chainLabel, 12.5f, inkDim);

    EffectPanel::Callbacks cbs;
    cbs.paramChanged   = [this] (EffectId e, int pi, float v) { setEffectParam (e, pi, v); };
    cbs.enabledChanged = [this] (EffectId e, bool on) { setEffectEnabled (e, on); };
    cbs.bypassChanged  = [this] (EffectId e, bool b) { setEffectBypassed (e, b); };
    cbs.soloChanged    = [this] (EffectId e, bool on) { setSolo (on ? std::optional<EffectId> (e) : std::nullopt); };
    cbs.resetRequested = [this] (EffectId e) { resetEffect (e); };
    cbs.moveRequested  = [this] (EffectId e, int d) { moveEffect (e, d); };
    cbs.layoutChanged  = [this] { layoutCanvas(); };
    for (int i = 0; i < numEffects; ++i)
    {
        panels.push_back (std::make_unique<EffectPanel> ((EffectId) i, fx, cbs));
        canvas->addAndMakeVisible (*panels.back());
    }

    // 5 - save
    canvas->addAndMakeVisible (saveButton);
    saveButton.onClick = [this] { saveProcessedToRecordings(); };
    canvas->addAndMakeVisible (exportButton);
    exportButton.onClick = [this] { chooseExportFile(); };
    canvas->addAndMakeVisible (folderButton);
    folderButton.onClick = [this]
    {
        const auto dir = recordingsFolder();
        dir.createDirectory();
        dir.revealToUser();
    };
    label (exportLabel, 13.0f, inkDim);
    label (mp3Note, 12.5f, inkDim);
    mp3Note.setText (clipio::mp3NoteText (settings.mp3Kbps()), juce::dontSendNotification);

    clipPlayer.attach (audio.manager());
    audio.manager().addAudioCallback (&recorderService);
    recorderService.addChangeListener (this);
    audio.addChangeListener (this);

    waveform.setEmptyMessage ("Record or import audio to see its waveform");
    applyPresetToChain();
    refreshPresetText();
    setStatus ("Record with your microphone or import a WAV file to begin.", Severity::info);
    setExportStatus ("Nothing to save yet. Process a clip first.", Severity::info);
    refreshControls();
    startTimerHz (30);
}

VoiceChangerPage::~VoiceChangerPage()
{
    stopTimer();
    audio.removeChangeListener (this);
    recorderService.removeChangeListener (this);
    if (recorderService.isRecording())
        recorderService.stop();               // finalises the WAV so a recording is never lost on exit
    audio.manager().removeAudioCallback (&recorderService);
    clipPlayer.detach();
    if (worker != nullptr)
    {
        worker->cancel = true;
        worker->stopThread (10000);
        worker.reset();
    }
}

// ---------------------------------------------------------------------------------------------------------------
// layout
// ---------------------------------------------------------------------------------------------------------------
void VoiceChangerPage::resized()
{
    viewport.setBounds (getLocalBounds());
    layoutCanvas();
}

void VoiceChangerPage::layoutCanvas()
{
    const int viewW = juce::jmax (320, viewport.getMaximumVisibleWidth());
    const int margin = viewW < 800 ? 20 : 32;
    const int w = juce::jmin (960, viewW - margin * 2);
    const int x0 = margin;
    const int pad = 20, gap = 14, btnH = 38;

    cards.clear();
    int y = 28;
    headerBounds = { x0, y, w, 60 };
    y += 74;

    auto beginCard = [&] (const juce::String& step, const juce::String& title, int height)
    {
        cards.push_back ({ { x0, y, w, height }, step, title });
        return juce::Rectangle<int> (x0 + pad, y + 14 + 22 + 8, w - pad * 2, height - 14 - 22 - 8 - 16);
    };

    // 1 - source
    {
        auto r = beginCard ("1", "Source", 178);
        auto row = r.removeFromTop (btnH);
        recordButton.setBounds (row.removeFromLeft (150));
        row.removeFromLeft (10);
        importButton.setBounds (row.removeFromLeft (160));
        r.removeFromTop (12);
        auto m = r.removeFromTop (18);
        elapsedLabel.setBounds (m.removeFromRight (150));
        m.removeFromRight (8);
        meter.setBounds (m);
        r.removeFromTop (10);
        statusLabel.setBounds (r);
        y += 178 + gap;
    }

    // 2 - listen
    {
        auto r = beginCard ("2", "Listen", 264);
        waveform.setBounds (r.removeFromTop (150));
        r.removeFromTop (12);
        auto row = r.removeFromTop (btnH);
        playButton.setBounds (row.removeFromLeft (96));
        row.removeFromLeft (8);
        stopButton.setBounds (row.removeFromLeft (80));
        row.removeFromLeft (14);
        auto ab = row.removeFromRight (200);
        originalButton.setBounds (ab.removeFromLeft (100));
        processedButton.setBounds (ab);
        timeLabel.setBounds (row);
        y += 264 + gap;
    }

    // 3 - voice
    {
        const int chipW = 148, chipGap = 10, chipH = 36;
        const int inner = w - pad * 2;
        const int perRow = juce::jmax (1, (inner + chipGap) / (chipW + chipGap));
        const int rows = ((int) presetButtons.size() + perRow - 1) / perRow;
        const int h = 14 + 22 + 8 + rows * (chipH + chipGap) + 44 + 8 + 34 + 12 + btnH + 10 + 16 + 16;
        auto r = beginCard ("3", "Voice", h);
        for (size_t i = 0; i < presetButtons.size(); ++i)
        {
            const int row = (int) i / perRow, col = (int) i % perRow;
            presetButtons[i]->setBounds (r.getX() + col * (chipW + chipGap), r.getY() + row * (chipH + chipGap), chipW, chipH);
        }
        r.removeFromTop (rows * (chipH + chipGap));
        presetDescription.setBounds (r.removeFromTop (22));
        presetEffects.setBounds (r.removeFromTop (22));
        r.removeFromTop (8);
        auto sl = r.removeFromTop (34);
        intensityLabel.setBounds (sl.removeFromLeft (80));
        intensitySlider.setBounds (sl);
        r.removeFromTop (12);
        auto pr = r.removeFromTop (btnH);
        processButton.setBounds (pr.removeFromLeft (170));
        pr.removeFromLeft (14);
        progressBar.setBounds (pr.withSizeKeepingCentre (pr.getWidth(), 22));
        y += h + gap;
    }

    // 4 - effects & sound design
    {
        const int gapP = 10;
        int panelsH = 0;
        for (auto id : fx.order)
            panelsH += effectPanel (id)->heightForWidth (w - pad * 2) + gapP;
        const int h = 14 + 22 + 8 + btnH + 8 + 22 + 8 + panelsH + 8;
        auto r = beginCard ("4", "Effects and sound design", h);
        auto row = r.removeFromTop (btnH);
        autoButton.setBounds (row.removeFromLeft (150));
        row.removeFromLeft (10);
        resetChainButton.setBounds (row.removeFromLeft (130));
        r.removeFromTop (8);
        chainLabel.setBounds (r.removeFromTop (22));
        r.removeFromTop (8);
        for (auto id : fx.order)
        {
            auto* pnl = effectPanel (id);
            pnl->setBounds (r.removeFromTop (pnl->heightForWidth (r.getWidth())));
            r.removeFromTop (gapP);
        }
        y += h + gap;
    }

    // 5 - save
    {
        auto r = beginCard ("5", "Save and export", 160);
        auto row = r.removeFromTop (btnH);
        saveButton.setBounds (row.removeFromLeft (190));
        row.removeFromLeft (10);
        exportButton.setBounds (row.removeFromLeft (150));
        row.removeFromLeft (10);
        folderButton.setBounds (row.removeFromLeft (210));
        r.removeFromTop (10);
        exportLabel.setBounds (r.removeFromTop (38));
        mp3Note.setBounds (r.removeFromTop (20));
        y += 160;
    }

    y += 28;
    if (canvas->getWidth() != viewW || canvas->getHeight() != y)
    {
        canvas->setSize (viewW, y);   // triggers a second layout pass with identical result
    }
}

void VoiceChangerPage::paint (juce::Graphics& g) { g.fillAll (background); }

// ---------------------------------------------------------------------------------------------------------------
// status helpers
// ---------------------------------------------------------------------------------------------------------------
juce::String VoiceChangerPage::formatTime (double s)
{
    s = juce::jmax (0.0, s);
    const int m = (int) (s / 60.0);
    return juce::String (m) + ":" + juce::String (s - m * 60.0, 1).paddedLeft ('0', 4);
}

static juce::Colour colourFor (VoiceChangerPage::Severity s)
{
    switch (s)
    {
        case VoiceChangerPage::Severity::good:    return ok;
        case VoiceChangerPage::Severity::warning: return warn;
        case VoiceChangerPage::Severity::problem: return error;
        case VoiceChangerPage::Severity::info:    break;
    }
    return inkDim;
}

void VoiceChangerPage::setStatus (const juce::String& t, Severity s)
{
    status = t;
    statusLevel = s;
    statusLabel.setText (t, juce::dontSendNotification);
    statusLabel.setColour (juce::Label::textColourId, colourFor (s));
    statusLabel.setTooltip (t);
}

void VoiceChangerPage::setExportStatus (const juce::String& t, Severity s)
{
    exportStatus = t;
    exportLevel = s;
    exportLabel.setText (t, juce::dontSendNotification);
    exportLabel.setColour (juce::Label::textColourId, colourFor (s));
    exportLabel.setTooltip (t);
}

double VoiceChangerPage::originalSeconds() const  { return original ? original->getNumSamples() / rate : 0.0; }
double VoiceChangerPage::processedSeconds() const { return processed ? processed->getNumSamples() / rate : 0.0; }

bool VoiceChangerPage::isButtonEnabled (const juce::String& name) const
{
    const juce::Button* b = name == "record" ? &recordButton : name == "import" ? &importButton
                          : name == "play" ? &playButton : name == "stop" ? &stopButton
                          : name == "process" ? &processButton : name == "save" ? &saveButton
                          : name == "export" ? &exportButton : nullptr;
    return b != nullptr && b->isEnabled();
}

void VoiceChangerPage::refreshPresetText()
{
    presetDescription.setText (externalName.isNotEmpty() ? "Voice from your library: " + externalName : preset->description, juce::dontSendNotification);
    presetEffects.setText ("At " + juce::String (juce::roundToInt (intensityValue * 100.0f)) + " %: " + fx.atIntensity (intensityValue).summary()
                               + (externalName.isNotEmpty() ? (fx == externalFx ? "" : "  (modified from the library voice)") : customised ? "  (modified from the preset)" : ""),
                           juce::dontSendNotification);
    chainLabel.setText ("Chain (in processing order): " + fx.summary() + ".  Intensity above scales the whole chain.",
                        juce::dontSendNotification);
}

void VoiceChangerPage::refreshControls()
{
    const bool recording = recorderService.isRecording();
    const bool busy = isProcessing();
    const bool hasClip = original != nullptr;
    const bool output = audio.status().hasOutput();

    recordButton.setButtonText (recording ? "Stop recording" : "Record");
    recordButton.setEnabled (recording || (recorderService.hasInput() && ! busy));
    recordButton.setTooltip (recording ? "Stop and keep the recording"
                             : ! recorderService.hasInput() ? "No microphone detected. Connect one and check Windows sound settings."
                             : busy ? "Wait for processing to finish, or cancel it" : "Record from the default microphone");

    importButton.setEnabled (! recording && ! busy);
    importButton.setTooltip (recording ? "Stop recording first" : busy ? "Wait for processing to finish" : "Choose a WAV file to import");

    const bool canPlay = hasClip && ! recording && output;
    playButton.setButtonText (clipPlayer.isPlaying() ? "Pause" : "Play");
    playButton.setEnabled (canPlay);
    playButton.setTooltip (canPlay ? "Space" : recording ? "Stop recording first" : ! hasClip ? "Record or import audio first"
                                                                                                : "No audio output device is available");
    stopButton.setEnabled (hasClip && (clipPlayer.isPlaying() || clipPlayer.position() > 0.0));
    stopButton.setTooltip ("Stop and return to the start");

    originalButton.setEnabled (hasClip);
    processedButton.setEnabled (processed != nullptr);
    processedButton.setTooltip (processed != nullptr ? "Listen to the processed audio"
                                                     : "Press Process to create the processed version");
    originalButton.setToggleState (viewMode == Mode::original, juce::dontSendNotification);
    processedButton.setToggleState (viewMode == Mode::processed, juce::dontSendNotification);

    for (size_t i = 0; i < presetButtons.size(); ++i)
        presetButtons[i]->setToggleState (presets::all()[i].id == preset->id, juce::dontSendNotification);

    processButton.setButtonText (busy ? "Cancel" : "Process");
    processButton.setEnabled (busy || (hasClip && ! recording));
    processButton.setTooltip (busy ? "Stop processing" : ! hasClip ? "Record or import audio first"
                              : recording ? "Stop recording first" : "Apply the effects chain to the whole clip");
    progressBar.setVisible (busy);

    const bool canSave = processed != nullptr && ! busy && ! isPreviewStale() && ! soloId.has_value();
    const juce::String whyNot = soloId.has_value() ? "Solo is on: you are hearing a single effect. Turn Solo off to save the full chain."
                              : isPreviewStale() ? "The settings changed. Wait for the preview to update (or press Process), then save."
                              : "Process a clip first";
    saveButton.setEnabled (canSave);
    exportButton.setEnabled (canSave);
    saveButton.setTooltip (canSave ? "Save the processed audio as a WAV in your recordings folder" : whyNot);
    exportButton.setTooltip (canSave ? "Save the processed audio as a WAV wherever you choose" : whyNot);
    autoButton.setToggleState (autoPreviewOn, juce::dontSendNotification);
    folderButton.setTooltip (recordingsFolder().getFullPathName());
}

// ---------------------------------------------------------------------------------------------------------------
// recording
// ---------------------------------------------------------------------------------------------------------------
juce::String VoiceChangerPage::toggleRecording()
{
    if (recorderService.isRecording())
    {
        stopRecordingAndLoad();
        return {};
    }

    if (isProcessing())
        return "Wait for processing to finish.";

    clipPlayer.pause();
    const auto file = clipio::uniqueFile (recordingsFolder(), "Recording " + juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H-%M-%S"));
    const auto err = recorderService.start (file);
    if (err.isNotEmpty())
    {
        setStatus (err, Severity::problem);
        refreshControls();
        return err;
    }

    uiRecording = true;
    meter.reset();
    setStatus ("Recording... speak into your microphone. Press Stop recording when you are done.", Severity::info);
    refreshControls();
    return {};
}

void VoiceChangerPage::stopRecordingAndLoad()
{
    const auto file = recorderService.stop();
    finishRecording (file);
}

void VoiceChangerPage::finishRecording (const juce::File& file)
{
    if (! uiRecording)
        return;
    uiRecording = false;
    const bool interrupted = recorderService.wasInterrupted();
    const auto dropped = recorderService.droppedSamples();

    if (! file.existsAsFile())
    {
        setStatus ("The recording could not be found on disk.", Severity::problem);
        refreshControls();
        return;
    }

    auto result = clipio::load (file);
    if (! result.clip.has_value() || result.clip->numSamples() < (int) (0.05 * result.clip->sampleRate))
    {
        setStatus (result.clip.has_value() ? "That recording was too short to use. Try again."
                                           : "The recording could not be read back: " + result.error, Severity::problem);
        refreshControls();
        return;
    }

    const auto seconds = result.clip->seconds();
    const auto rateHz = result.clip->sampleRate;
    setOriginal (std::move (*result.clip));

    juce::String msg = "Recorded " + formatTime (seconds) + " at " + juce::String (rateHz / 1000.0, 1) + " kHz. Saved to " + file.getFullPathName();
    Severity sev = Severity::good;
    if (interrupted)
    {
        msg = "The audio device changed, so recording stopped early. What was captured (" + formatTime (seconds) + ") was kept in " + file.getFileName();
        sev = Severity::warning;
    }
    else if (dropped > 0)
    {
        msg += "  Warning: the disk could not keep up and about " + juce::String ((double) dropped / rateHz, 1) + " s of audio is missing.";
        sev = Severity::warning;
    }
    setStatus (msg, sev);
    refreshControls();
}

// ---------------------------------------------------------------------------------------------------------------
// import
// ---------------------------------------------------------------------------------------------------------------
void VoiceChangerPage::chooseImportFile()
{
    chooser = std::make_unique<juce::FileChooser> ("Import audio", lastImportDir, "*.wav;*.aif;*.aiff;*.flac;*.ogg");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [safe = juce::Component::SafePointer<VoiceChangerPage> (this)] (const juce::FileChooser& fc)
                          {
                              if (safe == nullptr || fc.getResults().isEmpty())
                                  return;
                              safe->importFile (fc.getResult());
                          });
}

bool VoiceChangerPage::importFile (const juce::File& file)
{
    if (recorderService.isRecording())
    {
        setStatus ("Stop recording before importing a file.", Severity::warning);
        return false;
    }
    cancelProcessing();
    auto result = clipio::load (file);
    if (! result.clip.has_value())
    {
        setStatus (result.error, Severity::problem);
        refreshControls();
        return false;
    }
    lastImportDir = file.getParentDirectory();
    const auto seconds = result.clip->seconds();
    const auto rateHz = result.clip->sampleRate;
    const auto name = file.getFileName();
    setOriginal (std::move (*result.clip));
    setStatus ("Imported " + name + "  " + dot + "  " + formatTime (seconds) + "  " + dot + "  " + juce::String (rateHz / 1000.0, 1) + " kHz",
               Severity::good);
    refreshControls();
    return true;
}

void VoiceChangerPage::setOriginal (AudioClip&& clip)
{
    cancelProcessing();
    clipPlayer.stop();
    rate = clip.sampleRate;
    originalName = clip.name;
    original = std::make_shared<const juce::AudioBuffer<float>> (std::move (clip.audio));
    processed.reset();
    processedWith.clear();
    processedPeak = 0.0f;
    autoSession = false;
    previewStale = false;
    pendingTicks = 0;
    viewMode = Mode::original;
    setExportStatus ("Nothing to save yet. Process a clip first.", Severity::info);
    showCurrentClip();
}

void VoiceChangerPage::showCurrentClip()
{
    const auto& buffer = viewMode == Mode::processed && processed != nullptr ? processed : original;
    waveform.setClip (buffer, rate);
    waveform.setAccent (viewMode == Mode::processed ? accent : accentSoft);
    clipPlayer.setClip (buffer, rate);
    waveform.setPlayhead (clipPlayer.position());
}

// ---------------------------------------------------------------------------------------------------------------
// presets and processing
// ---------------------------------------------------------------------------------------------------------------
void VoiceChangerPage::applyExternalEffects (const EffectsSettings& chain, const juce::String& name)
{
    fx = chain;
    externalFx = chain;
    externalName = name;
    soloId.reset();
    intensityValue = 1.0f;
    intensitySlider.setValue (100.0, juce::dontSendNotification);
    syncPanels();
    layoutCanvas();
    settingsChanged ("Voice \"" + name + "\" loaded from the library");
}

void VoiceChangerPage::applyPresetToChain()
{
    externalName.clear();
    fx = preset->toEffects();
    soloId.reset();
    customised = false;
    syncPanels();
}

void VoiceChangerPage::selectPreset (const juce::String& id)
{
    if (const auto* p = presets::findById (id))
    {
        if (p == preset && ! customised)
            return;
        preset = p;
        applyPresetToChain();
        settingsChanged ("Preset changed");
    }
}

void VoiceChangerPage::setIntensity (float v)
{
    v = juce::jlimit (0.0f, 1.0f, v);
    if (juce::approximatelyEqual (v, intensityValue))
        return;
    intensityValue = v;
    intensitySlider.setValue ((double) v * 100.0, juce::dontSendNotification);
    settingsChanged ("Intensity changed");
}

// ---- the effects chain -----------------------------------------------------------------------------------------
EffectPanel* VoiceChangerPage::effectPanel (EffectId id) { return panels[(size_t) indexOf (id)].get(); }

void VoiceChangerPage::setEffectParam (EffectId id, int param, float value)
{
    const auto before = fx.get (id, param);
    fx.set (id, param, value);
    if (juce::approximatelyEqual (before, fx.get (id, param)))
        return;
    syncPanels();
    settingsChanged (juce::String (infoFor (id).name) + " changed");
}

void VoiceChangerPage::setEffectEnabled (EffectId id, bool on)
{
    if (fx.state (id).enabled == on)
        return;
    fx.setEnabled (id, on);
    if (! on && soloId == id)
        soloId.reset();
    syncPanels();
    settingsChanged (juce::String (infoFor (id).name) + (on ? " switched on" : " switched off"));
}

void VoiceChangerPage::setEffectBypassed (EffectId id, bool b)
{
    if (fx.state (id).bypassed == b)
        return;
    fx.setBypassed (id, b);
    syncPanels();
    settingsChanged (juce::String (infoFor (id).name) + (b ? " bypassed" : " no longer bypassed"));
}

void VoiceChangerPage::resetEffect (EffectId id)
{
    fx.resetEffect (id);
    syncPanels();
    settingsChanged (juce::String (infoFor (id).name) + " reset");
}

void VoiceChangerPage::resetChain()
{
    fx.resetAll();
    soloId.reset();
    syncPanels();
    layoutCanvas();
    settingsChanged ("Chain reset");
}

void VoiceChangerPage::moveEffect (EffectId id, int direction)
{
    if (! fx.move (id, direction))
        return;
    syncPanels();
    layoutCanvas();
    settingsChanged (juce::String (infoFor (id).name) + " moved");
}

void VoiceChangerPage::setSolo (std::optional<EffectId> id)
{
    if (id == soloId)
        return;
    soloId = id;
    syncPanels();
    settingsChanged (id ? "Solo: " + juce::String (infoFor (*id).name) : juce::String ("Solo off"));
}

void VoiceChangerPage::setAutoPreview (bool on)
{
    autoPreviewOn = on;
    if (on && previewStale && autoSession)
        pendingTicks = 1;
    refreshControls();
}

void VoiceChangerPage::syncPanels()
{
    for (auto& p : panels)
        p->refresh();
    layoutPanelStates();
    customised = ! (fx == preset->toEffects());
    refreshPresetText();
}

void VoiceChangerPage::layoutPanelStates()
{
    for (auto& p : panels)
    {
        const int pos = fx.positionOf (p->id());
        p->setSolo (soloId == p->id());
        if (p->id() != EffectId::pitch)
            p->setMovable (pos > 1, pos < numEffects - 1);
    }
}

EffectsSettings VoiceChangerPage::effectiveSettings() const
{
    auto e = soloId ? fx.onlyEffect (*soloId) : fx;
    return e.atIntensity (intensityValue);
}

juce::String VoiceChangerPage::presetLabel() const
{
    if (soloId)
        return "Solo " + juce::String (infoFor (*soloId).name);
    if (externalName.isNotEmpty())
        return externalName + (fx == externalFx ? "" : " (modified)") + " at " + juce::String (juce::roundToInt (intensityValue * 100.0f)) + " %";
    return preset->name + (customised ? " (modified)" : "") + " at " + juce::String (juce::roundToInt (intensityValue * 100.0f)) + " %";
}

void VoiceChangerPage::settingsChanged (const juce::String& reason)
{
    customised = ! (fx == preset->toEffects());
    refreshPresetText();

    const bool hadResult = processed != nullptr, wasBusy = isProcessing();
    cancelProcessing();

    if (autoPreviewOn && autoSession && original != nullptr)
    {
        // keep the previous result audible until the new one is ready; saving is blocked meanwhile
        previewStale = true;
        pendingTicks = 8;                       // ~270 ms debounce, so dragging a slider renders once, not every frame
        setStatus (reason + ". Updating the preview...", Severity::info);
    }
    else
    {
        previewStale = false;
        pendingTicks = 0;
        if (hadResult)
        {
            processed.reset();
            processedWith.clear();
            if (viewMode == Mode::processed)
            {
                viewMode = Mode::original;
                showCurrentClip();
            }
            setExportStatus ("Nothing to save yet. Process a clip first.", Severity::info);
        }
        if (hadResult || wasBusy)
            setStatus (reason + ". Press Process to hear the new settings.", Severity::info);
    }
    refreshControls();
}

void VoiceChangerPage::startProcessing (bool live)
{
    if (original == nullptr || recorderService.isRecording())
        return;

    cancelProcessing();
    if (! live)
        clipPlayer.pause();
    ++jobId;
    progressValue = 0.0;
    pendingTicks = 0;
    autoSession = true;
    jobIsLive = live;
    const auto id = jobId;
    const auto label = presetLabel();
    processedWith = label;

    worker = std::make_unique<Worker> (original, rate, effectiveSettings(),
        [safe = juce::Component::SafePointer<VoiceChangerPage> (this), id] (std::shared_ptr<ProcessedAudio> r)
        {
            juce::MessageManager::callAsync ([safe, id, r = std::move (r)]() mutable
            {
                if (safe != nullptr)
                    safe->processingFinished (id, std::move (r));
            });
        });
    worker->startThread();
    setStatus ((live ? "Updating the preview: " : "Processing " + originalName + " with ") + label + "...", Severity::info);
    refreshControls();
}

void VoiceChangerPage::cancelProcessing()
{
    if (worker == nullptr)
        return;
    ++jobId;                       // any result still in flight is now stale and will be ignored
    worker->cancel = true;
    worker->stopThread (10000);
    worker.reset();
    processedWith.clear();
    refreshControls();
}

void VoiceChangerPage::processingFinished (juce::uint32 id, std::shared_ptr<ProcessedAudio> r)
{
    if (id != jobId || worker == nullptr)
        return;

    worker->stopThread (10000);
    worker.reset();

    if (r->cancelled || r->audio.getNumSamples() == 0)
    {
        setStatus ("Processing was cancelled.", Severity::info);
        refreshControls();
        return;
    }

    const bool first = processed == nullptr;
    processedPeak = r->outputPeak;
    processed = std::make_shared<const juce::AudioBuffer<float>> (std::move (r->audio));
    previewStale = false;
    if (first || ! jobIsLive)
        viewMode = Mode::processed;
    showCurrentClip();

    juce::String note = "Done: " + processedWith + ". Peak " + juce::String (juce::Decibels::gainToDecibels (processedPeak, -100.0f), 1)
                      + " dBFS. Use Original / Processed to compare." + (soloId ? " (Solo is on: saving is paused.)" : "");
    setStatus (note, Severity::good);
    setExportStatus ("Ready to save: " + processedWith + ".", Severity::info);
    refreshControls();
}

// ---------------------------------------------------------------------------------------------------------------
// playback
// ---------------------------------------------------------------------------------------------------------------
void VoiceChangerPage::setMode (Mode m)
{
    if (m == Mode::processed && processed == nullptr)
        m = Mode::original;
    if (m == viewMode)
    {
        refreshControls();
        return;
    }
    viewMode = m;
    showCurrentClip();
    refreshControls();
}

void VoiceChangerPage::togglePlayback()
{
    if (original == nullptr || recorderService.isRecording())
        return;
    if (! audio.status().hasOutput())
    {
        setStatus ("No audio output device is available, so playback is not possible.", Severity::problem);
        return;
    }
    if (clipPlayer.isPlaying())
        clipPlayer.pause();
    else
        clipPlayer.play();
    refreshControls();
}

void VoiceChangerPage::stopPlayback()
{
    clipPlayer.stop();
    waveform.setPlayhead (0.0);
    refreshControls();
}

bool VoiceChangerPage::keyPressed (const juce::KeyPress& k)
{
    if (k == juce::KeyPress::spaceKey && playButton.isEnabled())
    {
        togglePlayback();
        return true;
    }
    return false;
}

void VoiceChangerPage::visibilityChanged()
{
    if (isVisible())
        mp3Note.setText (clipio::mp3NoteText (settings.mp3Kbps()), juce::dontSendNotification);   // bit rate may have changed in Settings
    if (! isVisible())
        clipPlayer.pause();      // leaving the page silences playback; recording and processing continue
}

// ---------------------------------------------------------------------------------------------------------------
// save / export
// ---------------------------------------------------------------------------------------------------------------
juce::Result VoiceChangerPage::exportProcessed (const juce::File& file)
{
    if (processed == nullptr)
        return juce::Result::fail ("There is no processed audio yet.");
    const auto target = clipio::withExportExtension (file);
    const auto r = clipio::writeAudio (target, *processed, rate, settings.mp3Kbps());
    if (r.wasOk())
        setExportStatus ("Saved " + target.getFullPathName(), Severity::good);
    else
        setExportStatus ("Could not save: " + r.getErrorMessage(), Severity::problem);
    return r;
}

juce::Result VoiceChangerPage::saveProcessedToRecordings (juce::File* savedAs)
{
    if (processed == nullptr)
        return juce::Result::fail ("There is no processed audio yet.");
    const auto file = clipio::uniqueFile (recordingsFolder(), originalName + " - " + preset->name + (customised ? " custom" : ""));
    const auto r = exportProcessed (file);
    if (r.wasOk() && savedAs != nullptr)
        *savedAs = file;
    return r;
}

void VoiceChangerPage::chooseExportFile()
{
    if (processed == nullptr)
        return;
    const auto suggested = recordingsFolder().getChildFile (clipio::safeName (originalName + " - " + preset->name + (customised ? " custom" : "") + ".wav"));
    chooser = std::make_unique<juce::FileChooser> ("Export processed audio", suggested, clipio::exportPattern());
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                              | juce::FileBrowserComponent::warnAboutOverwriting,
                          [safe = juce::Component::SafePointer<VoiceChangerPage> (this)] (const juce::FileChooser& fc)
                          {
                              if (safe == nullptr || fc.getResults().isEmpty())
                                  return;
                              safe->exportProcessed (fc.getResult());
                          });
}

// ---------------------------------------------------------------------------------------------------------------
// timers and device changes
// ---------------------------------------------------------------------------------------------------------------
void VoiceChangerPage::changeListenerCallback (juce::ChangeBroadcaster* source)
{
    if (source == &recorderService && uiRecording && ! recorderService.isRecording())
        finishRecording (recorderService.lastFile());   // the device went away mid-recording
    refreshControls();
}

void VoiceChangerPage::timerCallback()
{
    if (recorderService.isRecording())
    {
        meter.setPeak (recorderService.takePeak());
        elapsedLabel.setText ("REC " + formatTime (recorderService.elapsedSeconds()), juce::dontSendNotification);
        elapsedLabel.setColour (juce::Label::textColourId, error);
    }
    else
    {
        meter.setPeak (0.0f);
        elapsedLabel.setText (original != nullptr ? originalName : juce::String(), juce::dontSendNotification);
        elapsedLabel.setColour (juce::Label::textColourId, inkDim);
    }

    if (pendingTicks > 0 && --pendingTicks == 0 && original != nullptr && ! recorderService.isRecording())
        startProcessing (true);

    if (worker != nullptr)
        progressValue = (double) worker->progress.load();

    if (original != nullptr)
    {
        const double pos = clipPlayer.position();
        waveform.setPlayhead (pos);
        timeLabel.setText (formatTime (pos) + " / " + formatTime (waveform.lengthSeconds()) + (viewMode == Mode::processed ? "   processed" : "   original"),
                           juce::dontSendNotification);
        if (clipPlayer.hasFinished() && ! clipPlayer.isPlaying())
        {
            // reached the end: rewind so Play starts again from the beginning
            if (playButton.getButtonText() == "Pause")
            {
                clipPlayer.stop();
                refreshControls();
            }
        }
    }
    else
    {
        timeLabel.setText ({}, juce::dontSendNotification);
    }
}
}
