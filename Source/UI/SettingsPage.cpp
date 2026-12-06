#include "SettingsPage.h"
#include "Settings/FolderCheck.h"
#include "Audio/Mp3Encoder.h"

namespace amm
{
using namespace theme;

class SettingsPage::Content : public juce::Component
{
public:
    explicit Content (SettingsPage& o) : owner (o) {}
    void resized() override { owner.layoutContent(); }
    void paint (juce::Graphics& g) override
    {
        g.setColour (ink);
        g.setFont (font (26.0f, true));
        g.drawText (infoFor (Page::Settings).title, 28, 20, 600, 36, juce::Justification::centredLeft);
        g.setColour (inkDim);
        g.setFont (font (14.0f));
        g.drawText ("Audio, folders, start-up and recovery. Every setting here takes effect straight away and is remembered.", 28, 56, getWidth() - 56, 24, juce::Justification::centredLeft, true);
        for (const auto& c : owner.cards)
        {
            const auto r = c.bounds.toFloat();
            g.setColour (panel);
            g.fillRoundedRectangle (r, cornerRadius);
            g.setColour (border);
            g.drawRoundedRectangle (r.reduced (0.5f), cornerRadius, 1.0f);
            g.setColour (accentSoft);
            g.setFont (font (15.0f, true));
            g.drawText (c.title, c.bounds.reduced (20, 14).removeFromTop (22), juce::Justification::centredLeft);
        }
    }
    SettingsPage& owner;
};

namespace
{
juce::String rateText (double r) { return juce::String (juce::roundToInt (r)) + " Hz"; }
juce::String bufferText (int n, double rate)
{
    return juce::String (n) + " samples" + (rate > 0.0 ? " (" + juce::String (1000.0 * n / rate, 1) + " ms)" : juce::String());
}
const char* const autosaveLabels[] { "Off", "Every 5 seconds", "Every 10 seconds", "Every 30 seconds", "Every 60 seconds" };
}

SettingsPage::SettingsPage (AudioDeviceService& a, AppSettings& s, PresetStore& p, ProjectStore& pr, const SpeechEngine& e)
    : audio (a), settings (s), presets (p), projects (pr), engine (e)
{
    setTitle ("Settings");
    setWantsKeyboardFocus (true);
    content = std::make_unique<Content> (*this);
    viewport.setViewedComponent (content.get(), false);
    viewport.setScrollBarsShown (true, false);
    addAndMakeVisible (viewport);

    auto label = [this] (juce::Label& l, float size, bool bold, juce::Colour c, juce::Justification j = juce::Justification::centredLeft)
    {
        l.setFont (font (size, bold));
        l.setColour (juce::Label::textColourId, c);
        l.setJustificationType (j);
        l.setMinimumHorizontalScale (1.0f);
        l.setInterceptsMouseClicks (false, false);
        content->addAndMakeVisible (l);
    };
    label (deviceNoteLabel, 13.0f, false, inkDim, juce::Justification::topLeft);
    label (recordingsLabel, 13.0f, false, ink);
    label (projectsLabel, 13.0f, false, ink);
    label (dataLabel, 13.0f, false, inkDim);
    label (cpuLabel, 14.0f, false, ink);
    label (aboutLabel, 13.0f, false, inkDim, juce::Justification::topLeft);
    label (statusLabel, 13.5f, false, inkDim, juce::Justification::topLeft);
    label (backupNote, 12.5f, false, inkDim, juce::Justification::topLeft);
    label (autosaveNote, 12.5f, false, inkDim, juce::Justification::topLeft);
    label (folderNote, 12.5f, false, inkDim, juce::Justification::topLeft);

    for (auto* b : { &typeBox, &inputBox, &outputBox, &rateBox, &bufferBox, &startupBox, &autosaveBox, &mp3Box })
    {
        content->addAndMakeVisible (*b);
        b->setColour (juce::ComboBox::backgroundColourId, charcoal);
        b->setColour (juce::ComboBox::textColourId, ink);
        b->setColour (juce::ComboBox::outlineColourId, border);
    }
    {
        const char* names[8] { "Audio driver", "Microphone", "Speakers", "Sample rate", "Buffer size", "Start-up page", "Recovery copies", "MP3 quality" };
        for (int i = 0; i < 8; ++i)
        {
            rowLabels[i].setText (names[i], juce::dontSendNotification);
            label (rowLabels[i], 14.0f, false, ink);
        }
    }
    typeBox.setTitle ("Audio driver");           typeBox.setTooltip ("The audio system to use (for example Windows Audio or ASIO)");
    inputBox.setTitle ("Microphone");            inputBox.setTooltip ("Which microphone every studio uses");
    outputBox.setTitle ("Speakers");             outputBox.setTooltip ("Which speakers or headphones every studio plays through");
    rateBox.setTitle ("Sample rate");            rateBox.setTooltip ("Higher rates use more processing. 44100 or 48000 Hz is right for voice.");
    bufferBox.setTitle ("Buffer size");          bufferBox.setTooltip ("Smaller buffers react faster (less delay on the Live Microphone) but are more likely to crackle on a slow computer");
    startupBox.setTitle ("Start-up page");
    autosaveBox.setTitle ("Automatic recovery copies");
    mp3Box.setTitle ("MP3 quality");
    mp3Box.setTooltip ("Bit rate used when you export a .mp3. Higher is better quality and a bigger file; 192 kbps is good for voice.");
    for (auto* b : { &typeBox, &inputBox, &outputBox, &rateBox, &bufferBox })
        b->onChange = [this, b] { deviceBoxChanged (b); };

    startupBox.addItem ("Open the page I was on", 1);
    startupBox.addItem ("Always start on the Dashboard", 2);
    startupBox.onChange = [this]
    {
        if (updating) return;
        setStartupMode (startupBox.getSelectedId() == 2 ? AppSettings::StartupMode::dashboard : AppSettings::StartupMode::lastPage);
    };
    for (int i = 0; i < 5; ++i)
        autosaveBox.addItem (autosaveLabels[i], i + 1);
    autosaveBox.onChange = [this]
    {
        if (updating) return;
        const int i = autosaveBox.getSelectedId() - 1;
        if (i >= 0 && i < 5) setAutosaveSeconds (AppSettings::autosaveChoices[i]);
    };

    for (int k : AppSettings::mp3BitrateChoices)
        mp3Box.addItem (juce::String (k) + " kbps", k);
    mp3Box.onChange = [this]
    {
        if (updating) return;
        setMp3Kbps (mp3Box.getSelectedId());
    };

    auto button = [this] (juce::TextButton& b, const juce::String& tip, std::function<void()> fn)
    {
        content->addAndMakeVisible (b);
        b.setTooltip (tip);
        b.onClick = std::move (fn);
    };
    auto pick = [this] (const juce::String& title, const juce::File& start, std::function<void (juce::File)> then)
    {
        chooser = std::make_unique<juce::FileChooser> (title, start);
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                              [safe = juce::Component::SafePointer<SettingsPage> (this), then = std::move (then)] (const juce::FileChooser& fc)
                              { if (safe != nullptr && ! fc.getResults().isEmpty()) then (fc.getResult()); });
    };
    button (recordingsButton, "Choose where recordings and saved results go when no project is open", [this, pick] { pick ("Recordings folder", settings.recordingsDirectory(), [this] (juce::File f) { setRecordingsFolder (f); }); });
    button (recordingsReset, "Go back to Documents/Ally Magic Mic/Recordings", [this] { setRecordingsFolder ({}); });
    button (recordingsShow, "Show this folder in the file manager", [this] { auto d = settings.recordingsDirectory(); d.createDirectory(); d.revealToUser(); });
    button (projectsButton, "Choose where new projects are created. Projects you already have stay where they are.", [this, pick] { pick ("Projects folder", settings.projectsRoot(), [this] (juce::File f) { setProjectsFolder (f); }); });
    button (projectsReset, "Go back to Documents/Ally Magic Mic/Projects", [this] { setProjectsFolder ({}); });
    button (projectsShow, "Show this folder in the file manager", [this] { auto d = settings.projectsRoot(); d.createDirectory(); d.revealToUser(); });
    button (dataShow, "Show the folder that holds the settings, the voice library and the project list", [this] { settings.file().getParentDirectory().revealToUser(); });
    button (backupButton, "Write your saved voices to a backup file", [this]
    {
        chooser = std::make_unique<juce::FileChooser> ("Back up voices", juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Ally Magic Mic voices.json"), "*.json");
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                              [safe = juce::Component::SafePointer<SettingsPage> (this)] (const juce::FileChooser& fc)
                              { if (safe != nullptr && ! fc.getResults().isEmpty()) safe->backupVoices (fc.getResult()); });
    });
    button (restoreButton, "Add the voices from a backup file. Nothing you have is replaced.", [this]
    {
        chooser = std::make_unique<juce::FileChooser> ("Restore voices", juce::File::getSpecialLocation (juce::File::userDocumentsDirectory), "*.json");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [safe = juce::Component::SafePointer<SettingsPage> (this)] (const juce::FileChooser& fc)
                              { if (safe != nullptr && ! fc.getResults().isEmpty()) safe->restoreVoices (fc.getResult()); });
    });

    content->addAndMakeVisible (loadBar);
    loadBar.setPercentageDisplay (false);
    loadBar.setColour (juce::ProgressBar::foregroundColourId, accent);
    loadBar.setColour (juce::ProgressBar::backgroundColourId, charcoal);

    backupNote.setText ("Backups contain only the voices you saved, as a plain text file. Restoring adds them and never replaces what you have.", juce::dontSendNotification);
    autosaveNote.setText ("While the Audio Editor has unsaved edits, a recovery copy is written in the background. After an unexpected exit, My Projects offers it back.", juce::dontSendNotification);

    audio.addChangeListener (this);
    refresh();
    setStatus ("Changes are saved as soon as you make them.", Severity::info);
    startTimerHz (4);
}

