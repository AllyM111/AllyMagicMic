#include "ProjectsPage.h"
#include "Dialogs.h"

namespace amm
{
using namespace theme;

// ---------------------------------------------------------------------------------------------------------------
class ProjectsPage::ProjectModel : public juce::ListBoxModel
{
public:
    explicit ProjectModel (ProjectsPage& o) : owner (o) {}
    int getNumRows() override { return (int) owner.projects.size(); }
    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected) override
    {
        if (row < 0 || row >= (int) owner.projects.size()) return;
        const auto& p = owner.projects[(size_t) row];
        if (selected)
        {
            g.setColour (accent.withAlpha (0.28f));
            g.fillRoundedRectangle (4.0f, 2.0f, (float) w - 8.0f, (float) h - 4.0f, 8.0f);
        }
        const bool active = ! p.trashed && p.id == owner.settings.activeProjectId();
        g.setColour (active ? ok : ink);
        g.setFont (font (15.0f, true));
        g.drawText (p.name + (active ? "   (open)" : ""), 14, 4, w - 24, h / 2 - 2, juce::Justification::bottomLeft, true);
        g.setColour (inkDim);
        g.setFont (font (12.5f));
        g.drawText ((p.trashed ? "In trash " : "Last opened ") + whenText (p.lastOpened), 14, h / 2 + 1, w - 24, h / 2 - 4, juce::Justification::topLeft, true);
    }
    void selectedRowsChanged (int row) override
    {
        if (row >= 0 && row < (int) owner.projects.size() && owner.selectedId() != owner.projects[(size_t) row].id)
            owner.select (owner.projects[(size_t) row].id);
    }
    juce::String getNameForRow (int row) override { return row >= 0 && row < (int) owner.projects.size() ? owner.projects[(size_t) row].name : juce::String(); }
    ProjectsPage& owner;
};

class ProjectsPage::ItemModel : public juce::ListBoxModel
{
public:
    explicit ItemModel (ProjectsPage& o) : owner (o) {}
    int getNumRows() override { return (int) owner.items.size(); }
    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected) override
    {
        if (row < 0 || row >= (int) owner.items.size()) return;
        const auto& it = owner.items[(size_t) row];
        if (selected)
        {
            g.setColour (accent.withAlpha (0.28f));
            g.fillRoundedRectangle (4.0f, 1.0f, (float) w - 8.0f, (float) h - 2.0f, 6.0f);
        }
        g.setColour (ink);
        g.setFont (font (14.0f));
        g.drawText (it.file.getFileName(), 12, 0, w - 200, h, juce::Justification::centredLeft, true);
        g.setColour (inkDim);
        g.setFont (font (12.5f));
        g.drawText (sizeText (it.bytes) + "  " + dot + "  " + whenText (it.modified), w - 190, 0, 180, h, juce::Justification::centredRight, true);
    }
    void selectedRowsChanged (int row) override { owner.selectItem (row); }
    void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override
    {
        owner.selectItem (row);
        if (auto e = owner.openSelectedItemInEditor(); e.isNotEmpty()) owner.setStatus (e, Severity::problem);
    }
    juce::String getNameForRow (int row) override { return row >= 0 && row < (int) owner.items.size() ? owner.items[(size_t) row].file.getFileName() : juce::String(); }
    ProjectsPage& owner;
};

juce::String ProjectsPage::sizeText (juce::int64 b)
{
    if (b < 1024) return juce::String (b) + " B";
    if (b < 1024 * 1024) return juce::String (juce::roundToInt ((double) b / 1024.0)) + " KB";
    return juce::String ((double) b / (1024.0 * 1024.0), 1) + " MB";
}

juce::String ProjectsPage::whenText (const juce::Time& t) { return t.formatted ("%Y-%m-%d %H:%M"); }

