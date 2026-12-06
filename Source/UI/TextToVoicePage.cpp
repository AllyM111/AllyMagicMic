#include "TextToVoicePage.h"

namespace amm
{
using namespace theme;

struct TextToVoicePage::Canvas : public juce::Component
{
    explicit Canvas (TextToVoicePage& o) : owner (o) {}
    void resized() override { owner.layoutCanvas(); }
    void paint (juce::Graphics& g) override
    {
        auto h = owner.headerBounds;
        g.setColour (ink);
        g.setFont (font (26.0f, true));
        g.drawText (infoFor (Page::TextToVoice).title, h.removeFromTop (36), juce::Justification::centredLeft);
        g.setColour (inkDim);
        g.setFont (font (14.0f));
        g.drawText ("Turn a script into narration with an offline voice. Nothing leaves this computer.", h.removeFromTop (24), juce::Justification::centredLeft, true);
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
    TextToVoicePage& owner;
};

class TextToVoicePage::Worker : public juce::Thread
{
public:
    Worker (SpeechRenderer& r, RenderJob j, std::atomic<bool>& c, std::function<void (RenderResult)> done)
        : juce::Thread ("Text to voice"), renderer (r), job (std::move (j)), cancel (c), onDone (std::move (done)) {}

    void run() override
    {
        auto r = renderer.render (job, cancel, [this] (float p) { progress.store (p); });
        onDone (std::move (r));
    }

