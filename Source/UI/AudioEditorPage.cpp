#include "AudioEditorPage.h"

namespace amm
{
using namespace theme;

struct AudioEditorPage::Canvas : public juce::Component
{
    explicit Canvas (AudioEditorPage& o) : owner (o) {}
    void resized() override { owner.layoutCanvas(); }
    void paint (juce::Graphics& g) override
    {
        auto h = owner.headerBounds;
        g.setColour (ink);
        g.setFont (font (26.0f, true));
        g.drawText (infoFor (Page::AudioEditor).title, h.removeFromTop (36), juce::Justification::centredLeft);
        g.setColour (inkDim);
        g.setFont (font (14.0f));
        g.drawText ("Trim, fade, clean up and polish a recording. Your original file is never changed.", h.removeFromTop (24), juce::Justification::centredLeft, true);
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
    AudioEditorPage& owner;
};

class AudioEditorPage::EffectWorker : public juce::Thread
{
public:
    EffectWorker (juce::AudioBuffer<float> in, double sr, VoicePreset p, std::atomic<bool>& c, std::function<void (ProcessedAudio)> done)
        : juce::Thread ("Editor effect"), input (std::move (in)), rate (sr), preset (std::move (p)), cancel (c), onDone (std::move (done)) {}
    void run() override
    {
        auto r = VoiceProcessor::process (input, rate, preset, &cancel, [this] (float p) { progress.store (p); });
        onDone (std::move (r));
    }
    std::atomic<float> progress { 0.0f };
private:
    juce::AudioBuffer<float> input;
    double rate;
    VoicePreset preset;
    std::atomic<bool>& cancel;
    std::function<void (ProcessedAudio)> onDone;
};

static juce::Colour colourFor (AudioEditorPage::Severity s)
{
    switch (s)
    {
        case AudioEditorPage::Severity::good:    return ok;
        case AudioEditorPage::Severity::warning: return warn;
        case AudioEditorPage::Severity::problem: return error;
        case AudioEditorPage::Severity::info:    break;
    }
    return inkDim;
}

AudioEditorPage::AudioEditorPage (AudioDeviceService& a, AppSettings& s) : audio (a), settings (s)
{
    setTitle ("Audio Editor");
    setWantsKeyboardFocus (true);

    canvas = std::make_unique<Canvas> (*this);
    viewport.setViewedComponent (canvas.get(), false);
    viewport.setScrollBarsShown (true, false);
    viewport.setScrollBarThickness (10);
    addAndMakeVisible (viewport);

    auto label = [this] (juce::Label& l, float size, juce::Colour c, bool bold = false, juce::Justification j = juce::Justification::centredLeft)
    {
        l.setFont (font (size, bold));
        l.setColour (juce::Label::textColourId, c);
        l.setJustificationType (j);
        l.setBorderSize ({ 0, 0, 0, 0 });
        l.setMinimumHorizontalScale (1.0f);
        l.setInterceptsMouseClicks (false, false);
        canvas->addAndMakeVisible (l);
    };
    auto button = [this] (juce::TextButton& b, const juce::String& tip, std::function<void()> fn)
    {
        canvas->addAndMakeVisible (b);
        b.setTooltip (tip);
        b.onClick = [this, fn = std::move (fn)] { fn(); };
    };
    auto slider = [this] (juce::Slider& sl, double lo, double hi, double step, const juce::String& suffix, double value, const juce::String& tip)
    {
        canvas->addAndMakeVisible (sl);
        sl.setSliderStyle (juce::Slider::LinearHorizontal);
        sl.setTextBoxStyle (juce::Slider::TextBoxRight, false, 78, 24);
        sl.setRange (lo, hi, step);
        sl.setValue (value, juce::dontSendNotification);
        sl.setTextValueSuffix (suffix);
        sl.setDoubleClickReturnValue (true, value);
        sl.setTooltip (tip);
        sl.setColour (juce::Slider::trackColourId, accent);
        sl.setColour (juce::Slider::thumbColourId, accentSoft);
        sl.setColour (juce::Slider::backgroundColourId, panelRaised);
        sl.setColour (juce::Slider::textBoxTextColourId, ink);
        sl.setColour (juce::Slider::textBoxBackgroundColourId, charcoal);
        sl.setColour (juce::Slider::textBoxOutlineColourId, border);
    };

    // 1 - file
    button (openButton, "Open a WAV, FLAC, AIFF or OGG file. You can also drop a file on this page.", [this] { requestOpen(); });
    openButton.getProperties().set ("primary", true);
    canvas->addAndMakeVisible (recentBox);
    recentBox.setTextWhenNothingSelected ("Open a recording...");
    recentBox.setTitle ("Recent recordings");
    recentBox.setTooltip ("Your saved recordings, newest first");
    recentBox.onChange = [this]
    {
        const int id = recentBox.getSelectedId();
        const auto files = recentRecordings();
        recentBox.setSelectedId (0, juce::dontSendNotification);
        if (id >= 1 && id <= files.size())
            openFile (files[id - 1]);
    };
    label (fileLabel, 13.5f, ink);
    label (hint, 12.5f, inkDim);
    hint.setText ("Tip: click to place the cursor, drag to select, double-click to select all, Ctrl+wheel to zoom.", juce::dontSendNotification);

    // 2 - waveform
    canvas->addAndMakeVisible (waveform);
    waveform.onCursor = [this] (juce::int64 at) { stopAtSeconds = -1.0; clipPlayer.setPosition ((double) at / juce::jmax (1.0, edit.sampleRate())); refreshControls(); };
    waveform.onSelection = [this] (SampleRange) { refreshControls(); };
    waveform.onViewChanged = [this] { updateScrollBar(); };
    waveform.onInteraction = [this] { grabKeyboardFocus(); };
    canvas->addAndMakeVisible (scrollBar);
    scrollBar.addListener (this);
    scrollBar.setAutoHide (false);
    button (zoomInButton, "Zoom in (+)", [this] { zoomIn(); });
    button (zoomOutButton, "Zoom out (-)", [this] { zoomOut(); });
    button (fitButton, "Show the whole clip", [this] { waveform.zoomToFit(); });
    button (zoomSelButton, "Zoom to the selection", [this] { waveform.zoomToSelection(); });
    button (playButton, "Play or pause from the cursor (Space)", [this] { clipPlayer.isPlaying() ? pause() : play(); });
    button (playSelButton, "Play just the selection", [this] { playSelection(); });
    button (stopButton, "Stop and return to the start", [this] { stop(); });
    label (cursorLabel, 13.0f, inkDim);
    label (peakLabel, 13.0f, inkDim, false, juce::Justification::centredRight);

    // 3 - edit
    button (undoButton, "Undo the last edit (Ctrl+Z)", [this] { undo(); });
    button (redoButton, "Redo (Ctrl+Y)", [this] { redo(); });
    button (cutButton, "Cut the selection to the clipboard and close the gap (Ctrl+X)", [this] { cutSelection(); });
    button (copyButton, "Copy the selection (Ctrl+C)", [this] { copySelection(); });
    button (pasteButton, "Paste at the cursor (Ctrl+V)", [this] { pasteAtCursor(); });
    button (deleteButton, "Delete the selection and close the gap (Delete)", [this] { deleteSelection(); });
    button (trimButton, "Keep only the selection", [this] { trimToSelection(); });
    button (silenceButton, "Replace the selection with silence (keeps the length)", [this] { silenceSelection(); });
    button (reverseButton, "Play the selection backwards", [this] { reverseSelection(); });
    canvas->addAndMakeVisible (shapeBox);
    shapeBox.addItem ("Smooth fade", 1);
    shapeBox.addItem ("Straight-line fade", 2);
    shapeBox.setSelectedId (1, juce::dontSendNotification);
    shapeBox.setTitle ("Fade shape");
    shapeBox.setTooltip ("The shape of Fade in and Fade out");
    button (fadeInButton, "Fade in over the selection (or the whole clip)", [this] { fadeIn (shapeBox.getSelectedId() == 2 ? FadeShape::linear : FadeShape::smooth); });
    button (fadeOutButton, "Fade out over the selection (or the whole clip)", [this] { fadeOut (shapeBox.getSelectedId() == 2 ? FadeShape::linear : FadeShape::smooth); });
    label (gainLabel, 13.5f, ink, true); gainLabel.setText ("Volume", juce::dontSendNotification);
    slider (gainSlider, -24.0, 24.0, 0.5, " dB", 0.0, "Make the selection (or the whole clip) quieter or louder");
    gainSlider.setTitle ("Volume change in decibels");
    button (gainButton, "Apply the volume change", [this] { applyGain ((float) gainSlider.getValue()); });
    label (normLabel, 13.5f, ink, true); normLabel.setText ("Normalise to", juce::dontSendNotification);
    slider (normSlider, -24.0, 0.0, 0.5, " dB", -1.0, "Raise or lower so the loudest point reaches this level");
    normSlider.setTitle ("Normalise target in decibels");
    button (normButton, "Scale the selection (or whole clip) so its loudest point hits the target", [this] { normalise ((float) normSlider.getValue()); });
    label (silenceLabel, 13.5f, ink, true); silenceLabel.setText ("Insert silence", juce::dontSendNotification);
    slider (silenceSlider, 0.1, 10.0, 0.1, " s", 1.0, "How much silence to add at the cursor");
    silenceSlider.setTitle ("Silence length in seconds");
    button (insertButton, "Insert silence at the cursor", [this] { insertSilenceAtCursor (silenceSlider.getValue()); });

    // 4 - effects
    label (effectLabel, 13.5f, ink, true); effectLabel.setText ("Voice effect", juce::dontSendNotification);
    canvas->addAndMakeVisible (presetBox);
    int id = 1;
    for (const auto& p : presets::all())
        presetBox.addItem (p.name, id++);
    presetBox.setSelectedId (1, juce::dontSendNotification);
    presetBox.setTitle ("Voice effect preset");
    label (intensityLabel, 13.5f, ink, true); intensityLabel.setText ("Strength", juce::dontSendNotification);
    slider (intensitySlider, 0.0, 100.0, 1.0, " %", 100.0, "How strongly the preset is applied");
    intensitySlider.setTitle ("Effect strength");
    button (effectButton, "Run this voice effect on the selection (or the whole clip)", [this]
    {
        const int i = presetBox.getSelectedId();
        if (i >= 1 && i <= (int) presets::all().size())
            applyEffect (presets::all()[(size_t) i - 1].id, (float) intensitySlider.getValue() / 100.0f);
    });
    button (effectCancelButton, "Stop the effect", [this] { cancelEffect(); });
    canvas->addAndMakeVisible (progressBar);
    progressBar.setColour (juce::ProgressBar::foregroundColourId, accent);
    progressBar.setColour (juce::ProgressBar::backgroundColourId, charcoal);

    // 5 - save
    button (saveButton, "Save the edited audio as a new file in Recordings", [this] { saveToRecordings(); });
    saveButton.getProperties().set ("primary", true);
    button (exportButton, "Save the edited audio as a WAV file somewhere else", [this] { chooseExport (false); });
    button (exportSelButton, "Save only the selection", [this] { chooseExport (true); });
    button (splitButton, "Save the audio before and after the cursor as two files (the clip itself is not changed)", [this] { splitAtCursor(); });
    button (folderButton, "Open the recordings folder", [this] { const auto d = settings.recordingsDirectory(); d.createDirectory(); d.revealToUser(); });
    label (saveLabel, 13.0f, inkDim);
    label (statusLabel, 13.5f, inkDim);

    clipPlayer.attach (audio.manager());
    setStatus ("Open an audio file to start editing.", Severity::info);
    fileLabel.setText ("No audio loaded", juce::dontSendNotification);
    refreshControls();
    startTimerHz (30);
}

class AudioEditorPage::AutosaveWorker : public juce::Thread
{
public:
    AutosaveWorker (RecoveryStore& r, std::shared_ptr<const juce::AudioBuffer<float>> b, double sr, juce::String n)
        : juce::Thread ("Editor autosave"), store (r), buffer (std::move (b)), rate (sr), name (std::move (n)) {}
    void run() override { error = store.save (*buffer, rate, name, {}); }
    juce::String error;
private:
    RecoveryStore& store;
    std::shared_ptr<const juce::AudioBuffer<float>> buffer;
    double rate;
    juce::String name;
};

void AudioEditorPage::setRecoveryStore (RecoveryStore* r) { recovery = r; }
bool AudioEditorPage::isAutosaving() const noexcept { return autosaver != nullptr && autosaver->isThreadRunning(); }

void AudioEditorPage::openRecovered (juce::AudioBuffer<float> mono, double sampleRate, const juce::String& name)
{
    openClip (std::move (mono), sampleRate, name);
    recoveredUnsaved = true;
    lastAutosaved = nullptr;        // the recovery copy on disk is already the older state; write the current one soon
    recoveryOwned = true;
    setStatus ("Recovered " + name + ". It is not saved yet: use Save to Recordings to keep it.", Severity::warning);
}

void AudioEditorPage::autosaveTick()
{
    if (recovery == nullptr)
        return;
    if (autosaver != nullptr)
    {
        if (autosaver->isThreadRunning())
            return;
        if (autosaver->error.isNotEmpty())
        {
            lastAutosaved = nullptr;        // try again at the next interval
            if (! autosaveFailedNotified)
            {
                autosaveFailedNotified = true;
                setStatus ("Automatic backup failed, so a crash now would lose unsaved edits: " + autosaver->error
                               + " Save your work with Save to Recordings.", Severity::warning);
            }
        }
        else if (autosaveFailedNotified)
        {
            autosaveFailedNotified = false;
            setStatus ("Automatic backup works again.", Severity::info);
        }
        autosaver.reset();
    }
    if (! autosaveOn || ! edit.hasClip())
        return;
    if (hasUnsavedWork())
    {
        if (edit.audio() == lastAutosaved || juce::Time::getMillisecondCounter() - lastAutosaveTime < (juce::uint32) autosaveMs)
            return;
        if (! recoveryOwned && recovery->pending().has_value())
        {
            // a session from an earlier run is still waiting to be restored: never overwrite it silently
            if (! autosavePausedNotified)
            {
                autosavePausedNotified = true;
                setStatus ("Automatic backup is paused: an earlier unsaved session is waiting in My Projects. Restore or discard it there, or save your work yourself.", Severity::warning);
            }
            lastAutosaveTime = juce::Time::getMillisecondCounter();
            return;
        }
        autosavePausedNotified = false;
        lastAutosaved = edit.audio();
        recoveryOwned = true;
        lastAutosaveTime = juce::Time::getMillisecondCounter();
        autosaver = std::make_unique<AutosaveWorker> (*recovery, lastAutosaved, edit.sampleRate(), edit.name());
        autosaver->startThread();
    }
    else if (recoveryOwned)
    {
        recovery->clear();          // everything was saved (or discarded on purpose): nothing left to recover
        lastAutosaved = nullptr;
        recoveryOwned = false;
    }
}

AudioEditorPage::~AudioEditorPage()
{
    stopTimer();
    if (autosaver != nullptr)
        autosaver->stopThread (15000);
    autosaver.reset();
    effectCancel = true;
    if (effectWorker != nullptr)
        effectWorker->stopThread (15000);
    effectWorker.reset();
    scrollBar.removeListener (this);
    clipPlayer.detach();
}

// ---------------------------------------------------------------------------------------------------------------
void AudioEditorPage::paint (juce::Graphics& g) { g.fillAll (background); }
void AudioEditorPage::resized() { viewport.setBounds (getLocalBounds()); layoutCanvas(); }

void AudioEditorPage::layoutCanvas()
{
    const int viewW = juce::jmax (320, viewport.getMaximumVisibleWidth());
    const int margin = viewW < 800 ? 20 : 32;
    const int w = juce::jmin (1000, viewW - margin * 2);
    const int x0 = margin, pad = 20, gap = 14, btnH = 36, head = 14 + 22 + 8;

    cards.clear();
    int y = 28;
    headerBounds = { x0, y, w, 60 };
    y += 74;
    auto beginCard = [&] (const juce::String& step, const juce::String& title, int height)
    {
        cards.push_back ({ { x0, y, w, height }, step, title });
        return juce::Rectangle<int> (x0 + pad, y + head, w - pad * 2, height - head - 16);
    };
    // lays out buttons left to right in a row, wrapping is avoided by giving each its width
    auto rowOf = [] (juce::Rectangle<int> row, std::initializer_list<std::pair<juce::Component*, int>> items)
    {
        for (auto& [c, width] : items)
        {
            c->setBounds (row.removeFromLeft (width));
            row.removeFromLeft (8);
        }
    };

    {   // 1 - file
        const int h = head + btnH + 10 + 22 + 6 + 20 + 16;
        auto r = beginCard ("1", "Audio file", h);
        auto row = r.removeFromTop (btnH);
        openButton.setBounds (row.removeFromLeft (160));
        row.removeFromLeft (10);
        recentBox.setBounds (row.removeFromLeft (juce::jmin (320, row.getWidth())));
        r.removeFromTop (10);
        fileLabel.setBounds (r.removeFromTop (22));
        r.removeFromTop (6);
        hint.setBounds (r.removeFromTop (20));
        y += h + gap;
    }
    {   // 2 - waveform
        const int h = head + btnH + 8 + 200 + 4 + 14 + 8 + 22 + 8 + btnH + 16;
        auto r = beginCard ("2", "Waveform", h);
        rowOf (r.removeFromTop (btnH), { { &zoomInButton, 90 }, { &zoomOutButton, 100 }, { &fitButton, 90 }, { &zoomSelButton, 150 } });
        r.removeFromTop (8);
        waveform.setBounds (r.removeFromTop (200));
        r.removeFromTop (4);
        scrollBar.setBounds (r.removeFromTop (14));
        r.removeFromTop (8);
        auto info = r.removeFromTop (22);
        peakLabel.setBounds (info.removeFromRight (juce::jmin (330, info.getWidth() / 2)));
        cursorLabel.setBounds (info);
        r.removeFromTop (8);
        rowOf (r.removeFromTop (btnH), { { &playButton, 100 }, { &playSelButton, 140 }, { &stopButton, 90 } });
        y += h + gap;
    }
    {   // 3 - edit
        const int h = head + btnH + 8 + btnH + 8 + 32 + 4 + 32 + 4 + 32 + 16;
        auto r = beginCard ("3", "Edit", h);
        rowOf (r.removeFromTop (btnH), { { &undoButton, 80 }, { &redoButton, 80 }, { &cutButton, 70 }, { &copyButton, 70 }, { &pasteButton, 80 },
                                         { &deleteButton, 80 }, { &trimButton, 150 }, { &silenceButton, 90 }, { &reverseButton, 90 } });
        r.removeFromTop (8);
        rowOf (r.removeFromTop (btnH), { { &fadeInButton, 90 }, { &fadeOutButton, 90 }, { &shapeBox, 190 } });
        r.removeFromTop (8);
        const int labelW = 120, btnW = 130;
        auto a = r.removeFromTop (32);
        gainLabel.setBounds (a.removeFromLeft (labelW)); gainButton.setBounds (a.removeFromRight (btnW)); a.removeFromRight (8); gainSlider.setBounds (a);
        r.removeFromTop (4);
        a = r.removeFromTop (32);
        normLabel.setBounds (a.removeFromLeft (labelW)); normButton.setBounds (a.removeFromRight (btnW)); a.removeFromRight (8); normSlider.setBounds (a);
        r.removeFromTop (4);
        a = r.removeFromTop (32);
        silenceLabel.setBounds (a.removeFromLeft (labelW)); insertButton.setBounds (a.removeFromRight (btnW)); a.removeFromRight (8); silenceSlider.setBounds (a);
        y += h + gap;
    }
    {   // 4 - effects
        const int h = head + 34 + 6 + 32 + 8 + 22 + 16;
        auto r = beginCard ("4", "Voice effect on the selection", h);
        auto a = r.removeFromTop (34);
        effectLabel.setBounds (a.removeFromLeft (110));
        presetBox.setBounds (a.removeFromLeft (juce::jmin (300, a.getWidth())));
        r.removeFromTop (6);
        a = r.removeFromTop (32);
        intensityLabel.setBounds (a.removeFromLeft (110));
        effectCancelButton.setBounds (a.removeFromRight (100)); a.removeFromRight (8);
        effectButton.setBounds (a.removeFromRight (140)); a.removeFromRight (8);
        intensitySlider.setBounds (a);
        r.removeFromTop (8);
        progressBar.setBounds (r.removeFromTop (22));
        y += h + gap;
    }
    {   // 5 - save
        const int h = head + btnH + 8 + btnH + 10 + 22 + 6 + 40 + 16;
        auto r = beginCard ("5", "Save", h);
        rowOf (r.removeFromTop (btnH), { { &saveButton, 180 }, { &exportButton, 140 }, { &exportSelButton, 180 } });
        r.removeFromTop (8);
        rowOf (r.removeFromTop (btnH), { { &splitButton, 150 }, { &folderButton, 200 } });
        r.removeFromTop (10);
        saveLabel.setBounds (r.removeFromTop (22));
        r.removeFromTop (6);
        statusLabel.setBounds (r);
        y += h;
    }
    y += 28;
    if (canvas->getWidth() != viewW || canvas->getHeight() != y)
        canvas->setSize (viewW, y);
}

// ---------------------------------------------------------------------------------------------------------------
juce::String AudioEditorPage::formatTime (double s)
{
    s = juce::jmax (0.0, s);
    const int m = (int) (s / 60.0);
    return juce::String (m) + ":" + juce::String (s - m * 60.0, 2).paddedLeft ('0', 5);
}

juce::String AudioEditorPage::baseName() const { return edit.name().isNotEmpty() ? edit.name() : juce::String ("Edited audio"); }

void AudioEditorPage::setStatus (const juce::String& t, Severity s)
{
    status = t;
    statusLevel = s;
    statusLabel.setText (t, juce::dontSendNotification);
    statusLabel.setColour (juce::Label::textColourId, colourFor (s));
    statusLabel.setTooltip (t);
}

bool AudioEditorPage::isButtonEnabled (const juce::String& name) const
{
    const std::pair<const char*, const juce::Button*> all[] = {
        { "open", &openButton }, { "play", &playButton }, { "playSelection", &playSelButton }, { "stop", &stopButton }, { "undo", &undoButton },
        { "redo", &redoButton }, { "cut", &cutButton }, { "copy", &copyButton }, { "paste", &pasteButton }, { "delete", &deleteButton },
        { "trim", &trimButton }, { "silence", &silenceButton }, { "reverse", &reverseButton }, { "fadeIn", &fadeInButton }, { "fadeOut", &fadeOutButton },
        { "gain", &gainButton }, { "normalise", &normButton }, { "insert", &insertButton }, { "effect", &effectButton }, { "cancelEffect", &effectCancelButton },
        { "save", &saveButton }, { "export", &exportButton }, { "exportSelection", &exportSelButton }, { "split", &splitButton } };
    for (auto& [n, b] : all)
        if (name == n)
            return b->isEnabled();
    return false;
}

void AudioEditorPage::refreshControls()
{
    const bool has = edit.hasClip(), busy = isBusy(), sel = waveform.hasSelection();
    const bool free = has && ! busy;
    const auto cur = waveform.cursor();
    for (auto* b : { &zoomInButton, &zoomOutButton, &fitButton })
        b->setEnabled (has);
    zoomSelButton.setEnabled (has && sel);
    playButton.setEnabled (has);
    playButton.setButtonText (clipPlayer.isPlaying() ? "Pause" : "Play");
    playSelButton.setEnabled (has && sel);
    stopButton.setEnabled (has && (clipPlayer.isPlaying() || clipPlayer.position() > 0.0));
    undoButton.setEnabled (free && edit.canUndo());
    redoButton.setEnabled (free && edit.canRedo());
    undoButton.setTooltip (edit.canUndo() ? "Undo: " + edit.undoLabel() + " (Ctrl+Z)" : "Nothing to undo");
    redoButton.setTooltip (edit.canRedo() ? "Redo: " + edit.redoLabel() + " (Ctrl+Y)" : "Nothing to redo");
    for (auto* b : { &cutButton, &deleteButton, &trimButton, &silenceButton })
        b->setEnabled (free && sel);
    copyButton.setEnabled (free && sel);
    pasteButton.setEnabled (free && hasClipboard());
    for (auto* b : { &reverseButton, &fadeInButton, &fadeOutButton, &gainButton, &normButton, &insertButton, &effectButton })
        b->setEnabled (free);
    for (auto* c : { (juce::Component*) &shapeBox, (juce::Component*) &gainSlider, (juce::Component*) &normSlider, (juce::Component*) &silenceSlider,
                     (juce::Component*) &presetBox, (juce::Component*) &intensitySlider })
        c->setEnabled (free);
    effectCancelButton.setEnabled (busy);
    saveButton.setEnabled (free);
    exportButton.setEnabled (free);
    exportSelButton.setEnabled (free && sel);
    splitButton.setEnabled (free && cur > 0 && cur < edit.numSamples());
    openButton.setEnabled (! busy);
    recentBox.setEnabled (! busy);
    effectButton.setTooltip (sel ? "Run this voice effect on the selection" : "Run this voice effect on the whole clip (nothing is selected)");
    saveButton.setTooltip (edit.isModified() ? "Save the edited audio as a new file in Recordings" : "Save a copy of the audio into Recordings");
    folderButton.setTooltip (settings.recordingsDirectory().getFullPathName());

    const double rate = juce::jmax (1.0, edit.sampleRate());
    juce::String text;
    if (has)
    {
        text = "Cursor " + formatTime ((double) cur / rate);
        if (sel)
        {
            const auto r = waveform.selection();
            text += "   |   Selection " + formatTime ((double) r.start / rate) + " to " + formatTime ((double) r.end / rate) + " (" + juce::String ((double) r.length() / rate, 2) + " s)";
        }
        text += "   |   Length " + formatTime (edit.seconds());
        const float p = edit.peak();
        peakLabel.setText (p > 1.0f ? "Peak above 0 dB: will clip when saved" : "Peak " + juce::String (juce::Decibels::gainToDecibels (p, -100.0f), 1) + " dB", juce::dontSendNotification);
        peakLabel.setColour (juce::Label::textColourId, p > 1.0f ? error : inkDim);
    }
    else
        peakLabel.setText ({}, juce::dontSendNotification);
    cursorLabel.setText (text, juce::dontSendNotification);
}

void AudioEditorPage::updateScrollBar()
{
    const double total = (double) juce::jmax<juce::int64> (1, edit.numSamples());
    scrollBar.setRangeLimits (0.0, total);
    scrollBar.setCurrentRange (waveform.viewStart(), waveform.viewLength(), juce::dontSendNotification);
    scrollBar.setEnabled (edit.hasClip() && waveform.viewLength() < total);
}

void AudioEditorPage::scrollBarMoved (juce::ScrollBar*, double start) { waveform.setView (start, waveform.viewLength()); }

void AudioEditorPage::refreshClip (bool keepView)
{
    waveform.setClip (edit.audio(), edit.sampleRate(), keepView);
    clipPlayer.setClip (edit.audio(), edit.sampleRate());
    fileLabel.setText (edit.hasClip() ? baseName() + (edit.isModified() ? "  (edited, not saved)" : "") + "   |   " + formatTime (edit.seconds())
                                            + "   |   " + juce::String (edit.sampleRate() / 1000.0, 1) + " kHz, mono"
                                      : juce::String ("No audio loaded"), juce::dontSendNotification);
    updateScrollBar();
    refreshControls();
}

SampleRange AudioEditorPage::rangeOrAll() const
{
    const auto s = waveform.selection();
    return s.isEmpty() ? SampleRange { 0, edit.numSamples() } : s;
}

// ---------------------------------------------------------------------------------------------------------------
// opening
// ---------------------------------------------------------------------------------------------------------------
juce::Array<juce::File> AudioEditorPage::recentRecordings() const
{
    auto files = settings.recordingsDirectory().findChildFiles (juce::File::findFiles, false, "*.wav");
    struct Newest { static int compareElements (const juce::File& a, const juce::File& b) { const auto ta = a.getLastModificationTime().toMilliseconds(), tb = b.getLastModificationTime().toMilliseconds(); return tb < ta ? -1 : tb > ta ? 1 : 0; } } newest;
    files.sort (newest);
    while (files.size() > 30)
        files.removeLast();
    return files;
}

juce::String AudioEditorPage::openFile (const juce::File& f)
{
    if (isBusy())
        return "Wait for the running effect to finish, or cancel it.";
    auto r = clipio::load (f);
    if (! r.clip.has_value())
    {
        const auto msg = r.error.isNotEmpty() ? r.error : "That file could not be opened.";
        setStatus (msg, Severity::problem);
        return msg;
    }
    openClip (std::move (r.clip->audio), r.clip->sampleRate, r.clip->name);
    return {};
}

void AudioEditorPage::openClip (juce::AudioBuffer<float> mono, double sampleRate, const juce::String& name)
{
    clipPlayer.stop();
    stopAtSeconds = -1.0;
    edit.load (std::move (mono), sampleRate, name);
    recoveredUnsaved = false;
    clipboard.setSize (0, 0);
    refreshClip (false);
    setStatus ("Opened " + name + ". Drag over the waveform to select a part.", Severity::good);
}

void AudioEditorPage::requestOpen()
{
    auto choose = [safe = juce::Component::SafePointer<AudioEditorPage> (this)]
    {
        if (safe == nullptr) return;
        safe->chooser = std::make_unique<juce::FileChooser> ("Open audio", safe->settings.recordingsDirectory(), "*.wav;*.aif;*.aiff;*.flac;*.ogg");
        safe->chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                    [safe] (const juce::FileChooser& fc) { if (safe != nullptr && ! fc.getResults().isEmpty()) safe->openFile (fc.getResult()); });
    };
    if (hasUnsavedWork())
        juce::AlertWindow::showAsync (juce::MessageBoxOptions::makeOptionsOkCancel (juce::MessageBoxIconType::WarningIcon, "Unsaved edits",
                                          "Opening another file discards your unsaved edits. Save them first if you want to keep them.", "Open anyway", "Cancel", this),
                                      [choose] (int result) { if (result == 1) choose(); });
    else
        choose();
}

bool AudioEditorPage::isInterestedInFileDrag (const juce::StringArray& files)
{
    return files.size() == 1 && ! isBusy();
}

void AudioEditorPage::filesDropped (const juce::StringArray& files, int, int)
{
    if (files.size() == 1)
        openFile (juce::File (files[0]));
}

// ---------------------------------------------------------------------------------------------------------------
// selection
// ---------------------------------------------------------------------------------------------------------------
void AudioEditorPage::setSelection (SampleRange r) { waveform.setSelection (r); refreshControls(); }
void AudioEditorPage::selectAll() { if (edit.hasClip()) setSelection ({ 0, edit.numSamples() }); }
void AudioEditorPage::setCursor (juce::int64 s)
{
    waveform.setCursor (s);
    clipPlayer.setPosition ((double) waveform.cursor() / juce::jmax (1.0, edit.sampleRate()));
    refreshControls();
}

// ---------------------------------------------------------------------------------------------------------------
// edits
// ---------------------------------------------------------------------------------------------------------------
juce::String AudioEditorPage::finishEdit (const juce::Result& r, const juce::String& okMessage)
{
    if (r.failed())
    {
        setStatus (r.getErrorMessage(), Severity::problem);
        return r.getErrorMessage();
    }
    refreshClip (true);
    const float p = edit.peak();
    setStatus (p > 1.0f ? okMessage + " Warning: the audio now goes above 0 dB and will clip when saved. Lower the volume or normalise." : okMessage,
               p > 1.0f ? Severity::warning : Severity::good);
    return {};
}

#define AMM_NEED_FREE \
    if (! edit.hasClip()) { setStatus ("Open an audio file first.", Severity::problem); return "Open an audio file first."; } \
    if (isBusy()) { return "Wait for the running effect to finish, or cancel it."; } \
    clipPlayer.pause();

juce::String AudioEditorPage::deleteSelection()
{
    AMM_NEED_FREE
    const auto r = selectionOrNone();
    const auto res = edit.deleteRange (r);
    const auto err = finishEdit (res, "Deleted " + juce::String ((double) r.length() / edit.sampleRate(), 2) + " s.");
    if (err.isEmpty()) { waveform.setSelection ({}); setCursor (r.start); }
    return err;
}

juce::String AudioEditorPage::copySelection()
{
    if (! edit.hasClip()) return "Open an audio file first.";
    const auto r = selectionOrNone();
    if (r.isEmpty()) { const juce::String m = "Select part of the audio first (drag over the waveform)."; setStatus (m, Severity::problem); return m; }
    clipboard = edit.copy (r);
    clipboardRate = edit.sampleRate();
    refreshControls();
    setStatus ("Copied " + juce::String ((double) r.length() / edit.sampleRate(), 2) + " s.", Severity::good);
    return {};
}

juce::String AudioEditorPage::cutSelection()
{
    AMM_NEED_FREE
    const auto r = selectionOrNone();
    if (r.isEmpty()) { const juce::String m = "Select part of the audio first (drag over the waveform)."; setStatus (m, Severity::problem); return m; }
    auto piece = edit.copy (r);
    const auto res = edit.deleteRange (r);
    if (res.wasOk())
    {
        clipboard = std::move (piece);
        clipboardRate = edit.sampleRate();
    }
    const auto err = finishEdit (res, "Cut " + juce::String ((double) r.length() / edit.sampleRate(), 2) + " s to the clipboard.");
    if (err.isEmpty()) { waveform.setSelection ({}); setCursor (r.start); }
    return err;
}

juce::String AudioEditorPage::pasteAtCursor()
{
    AMM_NEED_FREE
    const auto at = waveform.cursor();
    const auto res = edit.paste (at, clipboard, clipboardRate);
    const auto err = finishEdit (res, "Pasted at the cursor.");
    if (err.isEmpty())
    {
        const auto n = (juce::int64) std::llround ((double) clipboard.getNumSamples() * edit.sampleRate() / clipboardRate);
        waveform.setSelection ({ at, at + n });
        setCursor (at);
    }
    return err;
}

juce::String AudioEditorPage::trimToSelection()
{
    AMM_NEED_FREE
    const auto res = edit.keepOnly (selectionOrNone());
    const auto err = finishEdit (res, "Trimmed: only the selection is kept.");
    if (err.isEmpty()) { waveform.setSelection ({}); waveform.zoomToFit(); setCursor (0); }
    return err;
}

juce::String AudioEditorPage::silenceSelection()
{
    AMM_NEED_FREE
    return finishEdit (edit.silence (selectionOrNone()), "The selection is now silent.");
}

juce::String AudioEditorPage::fadeIn (FadeShape s)
{
    AMM_NEED_FREE
    return finishEdit (edit.fade (rangeOrAll(), true, s), "Fade in applied.");
}

juce::String AudioEditorPage::fadeOut (FadeShape s)
{
    AMM_NEED_FREE
    return finishEdit (edit.fade (rangeOrAll(), false, s), "Fade out applied.");
}

juce::String AudioEditorPage::applyGain (float dB)
{
    AMM_NEED_FREE
    return finishEdit (edit.gain (rangeOrAll(), dB), "Volume changed by " + juce::String (dB, 1) + " dB.");
}

juce::String AudioEditorPage::normalise (float target)
{
    AMM_NEED_FREE
    return finishEdit (edit.normalize (rangeOrAll(), target), "Normalised to " + juce::String (target, 1) + " dB.");
}

juce::String AudioEditorPage::reverseSelection()
{
    AMM_NEED_FREE
    return finishEdit (edit.reverse (rangeOrAll()), "Reversed.");
}

juce::String AudioEditorPage::insertSilenceAtCursor (double seconds)
{
    AMM_NEED_FREE
    if (! std::isfinite (seconds) || seconds <= 0.0)
    {
        const juce::String m = "Enter a length greater than zero.";
        setStatus (m, Severity::problem);
        return m;
    }
    const auto at = waveform.cursor();
    const auto n = (juce::int64) std::llround (seconds * edit.sampleRate());
    const auto err = finishEdit (edit.insertSilence (at, n), "Inserted " + juce::String (seconds, 2) + " s of silence at the cursor.");
    if (err.isEmpty()) waveform.setSelection ({ at, at + n });
    return err;
}

bool AudioEditorPage::undo()
{
    if (isBusy() || ! edit.canUndo()) return false;
    clipPlayer.pause();
    const auto label = edit.undoLabel();
    edit.undo();
    refreshClip (true);
    setStatus ("Undid: " + label + ".", Severity::info);
    return true;
}

bool AudioEditorPage::redo()
{
    if (isBusy() || ! edit.canRedo()) return false;
    clipPlayer.pause();
    const auto label = edit.redoLabel();
    edit.redo();
    refreshClip (true);
    setStatus ("Redid: " + label + ".", Severity::info);
    return true;
}

// ---------------------------------------------------------------------------------------------------------------
// effects on a selection
// ---------------------------------------------------------------------------------------------------------------
bool AudioEditorPage::applyEffect (const juce::String& presetId, float intensity)
{
    if (! edit.hasClip() || isBusy())
        return false;
    const auto* preset = presets::findById (presetId);
    if (preset == nullptr)
    {
        setStatus ("Unknown voice effect.", Severity::problem);
        return false;
    }
    clipPlayer.pause();
    const auto range = rangeOrAll();
    if (range.length() < 64)
    {
        setStatus ("The selection is too short for a voice effect.", Severity::problem);
        return false;
    }
    effectCancel = false;
    effectProgress = 0.0;
    const auto name = preset->name;
    setStatus ("Applying " + name + "...", Severity::info);
    effectWorker = std::make_unique<EffectWorker> (edit.copy (range), edit.sampleRate(), preset->atIntensity (juce::jlimit (0.0f, 1.0f, std::isfinite (intensity) ? intensity : 1.0f)),
        effectCancel,
        [safe = juce::Component::SafePointer<AudioEditorPage> (this), range, name, this] (ProcessedAudio r)
        {
            const bool cancelled = r.cancelled;
            juce::MessageManager::callAsync ([safe, range, name, cancelled, r = std::move (r)]() mutable
            {
                if (safe != nullptr)
                    safe->effectFinished (std::move (r), range, name, cancelled);
            });
        });
    effectWorker->startThread();
    refreshControls();
    return true;
}

void AudioEditorPage::cancelEffect()
{
    if (isBusy())
    {
        effectCancel = true;
        setStatus ("Cancelling...", Severity::info);
    }
}

void AudioEditorPage::effectFinished (ProcessedAudio r, SampleRange range, juce::String name, bool cancelled)
{
    if (effectWorker != nullptr)
    {
        effectWorker->stopThread (5000);
        effectWorker.reset();
    }
    effectProgress = 1.0;
    if (cancelled)
        setStatus ("Cancelled. The audio was not changed.", Severity::info);
    else
    {
        // the result may carry a reverb/delay tail: only the selected length is used
        juce::AudioBuffer<float> same (1, (int) range.length());
        same.clear();
        same.copyFrom (0, 0, r.audio, 0, 0, juce::jmin (same.getNumSamples(), r.audio.getNumSamples()));
        finishEdit (edit.replace (range, same, "Effect: " + name), name + " applied to " + juce::String ((double) range.length() / edit.sampleRate(), 2) + " s. Echo and reverb tails are cut at the end of the selection.");
        waveform.setSelection (range);
    }
    refreshControls();
}

// ---------------------------------------------------------------------------------------------------------------
// saving
// ---------------------------------------------------------------------------------------------------------------
juce::Result AudioEditorPage::exportWav (const juce::File& file)
{
    if (! edit.hasClip())
        return juce::Result::fail ("There is no audio to save.");
    if (isBusy())
        return juce::Result::fail ("Wait for the running effect to finish.");
    const auto target = clipio::withExportExtension (file);
    const auto r = clipio::writeAudio (target, *edit.audio(), edit.sampleRate(), settings.mp3Kbps());
    saveLabel.setText (r.wasOk() ? "Saved: " + target.getFullPathName() : "Could not save: " + r.getErrorMessage(), juce::dontSendNotification);
    saveLabel.setColour (juce::Label::textColourId, r.wasOk() ? ok : error);
    // An MP3 is a lossy copy for sharing, so it does not count as saving the edit: the unsaved-work warning and the
    // recovery copy stay until a WAV is saved.
    if (r.wasOk() && ! target.hasFileExtension ("mp3")) { edit.markSaved(); recoveredUnsaved = false; refreshClip (true); }
    return r;
}

juce::Result AudioEditorPage::exportSelection (const juce::File& file)
{
    if (! edit.hasClip())
        return juce::Result::fail ("There is no audio to save.");
    const auto r = selectionOrNone();
    if (r.isEmpty())
        return juce::Result::fail ("Select part of the audio first (drag over the waveform).");
    const auto piece = edit.copy (r);
    const auto target = clipio::withExportExtension (file);
    const auto res = clipio::writeAudio (target, piece, edit.sampleRate(), settings.mp3Kbps());
    saveLabel.setText (res.wasOk() ? "Saved the selection: " + target.getFullPathName() : "Could not save: " + res.getErrorMessage(), juce::dontSendNotification);
    saveLabel.setColour (juce::Label::textColourId, res.wasOk() ? ok : error);
    return res;
}

juce::Result AudioEditorPage::saveToRecordings (juce::File* savedAs)
{
    const auto base = baseName() + (edit.isModified() ? " (edited) " : " copy ") + juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H-%M-%S");
    const auto file = clipio::uniqueFile (settings.recordingsDirectory(), clipio::safeName (base));
    const auto r = exportWav (file);
    if (r.wasOk() && savedAs != nullptr)
        *savedAs = file;
    if (r.wasOk())
        setStatus ("Saved a new file; the original was not changed.", Severity::good);
    return r;
}

juce::Result AudioEditorPage::splitAtCursor (std::vector<juce::File>* written)
{
    if (! edit.hasClip())
        return juce::Result::fail ("There is no audio to split.");
    const auto at = waveform.cursor();
    if (at <= 0 || at >= edit.numSamples())
        return juce::Result::fail ("Click inside the waveform to place the cursor where you want to split.");
    const auto dir = settings.recordingsDirectory();
    const auto base = clipio::safeName (baseName());
    const auto a = clipio::uniqueFile (dir, base + " - part 1");
    const auto first = edit.copy ({ 0, at });
    auto r = clipio::writeWav (a, first, edit.sampleRate(), 24);
    if (r.failed())
        return r;
    const auto b = clipio::uniqueFile (dir, base + " - part 2");
    const auto second = edit.copy ({ at, edit.numSamples() });
    r = clipio::writeWav (b, second, edit.sampleRate(), 24);
    if (r.failed())
    {
        a.deleteFile();                       // never leave half of a split behind
        return r;
    }
    if (written != nullptr)
        *written = { a, b };
    saveLabel.setText ("Split into " + a.getFileName() + " and " + b.getFileName(), juce::dontSendNotification);
    saveLabel.setColour (juce::Label::textColourId, ok);
    setStatus ("Saved two files. The clip in the editor is unchanged.", Severity::good);
    return juce::Result::ok();
}

void AudioEditorPage::chooseExport (bool selectionOnly)
{
    if (! edit.hasClip())
        return;
    const auto suggested = settings.recordingsDirectory().getChildFile (clipio::safeName (baseName() + (selectionOnly ? " (selection)" : " (edited)")) + ".wav");
    chooser = std::make_unique<juce::FileChooser> (selectionOnly ? "Export selection" : "Export audio", suggested, clipio::exportPattern());
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                          [safe = juce::Component::SafePointer<AudioEditorPage> (this), selectionOnly] (const juce::FileChooser& fc)
                          {
                              if (safe == nullptr || fc.getResults().isEmpty()) return;
                              selectionOnly ? safe->exportSelection (fc.getResult()) : safe->exportWav (fc.getResult());
                          });
}