// ---------------------------------------------------------------------------------------------------------------
ProjectsPage::ProjectsPage (AppSettings& s, ProjectStore& p, RecoveryStore& r) : settings (s), store (p), recovery (r)
{
    setTitle ("My Projects");
    setWantsKeyboardFocus (true);

    projectModel = std::make_unique<ProjectModel> (*this);
    itemModel = std::make_unique<ItemModel> (*this);
    for (auto* l : { &projectList, &itemList })
    {
        l->setColour (juce::ListBox::backgroundColourId, charcoal);
        l->setColour (juce::ListBox::outlineColourId, border);
        l->setOutlineThickness (1);
        addAndMakeVisible (*l);
    }
    projectList.setModel (projectModel.get());
    projectList.setRowHeight (52);
    projectList.setTitle ("Projects");
    itemList.setModel (itemModel.get());
    itemList.setRowHeight (30);
    itemList.setTitle ("Files in this project");

    auto label = [this] (juce::Label& l, float size, bool bold, juce::Colour c)
    {
        l.setFont (font (size, bold));
        l.setColour (juce::Label::textColourId, c);
        l.setMinimumHorizontalScale (1.0f);
        l.setInterceptsMouseClicks (false, false);
        addAndMakeVisible (l);
    };
    label (nameLabel, 22.0f, true, ink);
    label (folderLabel, 12.5f, false, inkDim);
    label (activeLabel, 13.0f, true, ok);
    label (notesTitle, 13.0f, true, accentSoft);
    label (filesTitle, 13.0f, true, accentSoft);
    label (statusLabel, 13.5f, false, inkDim);
    label (recoveryLabel, 13.5f, false, ink);
    label (emptyLabel, 14.0f, false, inkDim);
    statusLabel.setJustificationType (juce::Justification::topLeft);
    recoveryLabel.setJustificationType (juce::Justification::topLeft);
    emptyLabel.setJustificationType (juce::Justification::centred);
    notesTitle.setText ("Notes", juce::dontSendNotification);
    filesTitle.setText ("Audio in this project", juce::dontSendNotification);

    notesBox.setMultiLine (true, true);
    notesBox.setReturnKeyStartsNewLine (true);
    notesBox.setTitle ("Project notes");
    notesBox.setTextToShowWhenEmpty ("Notes about this project...", inkDim);
    notesBox.setColour (juce::TextEditor::backgroundColourId, charcoal);
    notesBox.setColour (juce::TextEditor::textColourId, ink);
    notesBox.setColour (juce::TextEditor::outlineColourId, border);
    notesBox.setFont (font (14.0f));
    notesBox.onTextChange = [this] { refreshControls(); };
    addAndMakeVisible (notesBox);

    auto button = [this] (juce::TextButton& b, const juce::String& tip, std::function<void()> fn)
    {
        addAndMakeVisible (b);
        b.setTooltip (tip);
        b.onClick = std::move (fn);
    };
    auto report = [this] (const juce::String& e) { if (e.isNotEmpty()) setStatus (e, Severity::problem); };
    button (newButton, "Create an empty project with its own folder", [this, report]
    {
        dialogs::askText (this, "New project", "Name for the project:", {}, [safe = juce::Component::SafePointer<ProjectsPage> (this), report] (juce::String t)
                          { if (safe != nullptr) report (safe->createProject (t)); });
    });
    newButton.setColour (juce::TextButton::buttonColourId, accent);
    button (activeViewButton, "Show your projects", [this] { showTrash (false); });
    button (trashViewButton, "Show projects you moved to the trash", [this] { showTrash (true); });
    button (openButton, "Make this the open project: every studio then saves into its folder", [this, report] { report (openSelected()); });
    openButton.setColour (juce::TextButton::buttonColourId, accent);
    button (closeButton, "Close the project. Saves go back to the normal recordings folder.", [this, report] { report (closeActive()); });
    button (renameButton, "Rename this project (its folder keeps its name)", [this, report]
    {
        if (! selectedProject) return;
        dialogs::askText (this, "Rename project", "New name:", selectedProject->name, [safe = juce::Component::SafePointer<ProjectsPage> (this), report] (juce::String t)
                          { if (safe != nullptr) report (safe->renameSelected (t)); });
    });
    button (trashButton, "Move this project to the trash. Its files stay where they are.", [this, report]
    {
        if (! selectedProject) return;
        dialogs::confirm (this, "Move to trash", "Move \"" + selectedProject->name + "\" to the trash? Its audio files are not touched, and you can restore it from the Trash list.", "Move to trash",
                          [safe = juce::Component::SafePointer<ProjectsPage> (this), report] { if (safe != nullptr) report (safe->trashSelected()); });
    });
    button (restoreButton, "Bring this project back", [this, report] { report (restoreSelected()); });
    button (deleteButton, "Remove this project and move its folder to the recycle bin", [this, report]
    {
        if (! selectedProject) return;
        dialogs::confirm (this, "Delete permanently", "Delete \"" + selectedProject->name + "\" and move its folder, with all the audio in it, to the recycle bin?", "Delete",
                          [safe = juce::Component::SafePointer<ProjectsPage> (this), report] { if (safe != nullptr) report (safe->deleteSelectedPermanently()); });
    });
    button (saveNotesButton, "Save the notes", [this, report] { report (saveNotes (notesBox.getText())); });
    button (editorButton, "Open the selected file in the Audio Editor (double-click works too)", [this, report] { report (openSelectedItemInEditor()); });
    button (importButton, "Copy an audio file into this project. The original stays where it is.", [this, report]
    {
        chooser = std::make_unique<juce::FileChooser> ("Add audio to the project", juce::File::getSpecialLocation (juce::File::userDocumentsDirectory), "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [safe = juce::Component::SafePointer<ProjectsPage> (this), report] (const juce::FileChooser& fc)
                              { if (safe != nullptr && ! fc.getResults().isEmpty()) report (safe->importAudio (fc.getResult())); });
    });
    button (removeButton, "Move the selected file to the recycle bin", [this, report]
    {
        if (selectedItemIndex < 0 || selectedItemIndex >= (int) items.size()) return;
        dialogs::confirm (this, "Remove file", "Move \"" + items[(size_t) selectedItemIndex].file.getFileName() + "\" to the recycle bin?", "Remove",
                          [safe = juce::Component::SafePointer<ProjectsPage> (this), report] { if (safe != nullptr) report (safe->removeSelectedItem()); });
    });
    button (folderButton, "Show the project's folder in the file manager", [this]
    {
        if (selectedProject) { selectedProject->folder.createDirectory(); selectedProject->folder.revealToUser(); }
    });
    button (recoverButton, "Open the recovered session in the Audio Editor", [this, report] { report (restoreSession()); });
    recoverButton.setColour (juce::TextButton::buttonColourId, accent);
    button (discardButton, "Delete the recovered copy. This cannot be undone.", [this, report]
    {
        dialogs::confirm (this, "Discard recovered session", "Delete the recovered copy of your unsaved edits? This cannot be undone.", "Discard",
                          [safe = juce::Component::SafePointer<ProjectsPage> (this), report] { if (safe != nullptr) report (safe->discardSession()); });
    });

    refresh();
    setStatus ("Create a project to keep related recordings together, then open it.", Severity::info);
    startTimerHz (1);
}