    std::atomic<float> progress { 0.0f };

private:
    SpeechRenderer& renderer;
    RenderJob job;
    std::atomic<bool>& cancel;
    std::function<void (RenderResult)> onDone;
};

static juce::Colour colourFor (TextToVoicePage::Severity s)
{
    switch (s)
    {
        case TextToVoicePage::Severity::good:    return ok;
        case TextToVoicePage::Severity::warning: return warn;
        case TextToVoicePage::Severity::problem: return error;
        case TextToVoicePage::Severity::info:    break;
    }
    return inkDim;
}

TextToVoicePage::TextToVoicePage (AudioDeviceService& a, AppSettings& s, const SpeechEngine& e)
    : audio (a), settings (s), engine (e), renderer (e)
{
    setTitle ("Text to Voice");
    voiceList = engine.voices();
    std::sort (voiceList.begin(), voiceList.end(), [] (const SpeechVoice& x, const SpeechVoice& y) { return x.name.compareIgnoreCase (y.name) < 0; });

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
    auto styleSlider = [] (juce::Slider& sl, double lo, double hi, double step, const juce::String& suffix, double value, const juce::String& tip)
    {
        sl.setSliderStyle (juce::Slider::LinearHorizontal);
        sl.setTextBoxStyle (juce::Slider::TextBoxRight, false, 84, 24);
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

    // 1 - script
    canvas->addAndMakeVisible (editor);
    editor.setMultiLine (true, true);
    editor.setReturnKeyStartsNewLine (true);
    editor.setTabKeyUsedAsCharacter (false);
    editor.setScrollbarsShown (true);
    editor.setFont (font (16.0f));
    editor.setTitle ("Script");
    editor.setTextToShowWhenEmpty ("Type or paste your script here. A blank line starts a new paragraph.", inkDim);
    editor.setColour (juce::TextEditor::backgroundColourId, charcoal);
    editor.setColour (juce::TextEditor::textColourId, ink);
    editor.setColour (juce::TextEditor::outlineColourId, border);
    editor.setColour (juce::TextEditor::focusedOutlineColourId, accent);
    editor.setColour (juce::TextEditor::highlightColourId, accent.withAlpha (0.4f));
    editor.setIndents (10, 8);
    editor.onTextChange = [this] { scriptEdited(); };
    label (counts, 13.0f, inkDim);
    canvas->addAndMakeVisible (clearButton);
    clearButton.onClick = [this] { setScript ({}); };
    label (engineLabel, 12.5f, inkDim, false, juce::Justification::centredRight);

    // 2 - voice
    label (voiceLabel, 13.5f, ink, true);   voiceLabel.setText ("Voice", juce::dontSendNotification);
    label (styleLabel, 13.5f, ink, true);   styleLabel.setText ("Style", juce::dontSendNotification);
    label (paragraphLabel, 13.5f, ink, true); paragraphLabel.setText ("This paragraph", juce::dontSendNotification);
    canvas->addAndMakeVisible (voiceBox);
    canvas->addAndMakeVisible (styleBox);
    canvas->addAndMakeVisible (paragraphVoiceBox);
    voiceBox.setTitle ("Voice");
    int preferred = 1, id = 1;
    for (const auto& v : voiceList)
    {
        voiceBox.addItem (v.name + "  [" + v.language + "]", id);
        if (v.language == "en-us") preferred = id;
        ++id;
    }
    voiceBox.setSelectedId (voiceList.empty() ? 0 : preferred, juce::dontSendNotification);
    voiceId = voiceList.empty() ? juce::String() : voiceList[(size_t) preferred - 1].id;
    voiceBox.onChange = [this] { const int i = voiceBox.getSelectedId(); if (i >= 1) setVoice (voiceList[(size_t) i - 1].id); };
    styleBox.addItem ("Natural (the voice as is)", 1);
    styleBox.addItem ("Lower, male-sounding", 2);
    styleBox.addItem ("Higher, female-sounding", 3);
    styleBox.setSelectedId (1, juce::dontSendNotification);
    styleBox.setTitle ("Voice style");
    styleBox.setTooltip ("A variation of the same voice. It reshapes the sound; it is not a different recorded speaker.");
    styleBox.onChange = [this] { setVoiceStyle (styleBox.getSelectedId() - 1); };
    paragraphVoiceBox.addItem ("Same as the voice above", 1);
    id = 2;
    for (const auto& v : voiceList)
        paragraphVoiceBox.addItem (v.name + "  [" + v.language + "]", id++);
    paragraphVoiceBox.setSelectedId (1, juce::dontSendNotification);
    paragraphVoiceBox.setTitle ("Voice for the paragraph at the cursor");
    paragraphVoiceBox.setTooltip ("Give the paragraph where the cursor is its own voice");
    paragraphVoiceBox.onChange = [this]
    {
        const int i = paragraphVoiceBox.getSelectedId();
        setParagraphVoice (caretParagraph(), i <= 1 ? juce::String() : voiceList[(size_t) i - 2].id);
    };

    label (speedLabel, 13.5f, ink, true);  speedLabel.setText ("Speed", juce::dontSendNotification);
    label (pitchLabel, 13.5f, ink, true);  pitchLabel.setText ("Pitch", juce::dontSendNotification);
    label (volumeLabel, 13.5f, ink, true); volumeLabel.setText ("Volume", juce::dontSendNotification);
    label (sentencePauseLabel, 13.5f, ink, true);  sentencePauseLabel.setText ("Sentence pause", juce::dontSendNotification);
    label (paragraphPauseLabel, 13.5f, ink, true); paragraphPauseLabel.setText ("Paragraph pause", juce::dontSendNotification);
    for (auto* sl : { &speedSlider, &pitchSlider, &volumeSlider, &sentencePauseSlider, &paragraphPauseSlider })
        canvas->addAndMakeVisible (*sl);
    styleSlider (speedSlider, SpeechSettings::minSpeed, SpeechSettings::maxSpeed, 1.0, " wpm", 160.0, "Words per minute. Natural speech is about 150 to 170.");
    styleSlider (pitchSlider, 0.0, 99.0, 1.0, "", 50.0, "Voice pitch. 50 is the voice's own pitch.");
    styleSlider (volumeSlider, 0.0, 200.0, 1.0, " %", 100.0, "Loudness of the generated speech. The saved file is not limited, so keep it below clipping.");
    styleSlider (sentencePauseSlider, 0.0, 3.0, 0.05, " s", 0.35, "Silence after each sentence");
    styleSlider (paragraphPauseSlider, 0.0, 6.0, 0.05, " s", 0.9, "Silence between paragraphs");
    speedSlider.setTitle ("Speed"); pitchSlider.setTitle ("Pitch"); volumeSlider.setTitle ("Volume");
    sentencePauseSlider.setTitle ("Sentence pause"); paragraphPauseSlider.setTitle ("Paragraph pause");
    speedSlider.onValueChange = [this] { setSpeed ((float) speedSlider.getValue()); };
    pitchSlider.onValueChange = [this] { setPitch ((float) pitchSlider.getValue()); };
    volumeSlider.onValueChange = [this] { setVolume ((float) volumeSlider.getValue()); };
    sentencePauseSlider.onValueChange = [this] { setPauses ((float) sentencePauseSlider.getValue(), pauseSettings.paragraph); };
    paragraphPauseSlider.onValueChange = [this] { setPauses (pauseSettings.sentence, (float) paragraphPauseSlider.getValue()); };
    canvas->addAndMakeVisible (resetButton);
    resetButton.onClick = [this] { resetSettings(); };

    // 3 - generate
    canvas->addAndMakeVisible (generateButton);
    generateButton.getProperties().set ("primary", true);
    generateButton.onClick = [this] { generate(); };
    canvas->addAndMakeVisible (previewButton);
    previewButton.onClick = [this] { previewSentence(); };
    previewButton.setTooltip ("Speak only the sentence at the cursor, to try a voice quickly");
    canvas->addAndMakeVisible (cancelButton);
    cancelButton.onClick = [this] { cancel(); };
    canvas->addAndMakeVisible (progressBar_);
    progressBar_.setColour (juce::ProgressBar::foregroundColourId, accent);
    progressBar_.setColour (juce::ProgressBar::backgroundColourId, charcoal);
    progressBar_.setPercentageDisplay (true);
    label (statusLabel, 13.5f, inkDim);

    // 4 - result
    canvas->addAndMakeVisible (waveform);
    waveform.setEmptyMessage ("Your narration appears here after you generate it");
    waveform.onSeek = [this] (double t) { clipPlayer.setPosition (t); waveform.setPlayhead (t); };
    canvas->addAndMakeVisible (playButton);
    playButton.onClick = [this]
    {
        if (showingPreview && result != nullptr)
        {
            clipPlayer.stop();
            setPlayable (result, resultSampleRate);
        }
        if (clipPlayer.isPlaying()) clipPlayer.pause(); else clipPlayer.play();
        refreshControls();
    };
    canvas->addAndMakeVisible (stopButton);
    stopButton.onClick = [this] { clipPlayer.stop(); refreshControls(); };
    label (timeLabel, 13.0f, inkDim, false, juce::Justification::centredRight);
    canvas->addAndMakeVisible (saveButton);
    saveButton.onClick = [this] { saveToRecordings(); };
    canvas->addAndMakeVisible (exportButton);
    exportButton.onClick = [this]
    {
        if (result == nullptr) return;
        const auto name = clipio::safeName (parsed.sentences.empty() ? juce::String ("Narration") : "Narration - " + parsed.sentences.front().text.substring (0, 30).trim());
        chooser = std::make_unique<juce::FileChooser> ("Export narration", settings.recordingsDirectory().getChildFile (name + ".wav"), clipio::exportPattern());
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                              [safe = juce::Component::SafePointer<TextToVoicePage> (this)] (const juce::FileChooser& fc)
                              { if (safe != nullptr && ! fc.getResults().isEmpty()) safe->exportWav (fc.getResult()); });
    };
    canvas->addAndMakeVisible (folderButton);
    folderButton.onClick = [this] { const auto d = settings.recordingsDirectory(); d.createDirectory(); d.revealToUser(); };
    label (exportLabel, 13.0f, inkDim);
    label (mp3Note, 12.5f, inkDim);
    mp3Note.setText (clipio::mp3NoteText (settings.mp3Kbps()), juce::dontSendNotification);

    clipPlayer.attach (audio.manager());
    scriptEdited();
    if (! engine.isAvailable())
        setStatus (engine.unavailableReason(), Severity::problem);
    else
        setStatus ("Type a script, then press Generate narration.", Severity::info);
    engineLabel.setText (engine.isAvailable() ? "Engine: " + engine.engineName() + " (offline)" : "No speech engine", juce::dontSendNotification);
    refreshControls();
    startTimerHz (30);
}

TextToVoicePage::~TextToVoicePage()
{
    stopTimer();
    cancelFlag = true;
    if (worker != nullptr)
        worker->stopThread (15000);
    worker.reset();
    clipPlayer.detach();
}

// ---------------------------------------------------------------------------------------------------------------
void TextToVoicePage::resized()
{
    viewport.setBounds (getLocalBounds());
    layoutCanvas();
}

void TextToVoicePage::paint (juce::Graphics& g) { g.fillAll (background); }

void TextToVoicePage::layoutCanvas()
{
    const int viewW = juce::jmax (320, viewport.getMaximumVisibleWidth());
    const int margin = viewW < 800 ? 20 : 32;
    const int w = juce::jmin (960, viewW - margin * 2);
    const int x0 = margin, pad = 20, gap = 14, btnH = 38, head = 14 + 22 + 8;
    const bool narrow = w < 620;

    cards.clear();
    int y = 28;
    headerBounds = { x0, y, w, 60 };
    y += 74;
    auto beginCard = [&] (const juce::String& step, const juce::String& title, int height)
    {
        cards.push_back ({ { x0, y, w, height }, step, title });
        return juce::Rectangle<int> (x0 + pad, y + head, w - pad * 2, height - head - 16);
    };

    {   // 1 - script
        const int h = head + 220 + 8 + 28 + 16;
        auto r = beginCard ("1", "Script", h);
        editor.setBounds (r.removeFromTop (220));
        r.removeFromTop (8);
        auto row = r.removeFromTop (28);
        clearButton.setBounds (row.removeFromRight (120));
        engineLabel.setBounds (row.removeFromRight (juce::jmin (260, row.getWidth() / 2)));
        counts.setBounds (row);
        y += h + gap;
    }
    {   // 2 - voice
        const int rows = 3 + 5;
        const int h = head + 3 * 36 + 5 * 34 + (narrow ? 0 : 0) + 10 + btnH + 16;
        juce::ignoreUnused (rows);
        auto r = beginCard ("2", "Voice and delivery", h);
        const int labelW = 130;
        auto row = [&] (int height) { auto b = r.removeFromTop (height); r.removeFromTop (4); return b; };
        auto a = row (32); voiceLabel.setBounds (a.removeFromLeft (labelW)); voiceBox.setBounds (a);
        a = row (32); styleLabel.setBounds (a.removeFromLeft (labelW)); styleBox.setBounds (a);
        a = row (32); paragraphLabel.setBounds (a.removeFromLeft (labelW)); paragraphVoiceBox.setBounds (a);
        a = row (30); speedLabel.setBounds (a.removeFromLeft (labelW)); speedSlider.setBounds (a);
        a = row (30); pitchLabel.setBounds (a.removeFromLeft (labelW)); pitchSlider.setBounds (a);
        a = row (30); volumeLabel.setBounds (a.removeFromLeft (labelW)); volumeSlider.setBounds (a);
        a = row (30); sentencePauseLabel.setBounds (a.removeFromLeft (labelW)); sentencePauseSlider.setBounds (a);
        a = row (30); paragraphPauseLabel.setBounds (a.removeFromLeft (labelW)); paragraphPauseSlider.setBounds (a);
        r.removeFromTop (6);
        resetButton.setBounds (r.removeFromTop (btnH).removeFromLeft (190));
        y += h + gap;
    }
    {   // 3 - generate
        const int h = head + btnH + 10 + 22 + 8 + 40 + 16;
        auto r = beginCard ("3", "Generate", h);
        auto row = r.removeFromTop (btnH);
        generateButton.setBounds (row.removeFromLeft (200));
        row.removeFromLeft (10);
        previewButton.setBounds (row.removeFromLeft (190));
        row.removeFromLeft (10);
        cancelButton.setBounds (row.removeFromLeft (110));
        r.removeFromTop (10);
        progressBar_.setBounds (r.removeFromTop (22));
        r.removeFromTop (8);
        statusLabel.setBounds (r);
        y += h + gap;
    }
    {   // 4 - result
        const int h = head + 140 + 10 + btnH + 10 + 24 + 22 + 16;
        auto r = beginCard ("4", "Narration", h);
        waveform.setBounds (r.removeFromTop (140));
        r.removeFromTop (10);
        auto row = r.removeFromTop (btnH);
        playButton.setBounds (row.removeFromLeft (110));
        row.removeFromLeft (10);
        stopButton.setBounds (row.removeFromLeft (90));
        timeLabel.setBounds (row);
        r.removeFromTop (10);
        row = r.removeFromTop (btnH);
        saveButton.setBounds (row.removeFromLeft (180));
        row.removeFromLeft (10);
        exportButton.setBounds (row.removeFromLeft (140));
        row.removeFromLeft (10);
        folderButton.setBounds (row.removeFromLeft (200));
        exportLabel.setBounds (r.removeFromTop (24).translated (0, 10));
        mp3Note.setBounds (r.translated (0, 12).removeFromTop (22));
        y += h + btnH + 10 + gap;
    }
    y += 28;
    if (canvas->getWidth() != viewW || canvas->getHeight() != y)
        canvas->setSize (viewW, y);
}

// ---------------------------------------------------------------------------------------------------------------
juce::String TextToVoicePage::formatTime (double s)
{
    s = juce::jmax (0.0, s);
    const int m = (int) (s / 60.0);
    return juce::String (m) + ":" + juce::String (s - m * 60.0, 1).paddedLeft ('0', 4);
}

void TextToVoicePage::setStatus (const juce::String& t, Severity s)
{
    status = t;
    statusLevel = s;
    statusLabel.setText (t, juce::dontSendNotification);
    statusLabel.setColour (juce::Label::textColourId, colourFor (s));
    statusLabel.setTooltip (t);
}

bool TextToVoicePage::isButtonEnabled (const juce::String& name) const
{
    const juce::Button* b = name == "generate" ? &generateButton : name == "preview" ? &previewButton : name == "cancel" ? &cancelButton
                          : name == "play" ? &playButton : name == "stop" ? &stopButton : name == "save" ? &saveButton
                          : name == "export" ? &exportButton : nullptr;
    return b != nullptr && b->isEnabled();
}

juce::String TextToVoicePage::effectiveVoice() const { return engine.styledVoiceId (voiceId, style); }

int TextToVoicePage::caretParagraph() const
{
    return parsed.paragraphAt (editor.getCaretPosition());
}

juce::String TextToVoicePage::paragraphVoice (int p) const
{
    const auto it = paragraphVoices.find (p);
    return it == paragraphVoices.end() ? juce::String() : it->second;
}

void TextToVoicePage::refreshControls()
{
    const bool avail = engine.isAvailable(), busy = isBusy(), hasText = ! parsed.sentences.empty();
    const bool current = result != nullptr && resultIsCurrent();

    generateButton.setEnabled (avail && hasText && ! busy);
    generateButton.setTooltip (! avail ? engine.unavailableReason() : ! hasText ? "Type some text first" : busy ? "Wait for the current job" : "Speak the whole script");
    previewButton.setEnabled (avail && hasText && ! busy);
    cancelButton.setEnabled (busy);
    for (auto* c : { (juce::Component*) &voiceBox, (juce::Component*) &styleBox, (juce::Component*) &paragraphVoiceBox, (juce::Component*) &speedSlider,
                     (juce::Component*) &pitchSlider, (juce::Component*) &volumeSlider, (juce::Component*) &sentencePauseSlider,
                     (juce::Component*) &paragraphPauseSlider, (juce::Component*) &resetButton })
        c->setEnabled (avail);
    paragraphVoiceBox.setEnabled (avail && hasText);

    const bool playable = clipPlayer.length() > 0.0 || result != nullptr;
    playButton.setEnabled (playable);
    playButton.setButtonText (clipPlayer.isPlaying() ? "Pause" : "Play");
    stopButton.setEnabled (playable && (clipPlayer.isPlaying() || clipPlayer.position() > 0.0));
    saveButton.setEnabled (current);
    exportButton.setEnabled (current);
    saveButton.setTooltip (current ? "Save into your Recordings folder" : result != nullptr ? "The script or settings changed: generate again to save" : "Generate the narration first");
    exportButton.setTooltip (saveButton.getTooltip());
    folderButton.setTooltip (settings.recordingsDirectory().getFullPathName());
    if (result != nullptr && ! current && ! busy)
        exportLabel.setText ("The script or settings changed after this narration was generated.", juce::dontSendNotification);
    else if (result == nullptr)
        exportLabel.setText ({}, juce::dontSendNotification);
    exportLabel.setColour (juce::Label::textColourId, result != nullptr && ! current ? warn : inkDim);
}

// ---------------------------------------------------------------------------------------------------------------
// editing
// ---------------------------------------------------------------------------------------------------------------
void TextToVoicePage::setScript (const juce::String& t)
{
    editor.setText (t, false);       // JUCE reports changes asynchronously, so update the page state right now
    scriptEdited();
}

void TextToVoicePage::scriptEdited()
{
    parsed = Script::parse (editor.getText());
    for (auto it = paragraphVoices.begin(); it != paragraphVoices.end();)
        it = it->first >= parsed.numParagraphs ? paragraphVoices.erase (it) : std::next (it);
    counts.setText (juce::String (parsed.counts.words) + (parsed.counts.words == 1 ? " word" : " words") + "   |   "
                        + juce::String (parsed.counts.sentences) + (parsed.counts.sentences == 1 ? " sentence" : " sentences") + "   |   "
                        + juce::String (parsed.counts.paragraphs) + (parsed.counts.paragraphs == 1 ? " paragraph" : " paragraphs") + "   |   "
                        + juce::String (parsed.counts.characters) + " characters",
                    juce::dontSendNotification);
    lastCaretParagraph = -2;
    touched();
}

void TextToVoicePage::setVoice (const juce::String& id)
{
    for (size_t i = 0; i < voiceList.size(); ++i)
        if (voiceList[i].id == id)
        {
            voiceId = id;
            voiceBox.setSelectedId ((int) i + 1, juce::dontSendNotification);
            touched();
            return;
        }
}

void TextToVoicePage::setVoiceStyle (int s)
{
    style = juce::jlimit (0, 2, s);
    styleBox.setSelectedId (style + 1, juce::dontSendNotification);
    touched();
}

void TextToVoicePage::setSpeed (float v)
{
    speechSettings.speed = v; speechSettings = speechSettings.clamped();
    speedSlider.setValue (speechSettings.speed, juce::dontSendNotification);
    touched();
}
void TextToVoicePage::setPitch (float v)
{
    speechSettings.pitch = v; speechSettings = speechSettings.clamped();
    pitchSlider.setValue (speechSettings.pitch, juce::dontSendNotification);
    touched();
}
void TextToVoicePage::setVolume (float v)
{
    speechSettings.volume = v; speechSettings = speechSettings.clamped();
    volumeSlider.setValue (speechSettings.volume, juce::dontSendNotification);
    touched();
}
void TextToVoicePage::setPauses (float s, float p)
{
    pauseSettings = PauseSettings { s, p }.clamped();
    sentencePauseSlider.setValue (pauseSettings.sentence, juce::dontSendNotification);
    paragraphPauseSlider.setValue (pauseSettings.paragraph, juce::dontSendNotification);
    touched();
}

void TextToVoicePage::setParagraphVoice (int paragraph, const juce::String& id)
{
    if (paragraph < 0)
        return;
    if (id.isEmpty())
        paragraphVoices.erase (paragraph);
    else
        paragraphVoices[paragraph] = id;
    lastCaretParagraph = -2;
    touched();
}

void TextToVoicePage::resetSettings()
{
    speechSettings = {};
    pauseSettings = {};
    style = 0;
    paragraphVoices.clear();
    speedSlider.setValue (speechSettings.speed, juce::dontSendNotification);
    pitchSlider.setValue (speechSettings.pitch, juce::dontSendNotification);
    volumeSlider.setValue (speechSettings.volume, juce::dontSendNotification);
    sentencePauseSlider.setValue (pauseSettings.sentence, juce::dontSendNotification);
    paragraphPauseSlider.setValue (pauseSettings.paragraph, juce::dontSendNotification);
    styleBox.setSelectedId (1, juce::dontSendNotification);
    lastCaretParagraph = -2;
    touched();
}

// ---------------------------------------------------------------------------------------------------------------
// speaking
// ---------------------------------------------------------------------------------------------------------------
RenderJob TextToVoicePage::makeJob (const Script& s) const
{
    RenderJob job;
    job.script = s;
    job.defaultVoice = effectiveVoice();
    for (const auto& [p, v] : paragraphVoices)
        job.paragraphVoices[p] = engine.styledVoiceId (v, style);
    job.speech = speechSettings;
    job.pauses = pauseSettings;
    return job;
}

bool TextToVoicePage::generate()
{
    if (isBusy() || ! engine.isAvailable() || parsed.sentences.empty())
    {
        if (! engine.isAvailable()) setStatus (engine.unavailableReason(), Severity::problem);
        else if (parsed.sentences.empty()) setStatus ("The script is empty. Type or paste some text first.", Severity::warning);
        return false;
    }
    startJob (makeJob (parsed), false);
    return true;
}

bool TextToVoicePage::previewSentence (int caret)
{
    if (isBusy() || ! engine.isAvailable() || parsed.sentences.empty())
    {
        if (parsed.sentences.empty()) setStatus ("The script is empty. Type or paste some text first.", Severity::warning);
        return false;
    }
    const int idx = parsed.sentenceAt (caret < 0 ? editor.getCaretPosition() : caret);
    Script one;
    one.sentences.push_back (parsed.sentences[(size_t) idx]);
    one.numParagraphs = parsed.numParagraphs;
    startJob (makeJob (one), true);
    return true;
}

void TextToVoicePage::startJob (RenderJob job, bool isPreview)
{
    clipPlayer.pause();
    cancelFlag = false;
    progressBar = 0.0;
    const auto stamp = settingsStamp;
    setStatus (isPreview ? "Speaking the sentence..." : "Generating narration (" + juce::String (parsed.counts.sentences) + " sentences)...", Severity::info);
    worker = std::make_unique<Worker> (renderer, std::move (job), cancelFlag,
        [safe = juce::Component::SafePointer<TextToVoicePage> (this), isPreview, stamp] (RenderResult r)
        {
            juce::MessageManager::callAsync ([safe, isPreview, stamp, r = std::move (r)]() mutable
            {
                if (safe != nullptr)
                    safe->jobFinished (std::move (r), isPreview, stamp);
            });
        });
    worker->startThread();
    refreshControls();
}

void TextToVoicePage::cancel()
{
    if (isBusy())
    {
        cancelFlag = true;
        setStatus ("Cancelling...", Severity::info);
    }
}

void TextToVoicePage::setPlayable (std::shared_ptr<const juce::AudioBuffer<float>> audioBuffer, double rate)
{
    clipPlayer.setClip (audioBuffer, rate);
    waveform.setClip (audioBuffer, rate);
    waveform.setPlayhead (0.0);
}

void TextToVoicePage::jobFinished (RenderResult r, bool isPreview, juce::int64 stamp)
{
    if (worker != nullptr)
    {
        worker->stopThread (5000);
        worker.reset();
    }
    progressBar = 1.0;
    if (r.cancelled)
    {
        setStatus ("Cancelled. Nothing was changed.", Severity::info);
    }
    else if (! r.ok())
    {
        setStatus (r.error.isNotEmpty() ? r.error : "No audio was produced.", Severity::problem);
    }
    else
    {
        lastSynthesised = r.synthesised;
        lastReused = r.reused;
        auto buffer = std::make_shared<juce::AudioBuffer<float>> (std::move (r.audio));
        if (isPreview)
        {
            showingPreview = true;
            setPlayable (buffer, r.sampleRate);
            clipPlayer.play();
            setStatus ("Played one sentence. Press Generate narration for the whole script.", Severity::good);
        }
        else
        {
            result = buffer;
            resultSampleRate = r.sampleRate;
            resultStamp = stamp;
            showingPreview = false;
            setPlayable (result, resultSampleRate);
            const double secs = buffer->getNumSamples() / r.sampleRate;
            juce::String msg = "Done: " + formatTime (secs) + " of narration";
            msg += r.reused > 0 ? " (" + juce::String (r.synthesised) + " sentences spoken, " + juce::String (r.reused) + " reused)." : ".";
            const bool stale = stamp != settingsStamp;
            setStatus (stale ? msg + " The script or settings changed meanwhile: generate again before saving." : msg, stale ? Severity::warning : Severity::good);
        }
    }
    refreshControls();
}

// ---------------------------------------------------------------------------------------------------------------
// saving
// ---------------------------------------------------------------------------------------------------------------
juce::Result TextToVoicePage::exportWav (const juce::File& file)
{
    if (result == nullptr)
        return juce::Result::fail ("There is no narration yet. Generate it first.");
    if (! resultIsCurrent())
    {
        const auto msg = juce::String ("The script or settings changed after this narration was generated. Generate it again before saving.");
        exportLabel.setText (msg, juce::dontSendNotification);
        return juce::Result::fail (msg);
    }
    const auto target = clipio::withExportExtension (file);
    target.getParentDirectory().createDirectory();
    const auto r = clipio::writeAudio (target, *result, resultSampleRate, settings.mp3Kbps());
    if (r.wasOk())
    {
        exportLabel.setText ("Saved: " + target.getFullPathName(), juce::dontSendNotification);
        exportLabel.setColour (juce::Label::textColourId, ok);
    }
    else
    {
        exportLabel.setText ("Could not save: " + r.getErrorMessage(), juce::dontSendNotification);
        exportLabel.setColour (juce::Label::textColourId, error);
    }
    return r;
}

juce::Result TextToVoicePage::saveToRecordings (juce::File* savedAs)
{
    juce::String words;
    if (! parsed.sentences.empty())
        words = clipio::safeName (parsed.sentences.front().text.substring (0, 30).trim());
    const auto base = "Narration " + juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H-%M-%S") + (words.isNotEmpty() ? " - " + words : juce::String());
    const auto file = clipio::uniqueFile (settings.recordingsDirectory(), base);
    const auto r = exportWav (file);
    if (r.wasOk() && savedAs != nullptr)
        *savedAs = file;
    return r;
}

// ---------------------------------------------------------------------------------------------------------------
void TextToVoicePage::visibilityChanged()
{
    if (isVisible())
        mp3Note.setText (clipio::mp3NoteText (settings.mp3Kbps()), juce::dontSendNotification);
    if (! isVisible())
    {
        clipPlayer.pause();       // leaving the page silences playback; a running job continues
        refreshControls();
    }
}

void TextToVoicePage::timerCallback()
{
    if (worker != nullptr)
    {
        progressBar = (double) worker->progress.load();
        progressValue = (float) progressBar;
    }
    const int cp = caretParagraph();
    if (cp != lastCaretParagraph)
    {
        lastCaretParagraph = cp;
        const auto v = paragraphVoice (cp);
        int sel = 1;
        for (size_t i = 0; i < voiceList.size() && v.isNotEmpty(); ++i)
            if (voiceList[i].id == v) sel = (int) i + 2;
        paragraphVoiceBox.setSelectedId (sel, juce::dontSendNotification);
        paragraphLabel.setText (cp >= 0 ? "Paragraph " + juce::String (cp + 1) : juce::String ("This paragraph"), juce::dontSendNotification);
    }
    if (clipPlayer.length() > 0.0)
    {
        const double pos = clipPlayer.position();
        waveform.setPlayhead (pos);
        timeLabel.setText (formatTime (pos) + " / " + formatTime (clipPlayer.length()) + (showingPreview ? "   one sentence" : ""), juce::dontSendNotification);
        if (clipPlayer.hasFinished() && ! clipPlayer.isPlaying() && playButton.getButtonText() == "Pause")
        {
            clipPlayer.stop();
            refreshControls();
        }
    }
    else
        timeLabel.setText ({}, juce::dontSendNotification);
}
}