SettingsPage::~SettingsPage()
{
    stopTimer();
    audio.removeChangeListener (this);
}

// ---------------------------------------------------------------------------------------------------------------
void SettingsPage::refresh()
{
    refreshDevices();
    refreshFolders();
    refreshAbout();
    updating = true;
    startupBox.setSelectedId (settings.startupMode() == AppSettings::StartupMode::dashboard ? 2 : 1, juce::dontSendNotification);
    int idx = 2;
    for (int i = 0; i < 5; ++i)
        if (AppSettings::autosaveChoices[i] == settings.autosaveSeconds()) idx = i;
    autosaveBox.setSelectedId (idx + 1, juce::dontSendNotification);
    mp3Box.setSelectedId (settings.mp3Kbps(), juce::dontSendNotification);   // the item id is the bit rate
    mp3Box.setEnabled (mp3::available());
    updating = false;
}

void SettingsPage::refreshDevices()
{
    const auto c = audio.choices();
    updating = true;
    auto fill = [] (juce::ComboBox& b, const juce::StringArray& items, const juce::String& current)
    {
        b.clear (juce::dontSendNotification);
        for (int i = 0; i < items.size(); ++i) b.addItem (items[i], i + 1);
        const int i = items.indexOf (current);
        if (i >= 0) b.setSelectedId (i + 1, juce::dontSendNotification);
        else b.setText ({}, juce::dontSendNotification);
    };
    fill (typeBox, c.types, c.type);
    fill (inputBox, c.inputs, c.input);
    fill (outputBox, c.outputs, c.output);

    rateValues.clear();
    rateBox.clear (juce::dontSendNotification);
    int sel = 0;
    for (int i = 0; i < c.sampleRates.size(); ++i)
    {
        rateValues.push_back (c.sampleRates[i]);
        rateBox.addItem (rateText (c.sampleRates[i]), i + 1);
        if (std::abs (c.sampleRates[i] - c.sampleRate) < 0.5) sel = i + 1;
    }
    if (sel > 0) rateBox.setSelectedId (sel, juce::dontSendNotification);

    bufferValues.clear();
    bufferBox.clear (juce::dontSendNotification);
    sel = 0;
    for (int i = 0; i < c.bufferSizes.size(); ++i)
    {
        bufferValues.push_back (c.bufferSizes[i]);
        bufferBox.addItem (bufferText (c.bufferSizes[i], c.sampleRate), i + 1);
        if (c.bufferSizes[i] == c.bufferSize) sel = i + 1;
    }
    if (sel > 0) bufferBox.setSelectedId (sel, juce::dontSendNotification);
    updating = false;

    const auto st = audio.status();
    if (! c.open)
        deviceNoteLabel.setText ((st.error.isNotEmpty() ? "No audio device could be opened: " + st.error
                                                          : juce::String ("No audio device is open.")) + (c.types.isEmpty() ? " This computer reports no audio system." : " Choose a driver, microphone and speakers above."),
                                 juce::dontSendNotification);
    else
        deviceNoteLabel.setText ("Using " + st.typeName + ": " + (st.hasInput() ? st.inputName : juce::String ("no microphone")) + " in, "
                                     + (st.hasOutput() ? st.outputName : juce::String ("no speakers")) + " out, " + rateText (st.sampleRate) + ", " + bufferText (st.bufferSize, st.sampleRate)
                                     + ". The microphone is used as one mono channel (the first input).", juce::dontSendNotification);

    const bool can = c.types.size() > 0;
    typeBox.setEnabled (can && c.types.size() > 1);
    inputBox.setEnabled (can && c.inputs.size() > 0);
    outputBox.setEnabled (can && c.outputs.size() > 0);
    rateBox.setEnabled (c.open && c.sampleRates.size() > 1);
    bufferBox.setEnabled (c.open && c.bufferSizes.size() > 1);
    typeBox.setTooltip (typeBox.isEnabled() ? "The audio system to use (for example Windows Audio or ASIO)" : "Only one audio system is available on this computer.");
    inputBox.setTooltip (inputBox.isEnabled() ? "Which microphone every studio uses" : "No microphone was found.");
    outputBox.setTooltip (outputBox.isEnabled() ? "Which speakers or headphones every studio plays through" : "No speakers were found.");
    rateBox.setTooltip (rateBox.isEnabled() ? "Higher rates use more processing. 44100 or 48000 Hz is right for voice." : "Open an audio device first (or this device has a single fixed rate).");
    bufferBox.setTooltip (bufferBox.isEnabled() ? "Smaller buffers react faster but may crackle on a slow computer" : "Open an audio device first (or this device has a single fixed buffer size).");
}