ProjectsPage::~ProjectsPage()
{
    stopTimer();
    projectList.setModel (nullptr);
    itemList.setModel (nullptr);
}

// ---------------------------------------------------------------------------------------------------------------
void ProjectsPage::refresh()
{
    projects = store.list (trashView);
    projectList.updateContent();
    int row = -1;
    for (int i = 0; i < (int) projects.size(); ++i)
        if (projects[(size_t) i].id == selectedId()) row = i;
    if (row < 0) selectedProject.reset();
    projectList.selectRow (row, false, false);
    projectList.repaint();
    refreshRecovery();
    showSelected();
}

void ProjectsPage::refreshRecovery()
{
    recoveryInfo = recovery.pending();
    if (recoveryInfo)
        recoveryLabel.setText ("Your last Audio Editor session ended with unsaved edits: \"" + recoveryInfo->name + "\", "
                                   + juce::String (recoveryInfo->seconds, 1) + " s, saved " + whenText (recoveryInfo->saved) + ".",
                               juce::dontSendNotification);
    resized();
    repaint();
}

void ProjectsPage::showTrash (bool t)
{
    if (trashView == t) return;
    trashView = t;
    selectedProject.reset();
    refresh();
}

void ProjectsPage::select (const juce::String& id)
{
    selectedProject.reset();
    for (const auto& p : projects)
        if (p.id == id) selectedProject = p;
    int row = -1;
    for (int i = 0; i < (int) projects.size(); ++i)
        if (projects[(size_t) i].id == id) row = i;
    projectList.selectRow (row, false, false);
    showSelected();
}