// ---------------------------------------------------------------------------------------------------------------
// playback and housekeeping
// ---------------------------------------------------------------------------------------------------------------
void AudioEditorPage::play()
{
    if (! edit.hasClip()) return;
    stopAtSeconds = -1.0;
    const double rate = edit.sampleRate();
    double pos = (double) waveform.cursor() / rate;
    if (pos >= edit.seconds() - 0.01) pos = 0.0;
    clipPlayer.setPosition (pos);
    clipPlayer.play();
    refreshControls();
}

void AudioEditorPage::playSelection()
{
    if (! edit.hasClip() || ! waveform.hasSelection()) return;
    const double rate = edit.sampleRate();
    const auto s = waveform.selection();
    clipPlayer.setPosition ((double) s.start / rate);
    stopAtSeconds = (double) s.end / rate;
    clipPlayer.play();
    refreshControls();
}

void AudioEditorPage::pause() { clipPlayer.pause(); stopAtSeconds = -1.0; refreshControls(); }

void AudioEditorPage::stop()
{
    clipPlayer.stop();
    stopAtSeconds = -1.0;
    waveform.setCursor (0);
    waveform.ensureVisible (0);
    refreshControls();
}

void AudioEditorPage::visibilityChanged()
{
    if (isVisible())
    {
        recentBox.clear (juce::dontSendNotification);
        int id = 1;
        for (const auto& f : recentRecordings())
            recentBox.addItem (f.getFileNameWithoutExtension(), id++);
    }
    else
    {
        clipPlayer.pause();       // leaving the page silences playback; a running effect continues
        refreshControls();
    }
}

