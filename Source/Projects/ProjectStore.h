#pragma once
#include <optional>
#include "Storage/Database.h"

namespace amm
{
struct Project
{
    juce::String id;
    juce::String name;
    juce::String notes;
    juce::File folder;
    juce::Time created, modified, lastOpened;
    bool trashed = false;
};

struct ProjectItem
{
    juce::File file;
    juce::int64 bytes = 0;
    juce::Time modified;
};

/** Projects: a name, notes and a folder of audio. The record lives in the application database and the audio lives as
    ordinary files in the project's folder under the projects root, so nothing is locked inside the database and the files
    stay usable without the app. Deleting a project moves it to a trash list first (restorable); removing files or
    permanently deleting a project moves them to the system recycle bin instead of erasing them. */
class ProjectStore
{
public:
    static constexpr int maxNameLength = 80;
    static constexpr int maxNotesLength = 2000;

    ProjectStore (Database& d, const juce::File& projectsRoot) : db (d), root (projectsRoot) {}

    const juce::File& projectsRoot() const noexcept { return root; }
    /** New projects are created under this folder from now on. Existing projects keep their own folders. */
    void setProjectsRoot (const juce::File& r) { root = r; }

    juce::Result create (const juce::String& name, juce::String* idOut = nullptr);
    std::vector<Project> list (bool trashed = false);             // most recently opened first
    std::optional<Project> find (const juce::String& id);
    /** Marks a project as just opened and makes sure its folder exists. */
    juce::Result open (const juce::String& id, Project* out = nullptr);
    juce::Result rename (const juce::String& id, const juce::String& newName);
    juce::Result setNotes (const juce::String& id, const juce::String& notes);
    juce::Result moveToTrash (const juce::String& id);
    juce::Result restore (const juce::String& id);
    /** Removes the record and moves the folder to the system recycle bin. Only for projects already in the trash list. */
    juce::Result deletePermanently (const juce::String& id);

    std::vector<ProjectItem> items (const juce::String& id);         // audio files in the folder, newest first
    juce::Result importFile (const juce::String& id, const juce::File& source, juce::File* copy = nullptr);
    juce::Result removeItem (const juce::String& id, const juce::File& file);   // to the recycle bin
    /** The project whose folder contains this path, if any. */
    std::optional<Project> projectContaining (const juce::File&);

    juce::String validateName (const juce::String&, const juce::String& exceptId = {});
    static bool isAudioFile (const juce::File&);

private:
    bool nameTaken (const juce::String&, const juce::String& exceptId);
    static Project fromRow (const DbRow&);
    Database& db;
    juce::File root;
};
}