juce::StringArray ProjectsPage::visibleIds() const
{
    juce::StringArray ids;
    for (const auto& p : projects) ids.add (p.id);
    return ids;
}

void ProjectsPage::showSelected()
{
    if (selectedProject)
    {
        if (auto fresh = store.find (selectedProject->id)) selectedProject = *fresh;
        nameLabel.setText (selectedProject->name, juce::dontSendNotification);
        folderLabel.setText (selectedProject->folder.getFullPathName(), juce::dontSendNotification);
        items = selectedProject->trashed ? std::vector<ProjectItem>() : store.items (selectedProject->id);
        notesShown = selectedProject->notes;
        notesBox.setText (selectedProject->notes, juce::dontSendNotification);
    }
    else
    {
        nameLabel.setText (trashView ? "Nothing selected" : "No project selected", juce::dontSendNotification);
        folderLabel.setText ({}, juce::dontSendNotification);
        items.clear();
        notesShown.clear();
        notesBox.setText ({}, juce::dontSendNotification);
    }
    selectedItemIndex = -1;
    itemList.updateContent();
    itemList.deselectAllRows();
    emptyLabel.setText (projects.empty() ? (trashView ? "The trash is empty." : "No projects yet. Choose \"New project...\" to start one.") : juce::String(), juce::dontSendNotification);
    refreshControls();
}

bool ProjectsPage::isButtonEnabled (const juce::String& n) const
{
    const bool has = selectedProject.has_value();
    const bool live = has && ! selectedProject->trashed;
    const bool isActive = live && selectedProject->id == settings.activeProjectId();
    if (n == "new") return ! trashView;
    if (n == "open") return live && ! isActive;
    if (n == "close") return settings.activeProjectId().isNotEmpty();
    if (n == "rename" || n == "trash" || n == "import" || n == "folder") return live;
    if (n == "restore" || n == "deletePermanently") return has && selectedProject->trashed;
    if (n == "saveNotes") return live && notesBox.getText() != notesShown;
    if (n == "editor" || n == "removeItem") return live && selectedItemIndex >= 0 && selectedItemIndex < (int) items.size();
    if (n == "recover") return recoveryInfo.has_value() && static_cast<bool> (onRestoreSession);
    if (n == "discard") return recoveryInfo.has_value();
    return false;
}

void ProjectsPage::refreshControls()
{
    auto set = [this] (juce::TextButton& b, const char* key, const juce::String& why)
    {
        const bool on = isButtonEnabled (key);
        b.setEnabled (on);
        b.setVisible (true);
        if (! on && why.isNotEmpty()) b.setTooltip (why);
    };
    set (newButton, "new", "Switch back to your projects to create one.");
    set (openButton, "open", selectedProject && selectedProject->id == settings.activeProjectId() ? "This project is already open." : "Select a project first.");
    set (closeButton, "close", "No project is open.");
    set (renameButton, "rename", "Select a project first.");
    set (trashButton, "trash", "Select a project first.");
    set (restoreButton, "restore", "Select a project in the Trash list.");
    set (deleteButton, "deletePermanently", "Only projects in the Trash can be deleted permanently.");
    set (saveNotesButton, "saveNotes", "Change the notes first.");
    set (editorButton, "editor", "Select a file in the list first.");
    set (importButton, "import", "Select a project first.");
    set (removeButton, "removeItem", "Select a file in the list first.");
    set (folderButton, "folder", "Select a project first.");
    set (recoverButton, "recover", "Nothing to restore.");
    set (discardButton, "discard", "Nothing to discard.");
    trashButton.setVisible (! trashView);
    restoreButton.setVisible (trashView);
    deleteButton.setVisible (trashView);
    openButton.setVisible (! trashView);
    renameButton.setVisible (! trashView);
    closeButton.setVisible (! trashView);
    const bool isActive = selectedProject && ! selectedProject->trashed && selectedProject->id == settings.activeProjectId();
    activeLabel.setText (isActive ? "This is the open project: everything you save goes into its folder." : juce::String(), juce::dontSendNotification);
    activeViewButton.setColour (juce::TextButton::buttonColourId, ! trashView ? accent : panelRaised);
    trashViewButton.setColour (juce::TextButton::buttonColourId, trashView ? accent : panelRaised);
    repaint();
}