bool AudioEditorPage::keyPressed (const juce::KeyPress& k)
{
    const bool cmd = k.getModifiers().isCommandDown() || k.getModifiers().isCtrlDown();
    if (k == juce::KeyPress::spaceKey) { clipPlayer.isPlaying() ? pause() : play(); return true; }
    if (k == juce::KeyPress::deleteKey || k == juce::KeyPress::backspaceKey) { deleteSelection(); return true; }
    if (cmd)
    {
        const auto c = juce::CharacterFunctions::toLowerCase (k.getTextCharacter());
        if (c == 'z') { if (k.getModifiers().isShiftDown()) redo(); else undo(); return true; }
        if (c == 'y') { redo(); return true; }
        if (c == 'x') { cutSelection(); return true; }
        if (c == 'c') { copySelection(); return true; }
        if (c == 'v') { pasteAtCursor(); return true; }
        if (c == 'a') { selectAll(); return true; }
    }
    if (k.getTextCharacter() == '+' || k.getTextCharacter() == '=') { zoomIn(); return true; }
    if (k.getTextCharacter() == '-') { zoomOut(); return true; }
    return false;
}

void AudioEditorPage::timerCallback()
{
    autosaveTick();
    if (effectWorker != nullptr)
        effectProgress = (double) effectWorker->progress.load();

    if (edit.hasClip())
    {
        const double rate = edit.sampleRate();
        const bool playing = clipPlayer.isPlaying();
        if (playing)
        {
            const double pos = clipPlayer.position();
            if (stopAtSeconds >= 0.0 && pos >= stopAtSeconds)
            {
                clipPlayer.pause();
                waveform.setCursor ((juce::int64) std::llround (stopAtSeconds * rate));
                stopAtSeconds = -1.0;
            }
            else
            {
                waveform.setCursor ((juce::int64) std::llround (pos * rate));
                waveform.ensureVisible (waveform.cursor());
            }
        }
        else if (clipPlayer.hasFinished() && wasPlaying)
        {
            clipPlayer.stop();
            waveform.setCursor (0);
        }
        if (playing != wasPlaying)
            refreshControls();
        else if (playing)
            refreshControls();
        wasPlaying = clipPlayer.isPlaying();
    }
}
}
