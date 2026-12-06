#include "LiveMicrophonePage.h"

namespace amm
{
using namespace theme;

struct LiveMicrophonePage::Canvas : public juce::Component
{
    explicit Canvas (LiveMicrophonePage& o) : owner (o) {}
    void resized() override { owner.layoutCanvas(); }
    void paint (juce::Graphics& g) override
    {
        auto h = owner.headerBounds;
        g.setColour (ink);
        g.setFont (font (26.0f, true));
        g.drawText (infoFor (Page::LiveMicrophone).title, h.removeFromTop (36), juce::Justification::centredLeft);
        g.setColour (inkDim);
        g.setFont (font (14.0f));
        g.drawText ("Hear your voice through the effects in real time and record it. Everything stays on this computer.",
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
    LiveMicrophonePage& owner;
};

LiveMicrophonePage::LiveMicrophonePage (AudioDeviceService& a, AppSettings& s) : audio (a), settings (s)
{
    setTitle ("Live Microphone");
    preset = presets::findById (presets::defaultId);
    panels.resize ((size_t) numEffects);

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
    auto styleSlider = [] (juce::Slider& sl, double lo, double hi, double step, const juce::String& suffix, double value)
    {
        sl.setSliderStyle (juce::Slider::LinearHorizontal);
        sl.setTextBoxStyle (juce::Slider::TextBoxRight, false, 72, 24);
        sl.setRange (lo, hi, step);
        sl.setValue (value, juce::dontSendNotification);
        sl.setTextValueSuffix (suffix);
        sl.setColour (juce::Slider::trackColourId, accent);
        sl.setColour (juce::Slider::thumbColourId, accentSoft);
        sl.setColour (juce::Slider::backgroundColourId, panelRaised);
        sl.setColour (juce::Slider::textBoxTextColourId, ink);
        sl.setColour (juce::Slider::textBoxBackgroundColourId, charcoal);
        sl.setColour (juce::Slider::textBoxOutlineColourId, border);
    };

    // 1 - microphone
    canvas->addAndMakeVisible (liveButton);
    liveButton.getProperties().set ("primary", true);
    liveButton.onClick = [this] { live.running() ? stopLive() : (void) startLive(); };
    canvas->addAndMakeVisible (monitorButton);
    monitorButton.setClickingTogglesState (true);
    monitorButton.onClick = [this] { setMonitor (monitorButton.getToggleState()); };
    canvas->addAndMakeVisible (muteButton);
    muteButton.setClickingTogglesState (true);
    muteButton.onClick = [this] { setMuted (muteButton.getToggleState()); };
    label (deviceLabel, 13.0f, inkDim);
    label (inLabel, 12.5f, inkDim);
    label (outLabel, 12.5f, inkDim);
    inLabel.setText ("Microphone", juce::dontSendNotification);
    outLabel.setText ("After effects", juce::dontSendNotification);
    canvas->addAndMakeVisible (inMeter);
    canvas->addAndMakeVisible (outMeter);
    label (gainLabel, 13.5f, ink, true);
    gainLabel.setText ("Mic gain", juce::dontSendNotification);
    label (volumeLabel, 13.5f, ink, true);
    volumeLabel.setText ("Monitor volume", juce::dontSendNotification);
    canvas->addAndMakeVisible (gainSlider);
    styleSlider (gainSlider, -24.0, 36.0, 0.5, " dB", 0.0);
    gainSlider.setTitle ("Microphone gain");
    gainSlider.setTooltip ("Raise or lower the microphone level. Keep the meter out of the red.");
    gainSlider.setDoubleClickReturnValue (true, 0.0);
    gainSlider.onValueChange = [this] { live.setInputGainDb ((float) gainSlider.getValue()); };
    canvas->addAndMakeVisible (volumeSlider);
    styleSlider (volumeSlider, 0.0, 100.0, 1.0, " %", 100.0);
    volumeSlider.setTitle ("Monitor volume");
    volumeSlider.setTooltip ("How loud you hear yourself. This does not change what is recorded.");
    volumeSlider.setDoubleClickReturnValue (true, 100.0);
    volumeSlider.onValueChange = [this] { live.setMonitorVolume ((float) volumeSlider.getValue() / 100.0f); };
    label (latencyLabel, 12.5f, inkDim);
    label (warningLabel, 13.0f, warn);
    label (statusLabel, 13.5f, inkDim);

    // 2 - scope
    canvas->addAndMakeVisible (scopeView);

    // 3 - record
    canvas->addAndMakeVisible (recordButton);
    recordButton.getProperties().set ("primary", true);
    recordButton.onClick = [this] { toggleRecording(); };
    canvas->addAndMakeVisible (dryToggle);
    dryToggle.setToggleState (true, juce::dontSendNotification);
    dryToggle.setColour (juce::ToggleButton::textColourId, ink);
    dryToggle.setColour (juce::ToggleButton::tickColourId, accent);
    dryToggle.setTooltip ("Saves a second file with your voice exactly as the microphone heard it, so you can process it again later");
    canvas->addAndMakeVisible (folderButton);
    folderButton.onClick = [this] { const auto d = settings.recordingsDirectory(); d.createDirectory(); d.revealToUser(); };
    label (elapsedLabel, 13.0f, inkDim, false, juce::Justification::centredRight);
    label (recordLabel, 13.0f, inkDim);

    // 4 - voice and effects
    for (const auto& p : presets::all())
    {
        auto b = std::make_unique<juce::TextButton> (p.name);
        b->setClickingTogglesState (true);
        b->setRadioGroupId (4301);
        b->setTitle ("Preset " + p.name);
        b->setTooltip (p.description);
        b->setToggleState (p.id == presets::defaultId, juce::dontSendNotification);
        const auto id = p.id;
        b->onClick = [this, id] { selectPreset (id); };
        canvas->addAndMakeVisible (*b);
        presetButtons.push_back (std::move (b));
    }
    label (presetDescription, 14.0f, ink);
    label (chainLabel, 12.5f, inkDim);
    canvas->addAndMakeVisible (resetChainButton);
    resetChainButton.setTooltip ("Switch every effect off and restore every parameter and the processing order to the defaults");
    resetChainButton.onClick = [this] { resetChain(); };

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
        if ((EffectId) i == EffectId::noiseReduction)
            continue;                        // whole-clip algorithm: offline only
        panels[(size_t) i] = std::make_unique<EffectPanel> ((EffectId) i, fx, cbs);
        canvas->addAndMakeVisible (*panels[(size_t) i]);
    }

    audio.manager().addAudioCallback (&live);
    audio.addChangeListener (this);
    applyPresetToChain();
    setStatus ("Press Start live to open the microphone. Nothing is heard or recorded until you do.", Severity::info);
    refreshText();
    refreshControls();
    startTimerHz (30);
}

LiveMicrophonePage::~LiveMicrophonePage()
{
    stopTimer();
    audio.removeChangeListener (this);
    live.setRunning (false);
    if (live.isRecording())
        live.stopRecording();
    audio.manager().removeAudioCallback (&live);
}

// ---------------------------------------------------------------------------------------------------------------
void LiveMicrophonePage::resized()
{
    viewport.setBounds (getLocalBounds());
    layoutCanvas();
}

EffectPanel* LiveMicrophonePage::effectPanel (EffectId id) { return panels[(size_t) indexOf (id)].get(); }

void LiveMicrophonePage::layoutCanvas()
{
    const int viewW = juce::jmax (320, viewport.getMaximumVisibleWidth());
    const int margin = viewW < 800 ? 20 : 32;
    const int w = juce::jmin (960, viewW - margin * 2);
    const int x0 = margin, pad = 20, gap = 14, btnH = 38;

    cards.clear();
    int y = 28;
    headerBounds = { x0, y, w, 60 };
    y += 74;

    auto beginCard = [&] (const juce::String& step, const juce::String& title, int height)
    {
        cards.push_back ({ { x0, y, w, height }, step, title });
        return juce::Rectangle<int> (x0 + pad, y + 14 + 22 + 8, w - pad * 2, height - 14 - 22 - 8 - 16);
    };

    // 1 - microphone
    {
        const int h = 14 + 22 + 8 + btnH + 10 + 18 + 22 + 6 + 22 + 10 + 30 + 4 + 30 + 10 + 20 + 6 + 40 + 16;
        auto r = beginCard ("1", "Microphone and monitoring", h);
        auto row = r.removeFromTop (btnH);
        liveButton.setBounds (row.removeFromLeft (150));
        row.removeFromLeft (10);
        monitorButton.setBounds (row.removeFromLeft (150));
        row.removeFromLeft (10);
        muteButton.setBounds (row.removeFromLeft (130));
        r.removeFromTop (10);
        deviceLabel.setBounds (r.removeFromTop (18));
        auto m1 = r.removeFromTop (22);
        inLabel.setBounds (m1.removeFromLeft (110));
        inMeter.setBounds (m1.reduced (0, 2));
        r.removeFromTop (6);
        auto m2 = r.removeFromTop (22);
        outLabel.setBounds (m2.removeFromLeft (110));
        outMeter.setBounds (m2.reduced (0, 2));
        r.removeFromTop (10);
        auto s1 = r.removeFromTop (30);
        gainLabel.setBounds (s1.removeFromLeft (110));
        gainSlider.setBounds (s1);
        r.removeFromTop (4);
        auto s2 = r.removeFromTop (30);
        volumeLabel.setBounds (s2.removeFromLeft (110));
        volumeSlider.setBounds (s2);
        r.removeFromTop (10);
        latencyLabel.setBounds (r.removeFromTop (20));
        r.removeFromTop (6);
        warningLabel.setBounds (r.removeFromTop (20));
        statusLabel.setBounds (r);
        y += h + gap;
    }

    // 2 - scope
    {
        auto r = beginCard ("2", "Your voice, after effects", 14 + 22 + 8 + 120 + 16);
        scopeView.setBounds (r);
        y += 14 + 22 + 8 + 120 + 16 + gap;
    }

    // 3 - record
    {
        const int h = 14 + 22 + 8 + btnH + 10 + 24 + 8 + 40 + 16;
        auto r = beginCard ("3", "Record", h);
        auto row = r.removeFromTop (btnH);
        recordButton.setBounds (row.removeFromLeft (170));
        row.removeFromLeft (10);
        folderButton.setBounds (row.removeFromLeft (210));
        elapsedLabel.setBounds (row);
        r.removeFromTop (10);
        dryToggle.setBounds (r.removeFromTop (24));
        r.removeFromTop (8);
        recordLabel.setBounds (r);
        y += h + gap;
    }

    // 4 - voice and effects
    {
        const int chipW = 148, chipGap = 10, chipH = 36, panelGap = 10;
        const int inner = w - pad * 2;
        const int perRow = juce::jmax (1, (inner + chipGap) / (chipW + chipGap));
        const int rows = ((int) presetButtons.size() + perRow - 1) / perRow;
        int panelsH = 0;
        for (auto id : fx.order)
            if (auto* p = effectPanel (id))
                panelsH += p->heightForWidth (inner) + panelGap;
        const int h = 14 + 22 + 8 + rows * (chipH + chipGap) + 24 + 6 + btnH + 8 + 36 + 8 + panelsH + 8;
        auto r = beginCard ("4", "Voice and effects (live)", h);
        for (size_t i = 0; i < presetButtons.size(); ++i)
        {
            const int row = (int) i / perRow, col = (int) i % perRow;
            presetButtons[i]->setBounds (r.getX() + col * (chipW + chipGap), r.getY() + row * (chipH + chipGap), chipW, chipH);
        }
        r.removeFromTop (rows * (chipH + chipGap));
        presetDescription.setBounds (r.removeFromTop (24));
        r.removeFromTop (6);
        resetChainButton.setBounds (r.removeFromTop (btnH).removeFromLeft (130));
        r.removeFromTop (8);
        chainLabel.setBounds (r.removeFromTop (36));
        r.removeFromTop (8);
        for (auto id : fx.order)
            if (auto* p = effectPanel (id))
            {
                p->setBounds (r.removeFromTop (p->heightForWidth (r.getWidth())));
                r.removeFromTop (panelGap);
            }
        y += h;
    }

    y += 28;
    if (canvas->getWidth() != viewW || canvas->getHeight() != y)
        canvas->setSize (viewW, y);
}

void LiveMicrophonePage::paint (juce::Graphics& g) { g.fillAll (background); }

// ---------------------------------------------------------------------------------------------------------------
juce::String LiveMicrophonePage::formatTime (double s)
{
    s = juce::jmax (0.0, s);
    const int m = (int) (s / 60.0);
    return juce::String (m) + ":" + juce::String (s - m * 60.0, 1).paddedLeft ('0', 4);
}

static juce::Colour colourFor (LiveMicrophonePage::Severity s)
{
    switch (s)
    {
        case LiveMicrophonePage::Severity::good:    return ok;
        case LiveMicrophonePage::Severity::warning: return warn;
        case LiveMicrophonePage::Severity::problem: return error;
        case LiveMicrophonePage::Severity::info:    break;
    }
    return inkDim;
}

void LiveMicrophonePage::setStatus (const juce::String& t, Severity s)
{
    status = t;
    statusLevel = s;
    statusLabel.setText (t, juce::dontSendNotification);
    statusLabel.setColour (juce::Label::textColourId, colourFor (s));
    statusLabel.setTooltip (t);
}

bool LiveMicrophonePage::isButtonEnabled (const juce::String& name) const
{
    const juce::Button* b = name == "live" ? &liveButton : name == "monitor" ? &monitorButton
                          : name == "mute" ? &muteButton : name == "record" ? &recordButton : nullptr;
    return b != nullptr && b->isEnabled();
}

void LiveMicrophonePage::refreshText()
{
    if (externalName.isNotEmpty())
        presetDescription.setText ("Voice from your library: " + externalName + (fx == externalFx ? "" : "  (modified)"), juce::dontSendNotification);
    else
        presetDescription.setText (preset->description + (customised ? "  (modified from the preset)" : ""), juce::dontSendNotification);

    juce::String note = "Chain (in order): " + fx.summary() + ".";
    const auto skipped = live.skippedEffects();
    if (preset->toEffects().isActive (EffectId::noiseReduction))
        note += "  Noise reduction in this preset is skipped live: it needs the whole recording, so use it in the Voice Changer.";
    else if (! skipped.isEmpty())
        note += "  Skipped live: " + skipped.joinIntoString (", ") + ".";
    chainLabel.setText (note, juce::dontSendNotification);
}

void LiveMicrophonePage::refreshControls()
{
    const bool running = live.running(), recording = live.isRecording();
    const auto st = audio.status();
    const bool canOpen = live.hasInput();

    liveButton.setButtonText (running ? "Stop live" : "Start live");
    liveButton.setEnabled (running || canOpen);
    liveButton.setTooltip (running ? (recording ? "Stops monitoring; a recording in progress continues until you stop it" : "Close the microphone")
                                   : canOpen ? "Open the microphone and start processing" : "No microphone detected. Connect one and check Windows sound settings.");

    const bool canMonitor = running && st.hasOutput();
    monitorButton.setEnabled (canMonitor);
    monitorButton.setToggleState (live.monitorEnabled(), juce::dontSendNotification);
    monitorButton.setTooltip (canMonitor ? "Hear yourself through the effects. Use headphones to avoid feedback."
                              : ! running ? "Start live first" : "No audio output device is available");

    muteButton.setEnabled (running);
    muteButton.setToggleState (live.muted(), juce::dontSendNotification);
    muteButton.setTooltip ("Silence the microphone: nothing is heard or recorded while muted");

    recordButton.setButtonText (recording ? "Stop recording" : "Record");
    recordButton.setEnabled (recording || (running && canOpen));
    recordButton.setTooltip (recording ? "Stop and save the recording" : ! running ? "Start live first" : "Record what you say, with the effects applied");
    dryToggle.setEnabled (! recording);
    folderButton.setTooltip (settings.recordingsDirectory().getFullPathName());
    resetChainButton.setEnabled (true);

    for (size_t i = 0; i < presetButtons.size(); ++i)
        presetButtons[i]->setToggleState (presets::all()[i].id == preset->id, juce::dontSendNotification);

    deviceLabel.setText (st.pillText() + (st.hasOutput() ? "   |   Output: " + st.outputName : "   |   No audio output"), juce::dontSendNotification);
    scopeView.setActive (running);
}

// ---------------------------------------------------------------------------------------------------------------
// live control
// ---------------------------------------------------------------------------------------------------------------
juce::String LiveMicrophonePage::startLive()
{
    if (! live.hasInput())
    {
        const juce::String msg = "No microphone detected. Connect one and check Windows sound settings, then try again.";
        setStatus (msg, Severity::problem);
        refreshControls();
        return msg;
    }
    live.clearFeedback();
    live.clearClip();
    inMeter.reset();
    outMeter.reset();
    pushSettings();
    live.setRunning (true);
    startedBefore = true;
    setStatus ("Live. The microphone is open. Turn on Hear myself to listen (headphones recommended).", Severity::good);
    refreshControls();
    return {};
}

void LiveMicrophonePage::stopLive()
{
    live.setRunning (false);                 // also switches the monitor off
    if (live.isRecording())
        setStatus ("Monitoring stopped. A recording is still running: press Stop recording to finish it.", Severity::warning);
    else
        setStatus ("Stopped. The microphone is closed.", Severity::info);
    refreshControls();
}

void LiveMicrophonePage::setMonitor (bool on)
{
    if (on && ! (live.running() && audio.status().hasOutput()))
    {
        refreshControls();
        return;
    }
    live.setMonitorEnabled (on);
    refreshControls();
}

void LiveMicrophonePage::setMuted (bool m)
{
    live.setMuted (m);
    refreshControls();
}

juce::String LiveMicrophonePage::toggleRecording()
{
    if (live.isRecording())
    {
        const auto take = live.stopRecording();
        juce::String msg = "Saved " + formatTime (take.seconds) + ": " + take.processed.getFullPathName();
        if (take.dry != juce::File())
            msg += "  and the unprocessed take " + take.dry.getFileName();
        Severity sev = Severity::good;
        if (take.interrupted)
        {
            msg = "The audio device changed, so recording stopped early. What was captured (" + formatTime (take.seconds) + ") was kept: " + take.processed.getFileName();
            sev = Severity::warning;
        }
        else if (take.droppedSamples > 0)
        {
            msg += "  Warning: the disk could not keep up and about " + juce::String ((double) take.droppedSamples / live.sampleRate(), 1) + " s is missing.";
            sev = Severity::warning;
        }
        recordStatus = msg;
        recordLabel.setText (msg, juce::dontSendNotification);
        recordLabel.setColour (juce::Label::textColourId, colourFor (sev));
        refreshControls();
        return {};
    }

    const auto base = "Live " + juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H-%M-%S") + " - " + preset->name + (customised ? " custom" : "");
    const auto dir = settings.recordingsDirectory();
    const auto processedFile = clipio::uniqueFile (dir, base);
    const auto dryFile = keepsDryTake() ? clipio::uniqueFile (dir, base + " (unprocessed)") : juce::File();
    const auto err = live.startRecording (processedFile, dryFile);
    if (err.isNotEmpty())
    {
        recordStatus = err;
        recordLabel.setText (err, juce::dontSendNotification);
        recordLabel.setColour (juce::Label::textColourId, error);
        refreshControls();
        return err;
    }
    recordStatus = "Recording...";
    recordLabel.setText ("Recording the processed voice" + juce::String (keepsDryTake() ? " and the unprocessed microphone" : "") + "...", juce::dontSendNotification);
    recordLabel.setColour (juce::Label::textColourId, inkDim);
    refreshControls();
    return {};
}

// ---------------------------------------------------------------------------------------------------------------
// effects chain
// ---------------------------------------------------------------------------------------------------------------
void LiveMicrophonePage::applyExternalEffects (const EffectsSettings& chain, const juce::String& name)
{
    fx = chain;
    fx.setEnabled (EffectId::noiseReduction, false);     // offline only
    externalFx = fx;
    externalName = name;
    soloId.reset();
    syncPanels();
    settingsChanged();
}

void LiveMicrophonePage::applyPresetToChain()
{
    externalName.clear();
    fx = preset->toEffects();
    fx.setEnabled (EffectId::noiseReduction, false);     // offline only
    soloId.reset();
    customised = false;
    syncPanels();
}

void LiveMicrophonePage::syncPanels()
{
    for (auto& p : panels)
        if (p != nullptr)
        {
            p->refresh();
            const int pos = fx.positionOf (p->id());
            p->setSolo (soloId == p->id());
            if (p->id() != EffectId::pitch)
                p->setMovable (pos > 1, pos < numEffects - 1);
        }
    auto reference = preset->toEffects();
    reference.setEnabled (EffectId::noiseReduction, false);
    customised = ! (fx == reference);
    refreshText();
}

void LiveMicrophonePage::selectPreset (const juce::String& id)
{
    if (const auto* p = presets::findById (id))
    {
        if (p == preset && ! customised)
            return;
        preset = p;
        applyPresetToChain();
        settingsChanged();
    }
}

void LiveMicrophonePage::setEffectParam (EffectId id, int param, float value)
{
    const auto before = fx.get (id, param);
    fx.set (id, param, value);
    if (juce::approximatelyEqual (before, fx.get (id, param)))
        return;
    syncPanels();
    settingsChanged();
}

void LiveMicrophonePage::setEffectEnabled (EffectId id, bool on)
{
    if (id == EffectId::noiseReduction || fx.state (id).enabled == on)
        return;
    fx.setEnabled (id, on);
    if (! on && soloId == id)
        soloId.reset();
    syncPanels();
    settingsChanged();
}

void LiveMicrophonePage::setEffectBypassed (EffectId id, bool b)
{
    if (fx.state (id).bypassed == b)
        return;
    fx.setBypassed (id, b);
    syncPanels();
    settingsChanged();
}

void LiveMicrophonePage::resetEffect (EffectId id) { fx.resetEffect (id); syncPanels(); settingsChanged(); }

void LiveMicrophonePage::resetChain()
{
    fx.resetAll();
    soloId.reset();
    syncPanels();
    layoutCanvas();
    settingsChanged();
}

void LiveMicrophonePage::moveEffect (EffectId id, int direction)
{
    if (! fx.move (id, direction))
        return;
    syncPanels();
    layoutCanvas();
    settingsChanged();
}

void LiveMicrophonePage::setSolo (std::optional<EffectId> id)
{
    if (id == soloId)
        return;
    soloId = id;
    syncPanels();
    settingsChanged();
}

void LiveMicrophonePage::settingsChanged()
{
    pushTicks = 2;           // ~60 ms: one update while a slider is dragged, not one per mouse move
    refreshControls();
}

void LiveMicrophonePage::pushSettings()
{
    auto e = soloId ? fx.onlyEffect (*soloId) : fx;
    e.setEnabled (EffectId::noiseReduction, false);
    live.setSettings (e);
    pushTicks = 0;
    refreshText();
}

// ---------------------------------------------------------------------------------------------------------------
void LiveMicrophonePage::visibilityChanged()
{
    if (isVisible())
        return;
    // Leaving the page: never leave the speakers live. The microphone closes too, unless a take is being recorded.
    live.setMonitorEnabled (false);
    if (! live.isRecording())
        live.setRunning (false);
    refreshControls();
}

void LiveMicrophonePage::changeListenerCallback (juce::ChangeBroadcaster*)
{
    if (live.isRecording() && ! live.hasInput())
        toggleRecording();      // the device went away: finalise what was captured
    if (live.running() && ! live.hasInput())
    {
        live.setRunning (false);
        setStatus ("The microphone was disconnected, so live processing stopped.", Severity::warning);
    }
    refreshControls();
}

void LiveMicrophonePage::timerCallback()
{
    live.service();
    if (pushTicks > 0 && --pushTicks == 0)
        pushSettings();

    const bool running = live.running();
    if (running)
    {
        inMeter.setPeak (live.takeInputPeak());
        outMeter.setPeak (live.takeOutputPeak());
        scopeView.update (live.scope());
    }
    else
    {
        inMeter.setPeak (0.0f);
        outMeter.setPeak (0.0f);
    }

    if (live.isRecording())
    {
        elapsedLabel.setText ("REC " + formatTime (live.recordedSeconds()), juce::dontSendNotification);
        elapsedLabel.setColour (juce::Label::textColourId, error);
    }
    else
    {
        elapsedLabel.setText ({}, juce::dontSendNotification);
    }

    // warnings, most urgent first
    juce::String w;
    Severity sev = Severity::warning;
    if (live.feedbackSuspected())
    {
        w = "Possible feedback detected: monitoring was switched off. Use headphones or turn the volume down, then turn Hear myself on again.";
        sev = Severity::problem;
    }
    else if (live.inputClipped() && running)
        w = "The microphone is clipping. Lower Mic gain.";
    else if (live.monitorEnabled())
        w = "Monitoring is on. Use headphones: speakers can feed back into the microphone.";
    else if (live.muted() && running)
        w = "The microphone is muted.";
    warning = w;
    warningLabel.setText (w, juce::dontSendNotification);
    warningLabel.setColour (juce::Label::textColourId, colourFor (sev));

    if (running)
    {
        const auto lat = live.chainLatencyMs();
        latencyLabel.setText ("Effects delay: " + juce::String (lat, 1) + " ms (plus your audio device's own buffer)"
                                  + (lat > 25.0 ? ". Pitch shifting adds delay: it can feel odd while you speak." : ""),
                              juce::dontSendNotification);
    }
    else
    {
        latencyLabel.setText ({}, juce::dontSendNotification);
    }

    const bool inputNow = live.hasInput();
    if (monitorButton.getToggleState() != live.monitorEnabled() || muteButton.getToggleState() != live.muted()
        || inputNow != lastHasInput)
    {
        lastHasInput = inputNow;
        refreshControls();
    }
}
}