void ProjectsPage::setStatus (const juce::String& t, Severity s)
{
    status = t;
    statusLevel = s;
    statusLabel.setText (t, juce::dontSendNotification);
    statusLabel.setColour (juce::Label::textColourId, s == Severity::good ? ok : s == Severity::warning ? warn : s == Severity::problem ? error : inkDim);
}

juce::String ProjectsPage::finish (const juce::Result& r, const juce::String& okMessage)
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
juce::String ProjectsPage::createProject (const juce::String& name)
{
    juce::String id;
    const auto r = store.create (name, &id);
    if (r.failed()) return finish (r, {});
    trashView = false;
    refresh();
    select (id);
    return finish (r, "Created \"" + name.trim() + "\". Choose Open project to save into it.");
}

juce::String ProjectsPage::openSelected()
{
    if (! selectedProject || selectedProject->trashed) return finish (juce::Result::fail ("Select a project first."), {});
    Project p;
    const auto r = store.open (selectedProject->id, &p);
    if (r.failed()) return finish (r, {});
    settings.setActiveProject (p.id, p.folder);
    const auto id = p.id;
    refresh();
    select (id);
    if (onActiveProjectChanged) onActiveProjectChanged();
    return finish (r, "\"" + p.name + "\" is open. New recordings and saved files go into " + p.folder.getFullPathName());
}

juce::String ProjectsPage::closeActive()
{
    if (settings.activeProjectId().isEmpty()) return finish (juce::Result::fail ("No project is open."), {});
    settings.setActiveProject ({}, {});
    refreshControls();
    projectList.repaint();
    if (onActiveProjectChanged) onActiveProjectChanged();
    return finish (juce::Result::ok(), "Project closed. Saves go to " + settings.recordingsDirectory().getFullPathName());
}

juce::String ProjectsPage::renameSelected (const juce::String& n)
{
    if (! selectedProject) return finish (juce::Result::fail ("Select a project first."), {});
    const auto id = selectedProject->id;
    const auto r = store.rename (id, n);
    refresh();
    select (id);
    if (r.wasOk() && id == settings.activeProjectId() && onActiveProjectChanged) onActiveProjectChanged();
    return finish (r, "Renamed to \"" + n.trim() + "\".");
}

juce::String ProjectsPage::saveNotes (const juce::String& n)
{
    if (! selectedProject) return finish (juce::Result::fail ("Select a project first."), {});
    const auto id = selectedProject->id;
    const auto r = store.setNotes (id, n);
    if (r.wasOk()) { notesShown = n; }
    refresh();
    select (id);
    return finish (r, "Notes saved.");
}

juce::String ProjectsPage::trashSelected()
{
    if (! selectedProject) return finish (juce::Result::fail ("Select a project first."), {});
    const auto id = selectedProject->id;
    const auto name = selectedProject->name;
    const bool wasActive = id == settings.activeProjectId();
    const auto r = store.moveToTrash (id);
    if (r.wasOk() && wasActive)
    {
        settings.setActiveProject ({}, {});
        if (onActiveProjectChanged) onActiveProjectChanged();
    }
    selectedProject.reset();
    refresh();
    return finish (r, "\"" + name + "\" is in the Trash. Its files were not touched." + (wasActive ? " The project was closed." : ""));
}

