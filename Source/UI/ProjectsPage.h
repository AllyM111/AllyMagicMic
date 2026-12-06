#pragma once
#include "Theme.h"
#include <functional>
#include <optional>
#include "Projects/ProjectStore.h"
#include "Projects/Recovery.h"
#include "Settings/AppSettings.h"

namespace amm
{
/** My Projects: a project is a name, notes and a folder of audio. Opening a project makes it the place every studio saves
    into. Deleting a project moves it to a trash list first; files you remove go to the system recycle bin. When the Audio
    Editor was closed with unsaved edits, the recovered session is offered here. */
class ProjectsPage : public juce::Component,
                     private juce::Timer
{
public:
    enum class Severity { info, good, warning, problem };

    ProjectsPage (AppSettings&, ProjectStore&, RecoveryStore&);
    ~ProjectsPage() override;

    // ---- what the owner connects
    std::function<void()> onActiveProjectChanged;
    std::function<juce::String (const juce::File&)> onOpenInEditor;       // returns an error message, or empty
    std::function<juce::String()> onRestoreSession;                       // opens the recovered session in the editor

    // ---- actions
    void refresh();
    void showTrash (bool);
    void select (const juce::String& id);
    juce::String createProject (const juce::String& name);
    juce::String openSelected();                      // makes it the active project
    juce::String closeActive();
    juce::String renameSelected (const juce::String&);
    juce::String saveNotes (const juce::String&);
    juce::String trashSelected();
    juce::String restoreSelected();
    juce::String deleteSelectedPermanently();
    juce::String importAudio (const juce::File&);
    void selectItem (int index);
    juce::String removeSelectedItem();
    juce::String openSelectedItemInEditor();
    juce::String restoreSession();
    juce::String discardSession();

    // ---- state
    juce::StringArray visibleIds() const;
    juce::String selectedId() const { return selectedProject ? selectedProject->id : juce::String(); }
    std::optional<Project> selected() const { return selectedProject; }
    int itemCount() const noexcept { return (int) items.size(); }
    const std::vector<ProjectItem>& currentItems() const noexcept { return items; }
    bool isTrashView() const noexcept { return trashView; }
    bool recoveryOffered() const noexcept { return recoveryInfo.has_value(); }
    /** Shows a message from the owner (for example, that the database could not be opened). */
    void notify (const juce::String& message, bool isProblem) { setStatus (message, isProblem ? Severity::problem : Severity::info); }
    juce::String statusText() const { return status; }
    Severity statusSeverity() const noexcept { return statusLevel; }
    juce::String notesText() const { return notesBox.getText(); }
    bool isButtonEnabled (const juce::String& name) const;

    void paint (juce::Graphics&) override;
    void resized() override;
    void visibilityChanged() override;

private:
    class ProjectModel;
    class ItemModel;
    void timerCallback() override;
    void showSelected();
    void refreshControls();
    void setStatus (const juce::String&, Severity);
    juce::String finish (const juce::Result&, const juce::String& okMessage);
    void refreshRecovery();
    static juce::String sizeText (juce::int64 bytes);
    static juce::String whenText (const juce::Time&);

    AppSettings& settings;
    ProjectStore& store;
    RecoveryStore& recovery;

    std::vector<Project> projects;
    std::optional<Project> selectedProject;
    std::vector<ProjectItem> items;
    int selectedItemIndex = -1;
    bool trashView = false;
    std::optional<RecoveryStore::Info> recoveryInfo;
    juce::String status;
    Severity statusLevel = Severity::info;
    juce::String notesShown;

    std::unique_ptr<ProjectModel> projectModel;
    std::unique_ptr<ItemModel> itemModel;
    juce::ListBox projectList, itemList;
    juce::TextButton newButton { "New project..." }, activeViewButton { "Projects" }, trashViewButton { "Trash" };
    juce::Label nameLabel, folderLabel, activeLabel, notesTitle, filesTitle, statusLabel, recoveryLabel, emptyLabel;
    juce::TextEditor notesBox;
    juce::TextButton openButton { "Open project" }, closeButton { "Close project" }, renameButton { "Rename..." }, trashButton { "Move to trash" },
                     restoreButton { "Restore" }, deleteButton { "Delete permanently" }, saveNotesButton { "Save notes" },
                     editorButton { "Open in editor" }, importButton { "Add audio..." }, removeButton { "Remove file" },
                     folderButton { "Show folder" }, recoverButton { "Restore the session" }, discardButton { "Discard it" };
    std::unique_ptr<juce::FileChooser> chooser;
    juce::Rectangle<int> headerBounds, listCard, detailCard, recoveryCard;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ProjectsPage)
};
}