void SettingsPage::refreshFolders()
{
    const auto project = settings.activeProjectFolder();
    const auto saved = settings.recordingsDirectory();
    recordingsLabel.setText ("Recordings: " + (project != juce::File() ? juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Ally Magic Mic").getChildFile ("Recordings").getFullPathName() : saved.getFullPathName()), juce::dontSendNotification);
    projectsLabel.setText ("Projects: " + settings.projectsRoot().getFullPathName(), juce::dontSendNotification);
    dataLabel.setText ("Settings and library: " + settings.file().getParentDirectory().getFullPathName(), juce::dontSendNotification);
    folderNote.setText (project != juce::File() ? "A project is open, so everything is being saved into its folder (" + project.getFullPathName() + ") instead. Close the project in My Projects to use the recordings folder."
                                                : "Every studio saves here when no project is open.", juce::dontSendNotification);
}

void SettingsPage::refreshAbout()
{
    juce::String t = "Ally Magic Mic " + juce::String (JUCE_APPLICATION_VERSION_STRING) + "   |   100 % offline: nothing is sent anywhere\n";
    t << "Library: SQLite " << Database::sqliteVersion() << "   |   JUCE " << juce::String (JUCE_MAJOR_VERSION) << "." << juce::String (JUCE_MINOR_VERSION) << "\n";
    t << "MP3 export: " << (mp3::available() ? "LAME " + mp3::libraryVersion() + " (separate library)" : "not available (the LAME library was not found; WAV still works)") << "\n";
    t << "Offline voice: " << (engine.isAvailable() ? engine.engineName() + " (" + juce::String (engine.voices().size()) + " voices)"
                                                       : "not installed (" + engine.unavailableReason() + ")");
    aboutLabel.setText (t, juce::dontSendNotification);
}

bool SettingsPage::isDeviceControlEnabled (const juce::String& n) const
{
    const auto* b = n == "type" ? &typeBox : n == "input" ? &inputBox : n == "output" ? &outputBox : n == "rate" ? &rateBox : n == "buffer" ? &bufferBox : nullptr;
    return b != nullptr && b->isEnabled();
}

int SettingsPage::deviceOptionCount (const juce::String& n) const
{
    const auto* b = n == "type" ? &typeBox : n == "input" ? &inputBox : n == "output" ? &outputBox : n == "rate" ? &rateBox : n == "buffer" ? &bufferBox : nullptr;
    return b != nullptr ? b->getNumItems() : 0;
}

// ---------------------------------------------------------------------------------------------------------------
void SettingsPage::setStatus (const juce::String& t, Severity s)
{
    status = t;
    statusLevel = s;
    statusLabel.setText (t, juce::dontSendNotification);
    statusLabel.setColour (juce::Label::textColourId, s == Severity::good ? theme::ok : s == Severity::warning ? warn : s == Severity::problem ? theme::error : inkDim);
}

juce::String SettingsPage::fail (const juce::String& m) { setStatus (m, Severity::problem); return m; }
juce::String SettingsPage::ok (const juce::String& m) { setStatus (m, Severity::good); return {}; }

juce::String SettingsPage::applyAudioDevice (const DeviceRequest& r)
{
    if (audioBusyReason)
        if (const auto why = audioBusyReason(); why.isNotEmpty())
        {
            refreshDevices();
            return fail ("The audio device cannot be changed now: " + why);
        }
    const auto err = audio.apply (r);
    refreshDevices();
    if (err.isNotEmpty())
        return fail ("That audio setting could not be used, so the previous one was kept: " + err);
    settings.setAudioDeviceState (audio.stateXml());
    return ok ("Audio settings saved. They are used the next time you start the app too.");
}

void SettingsPage::deviceBoxChanged (juce::ComboBox* box)
{
    if (updating) return;
    DeviceRequest r;
    if (box == &typeBox) r.type = typeBox.getText();
    else if (box == &inputBox) r.input = inputBox.getText();
    else if (box == &outputBox) r.output = outputBox.getText();
    else if (box == &rateBox) { const int i = rateBox.getSelectedId() - 1; if (i >= 0 && i < (int) rateValues.size()) r.sampleRate = rateValues[(size_t) i]; }
    else if (box == &bufferBox) { const int i = bufferBox.getSelectedId() - 1; if (i >= 0 && i < (int) bufferValues.size()) r.bufferSize = bufferValues[(size_t) i]; }
    applyAudioDevice (r);
}

juce::String SettingsPage::setRecordingsFolder (const juce::File& f)
{
    if (f == juce::File())
    {
        settings.setRecordingsDirectory ({});
        refreshFolders();
        if (onFoldersChanged) onFoldersChanged();
        return ok ("Recordings go to " + settings.recordingsDirectory().getFullPathName() + " (the default).");
    }
    if (const auto e = checkWritableFolder (f); e.isNotEmpty())
        return fail (e);
    settings.setRecordingsDirectory (f);
    refreshFolders();
    if (onFoldersChanged) onFoldersChanged();
    return ok ("Recordings are now saved in " + f.getFullPathName());
}

juce::String SettingsPage::setProjectsFolder (const juce::File& f)
{
    const auto target = f == juce::File() ? juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Ally Magic Mic").getChildFile ("Projects") : f;
    if (f != juce::File())
        if (const auto e = checkWritableFolder (f); e.isNotEmpty())
            return fail (e);
    settings.setProjectsRoot (f == juce::File() ? juce::File() : f);
    projects.setProjectsRoot (settings.projectsRoot());
    refreshFolders();
    if (onFoldersChanged) onFoldersChanged();
    return ok ("New projects are created in " + target.getFullPathName() + ". Projects you already have stay where they are.");
}

void SettingsPage::setStartupMode (AppSettings::StartupMode m)
{
    settings.setStartupMode (m);
    updating = true;
    startupBox.setSelectedId (m == AppSettings::StartupMode::dashboard ? 2 : 1, juce::dontSendNotification);
    updating = false;
    ok (m == AppSettings::StartupMode::dashboard ? "The app will always start on the Dashboard." : "The app will open on the page you were last using.");
}

void SettingsPage::setMp3Kbps (int k)
{
    settings.setMp3Kbps (k);
    updating = true;
    mp3Box.setSelectedId (settings.mp3Kbps(), juce::dontSendNotification);
    updating = false;
    if (mp3::available())
        ok ("MP3 files are saved at " + juce::String (settings.mp3Kbps()) + " kbps.");
    else
        setStatus ("The MP3 encoder (LAME) was not found, so MP3 export is unavailable. The choice is kept for when it is installed.", Severity::warning);
}

void SettingsPage::setAutosaveSeconds (int s)
{
    settings.setAutosaveSeconds (s);
    updating = true;
    for (int i = 0; i < 5; ++i)
        if (AppSettings::autosaveChoices[i] == settings.autosaveSeconds()) autosaveBox.setSelectedId (i + 1, juce::dontSendNotification);
    updating = false;
    if (onAutosaveChanged) onAutosaveChanged();
    if (settings.autosaveSeconds() == 0)
        setStatus ("Automatic recovery copies are off: unsaved Audio Editor work is lost if the app closes unexpectedly.", Severity::warning);
    else
        ok ("A recovery copy is written every " + juce::String (settings.autosaveSeconds()) + " seconds while there are unsaved edits.");
}

juce::String SettingsPage::backupVoices (const juce::File& f)
{
    const auto n = presets.userPresetCount();
    if (n == 0) return fail ("You have not saved any voices of your own yet, so there is nothing to back up.");
    const auto r = presets.exportToFile (f);
    return r.failed() ? fail (r.getErrorMessage()) : ok ("Backed up " + juce::String (n) + (n == 1 ? " voice to " : " voices to ") + f.getFullPathName());
}

juce::String SettingsPage::restoreVoices (const juce::File& f)
{
    int n = 0;
    const auto r = presets.importFromFile (f, &n);
    return r.failed() ? fail (r.getErrorMessage()) : ok ("Added " + juce::String (n) + (n == 1 ? " voice" : " voices") + " from the backup. Nothing was replaced. Open the Voice Library to see them.");
}

// ---------------------------------------------------------------------------------------------------------------
void SettingsPage::timerCallback()
{
    if (! isVisible()) return;
    const auto st = audio.status();
    const double load = juce::jlimit (0.0, 1.0, audio.cpuLoad());
    loadValue = load;
    const int drops = audio.dropouts();
    cpuLabel.setText (st.initialised ? "Audio load: " + juce::String (juce::roundToInt (load * 100.0)) + " %   |   dropouts since the device opened: " + juce::String (drops)
                                       : juce::String ("Audio load: no audio device is open"), juce::dontSendNotification);
    cpuLabel.setColour (juce::Label::textColourId, load > 0.8 ? theme::error : load > 0.5 ? warn : ink);
    if (drops > lastDropouts && st.initialised)
        setStatus ("The audio device dropped out " + juce::String (drops - lastDropouts) + " time(s). Try a larger buffer size.", Severity::warning);
    lastDropouts = drops;
}

void SettingsPage::changeListenerCallback (juce::ChangeBroadcaster*)
{
    refreshDevices();
    lastDropouts = audio.dropouts();
}

void SettingsPage::visibilityChanged()
{
    if (isVisible())
        refresh();
}

// ---------------------------------------------------------------------------------------------------------------
void SettingsPage::paint (juce::Graphics& g)
{
    g.fillAll (background);
}

void SettingsPage::resized()
{
    viewport.setBounds (getLocalBounds());
    const int w = juce::jmax (320, getWidth() - viewport.getScrollBarThickness());
    content->setSize (w, juce::jmax (contentHeight, getHeight()));
    layoutContent();
    content->setSize (w, contentHeight);
}

void SettingsPage::layoutContent()
{
    cards.clear();
    const int margin = 28;
    const int w = content->getWidth();
    auto area = juce::Rectangle<int> (margin, 20, juce::jmin (w - 2 * margin, 980), 100000);

    auto header = area.removeFromTop (64);
    juce::ignoreUnused (header);
    area.removeFromTop (8);

    auto beginCard = [&] (const juce::String& title, int height)
    {
        auto card = area.removeFromTop (height);
        area.removeFromTop (14);
        cards.push_back ({ card, title });
        auto inner = card.reduced (20, 14);
        inner.removeFromTop (30);
        return inner;
    };
    auto row = [] (juce::Rectangle<int>& r, int h = 32) { auto x = r.removeFromTop (h); r.removeFromTop (8); return x; };
    int rowIndex = 0;
    auto labelled = [&] (juce::Rectangle<int>& r, juce::ComboBox& box)
    {
        auto line = row (r);
        rowLabels[rowIndex++].setBounds (line.removeFromLeft (170));
        box.setBounds (line.removeFromLeft (juce::jmin (420, line.getWidth())));
    };

    {   // audio
        auto in = beginCard ("Audio devices", 14 + 30 + 52 + 5 * 40 + 14);
        deviceNoteLabel.setBounds (in.removeFromTop (52));
        labelled (in, typeBox); labelled (in, inputBox); labelled (in, outputBox); labelled (in, rateBox); labelled (in, bufferBox);
    }
    {   // folders
        auto in = beginCard ("Folders", 14 + 30 + 3 * 40 + 56 + 14);
        auto pathRow = [&] (juce::Label& l, juce::TextButton& choose, juce::TextButton& reset, juce::TextButton* show)
        {
            auto line = row (in);
            if (show != nullptr)
            {
                show->setBounds (line.removeFromRight (70));
                line.removeFromRight (8);
            }
            reset.setBounds (line.removeFromRight (130)); line.removeFromRight (8);
            choose.setBounds (line.removeFromRight (100)); line.removeFromRight (8);
            l.setBounds (line);
        };
        pathRow (recordingsLabel, recordingsButton, recordingsReset, &recordingsShow);
        pathRow (projectsLabel, projectsButton, projectsReset, &projectsShow);
        auto line = row (in);
        dataShow.setBounds (line.removeFromRight (70)); line.removeFromRight (8);
        dataLabel.setBounds (line);
        folderNote.setBounds (in.removeFromTop (48));
    }
    {   // behaviour
        auto in = beginCard ("Start-up, recovery and MP3 export", 14 + 30 + 3 * 40 + 44 + 14);
        labelled (in, startupBox);
        labelled (in, autosaveBox);
        labelled (in, mp3Box);
        autosaveNote.setBounds (in.removeFromTop (40));
    }
    {   // performance
        auto in = beginCard ("Performance", 14 + 30 + 36 + 22 + 14);
        cpuLabel.setBounds (row (in, 28));
        loadBar.setBounds (in.removeFromTop (14));
    }
    {   // backup
        auto in = beginCard ("Voice backup", 14 + 30 + 40 + 44 + 14);
        auto line = row (in);
        backupButton.setBounds (line.removeFromLeft (200)); line.removeFromLeft (10);
        restoreButton.setBounds (line.removeFromLeft (200));
        backupNote.setBounds (in.removeFromTop (40));
    }
    {   // about + status
        auto in = beginCard ("About this installation", 14 + 30 + 84 + 14);
        aboutLabel.setBounds (in.removeFromTop (80));
    }
    statusLabel.setBounds (area.removeFromTop (48).withTrimmedLeft (4));
    contentHeight = area.getY() + 10;
}

}