juce::String ProjectsPage::restoreSelected()
{
    if (! selectedProject) return finish (juce::Result::fail ("Select a project first."), {});
    const auto r = store.restore (selectedProject->id);
    selectedProject.reset();
    refresh();
    return finish (r, "Project restored. Switch to Projects to see it.");
}

juce::String ProjectsPage::deleteSelectedPermanently()
{
    if (! selectedProject) return finish (juce::Result::fail ("Select a project first."), {});
    const auto name = selectedProject->name;
    const auto r = store.deletePermanently (selectedProject->id);
    if (r.wasOk()) selectedProject.reset();
    refresh();
    return finish (r, "\"" + name + "\" was deleted. Its folder is in the recycle bin.");
}

juce::String ProjectsPage::importAudio (const juce::File& f)
{
    if (! selectedProject || selectedProject->trashed) return finish (juce::Result::fail ("Select a project first."), {});
    juce::File copy;
    const auto id = selectedProject->id;
    const auto r = store.importFile (id, f, &copy);
    refresh();
    select (id);
    return finish (r, "Added " + copy.getFileName() + " to the project. The original was not changed.");
}

void ProjectsPage::selectItem (int index)
{
    selectedItemIndex = index >= 0 && index < (int) items.size() ? index : -1;
    if (itemList.getSelectedRow() != selectedItemIndex)
        itemList.selectRow (selectedItemIndex, false, false);
    refreshControls();
}

juce::String ProjectsPage::removeSelectedItem()
{
    if (! selectedProject || selectedItemIndex < 0 || selectedItemIndex >= (int) items.size())
        return finish (juce::Result::fail ("Select a file in the list first."), {});
    const auto file = items[(size_t) selectedItemIndex].file;
    const auto id = selectedProject->id;
    const auto r = store.removeItem (id, file);
    refresh();
    select (id);
    return finish (r, "\"" + file.getFileName() + "\" was moved to the recycle bin.");
}

juce::String ProjectsPage::openSelectedItemInEditor()
{
    if (selectedItemIndex < 0 || selectedItemIndex >= (int) items.size())
        return finish (juce::Result::fail ("Select a file in the list first."), {});
    if (! onOpenInEditor) return finish (juce::Result::fail ("The Audio Editor is not available."), {});
    const auto e = onOpenInEditor (items[(size_t) selectedItemIndex].file);
    return e.isNotEmpty() ? finish (juce::Result::fail (e), {}) : juce::String();
}

juce::String ProjectsPage::restoreSession()
{
    if (! recoveryInfo) return finish (juce::Result::fail ("There is no recovered session."), {});
    if (! onRestoreSession) return finish (juce::Result::fail ("The Audio Editor is not available."), {});
    const auto e = onRestoreSession();
    if (e.isNotEmpty()) return finish (juce::Result::fail (e), {});
    return {};
}

juce::String ProjectsPage::discardSession()
{
    if (! recoveryInfo) return finish (juce::Result::fail ("There is no recovered session."), {});
    recovery.clear();
    refreshRecovery();
    return finish (juce::Result::ok(), "The recovered copy was deleted.");
}

void ProjectsPage::timerCallback()
{
    if (! isVisible()) return;
    const auto now = recovery.pending();
    if (now.has_value() != recoveryInfo.has_value())
        refreshRecovery();
}

void ProjectsPage::visibilityChanged()
{
    if (isVisible())
        refresh();          // other pages may have saved files or changed the open project
}

// ---------------------------------------------------------------------------------------------------------------
void ProjectsPage::paint (juce::Graphics& g)
{
    g.fillAll (background);
    auto h = headerBounds;
    g.setColour (ink);
    g.setFont (font (26.0f, true));
    g.drawText (infoFor (Page::Projects).title, h.removeFromTop (36), juce::Justification::centredLeft);
    g.setColour (inkDim);
    g.setFont (font (14.0f));
    g.drawText ("A project keeps related recordings in one folder. The open project is where every studio saves.", h.removeFromTop (24), juce::Justification::centredLeft, true);
    for (auto r : { listCard, detailCard })
    {
        g.setColour (panel);
        g.fillRoundedRectangle (r.toFloat(), cornerRadius);
        g.setColour (border);
        g.drawRoundedRectangle (r.toFloat().reduced (0.5f), cornerRadius, 1.0f);
    }
    if (! recoveryCard.isEmpty())
    {
        g.setColour (warn.withAlpha (0.14f));
        g.fillRoundedRectangle (recoveryCard.toFloat(), cornerRadius);
        g.setColour (warn);
        g.drawRoundedRectangle (recoveryCard.toFloat().reduced (0.5f), cornerRadius, 1.0f);
    }
}

void ProjectsPage::resized()
{
    auto r = getLocalBounds().reduced (28, 20);
    headerBounds = r.removeFromTop (64);
    r.removeFromTop (8);
    recoveryCard = {};
    const bool offered = recoveryInfo.has_value();
    recoveryLabel.setVisible (offered);
    recoverButton.setVisible (offered);
    discardButton.setVisible (offered);
    if (offered)
    {
        recoveryCard = r.removeFromTop (92);
        r.removeFromTop (12);
        auto c = recoveryCard.reduced (16, 10);
        auto buttons = c.removeFromRight (360);
        recoveryLabel.setBounds (c);
        recoverButton.setBounds (buttons.removeFromTop (30).withTrimmedBottom (0));
        buttons.removeFromTop (6);
        discardButton.setBounds (buttons.removeFromTop (30));
    }
    listCard = r.removeFromLeft (juce::jlimit (280, 400, r.getWidth() / 3));
    r.removeFromLeft (16);
    detailCard = r;

    auto l = listCard.reduced (14);
    newButton.setBounds (l.removeFromTop (34));
    l.removeFromTop (8);
    auto tabs = l.removeFromTop (30);
    activeViewButton.setBounds (tabs.removeFromLeft ((tabs.getWidth() - 6) / 2));
    tabs.removeFromLeft (6);
    trashViewButton.setBounds (tabs);
    l.removeFromTop (8);
    projectList.setBounds (l);
    emptyLabel.setBounds (l.reduced (10, 40).withHeight (60));

    auto d = detailCard.reduced (22, 18);
    nameLabel.setBounds (d.removeFromTop (32));
    folderLabel.setBounds (d.removeFromTop (20));
    activeLabel.setBounds (d.removeFromTop (22));
    d.removeFromTop (4);
    auto row = [&d] (std::initializer_list<juce::Component*> parts)
    {
        auto line = d.removeFromTop (34);
        const int n = (int) parts.size();
        const int w = (line.getWidth() - 8 * (n - 1)) / n;
        for (auto* c : parts) { c->setBounds (line.removeFromLeft (w)); line.removeFromLeft (8); }
        d.removeFromTop (8);
    };
    row ({ &openButton, &closeButton, &renameButton, &trashButton });
    restoreButton.setBounds (openButton.getBounds());
    deleteButton.setBounds (closeButton.getBounds().getX(), closeButton.getY(), closeButton.getWidth() * 2 + 8, closeButton.getHeight());
    if (trashView) closeButton.setVisible (false);
    notesTitle.setBounds (d.removeFromTop (22));
    notesBox.setBounds (d.removeFromTop (juce::jlimit (60, 120, d.getHeight() / 4)));
    d.removeFromTop (6);
    saveNotesButton.setBounds (d.removeFromTop (30).removeFromLeft (150));
    d.removeFromTop (8);
    filesTitle.setBounds (d.removeFromTop (22));
    auto bottom = d.removeFromBottom (juce::jmax (46, 0));
    statusLabel.setBounds (bottom.removeFromBottom (44));
    auto buttons = d.removeFromBottom (34);
    const int bw = (buttons.getWidth() - 24) / 4;
    editorButton.setBounds (buttons.removeFromLeft (bw)); buttons.removeFromLeft (8);
    importButton.setBounds (buttons.removeFromLeft (bw)); buttons.removeFromLeft (8);
    removeButton.setBounds (buttons.removeFromLeft (bw)); buttons.removeFromLeft (8);
    folderButton.setBounds (buttons);
    d.removeFromBottom (8);
    itemList.setBounds (d);
}
}
