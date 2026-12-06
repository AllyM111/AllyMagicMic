#include "ProjectStore.h"
#include "Audio/ClipIO.h"

namespace amm
{
static juce::Result fail (const juce::String& m) { return juce::Result::fail (m); }
static const char* const kSelect = "SELECT id, name, folder, notes, created, modified, last_opened, trashed FROM projects";

Project ProjectStore::fromRow (const DbRow& r)
{
    Project p;
    p.id = r.text (0);
    p.name = r.text (1);
    p.folder = juce::File (r.text (2));
    p.notes = r.text (3);
    p.created = juce::Time (r.integer (4));
    p.modified = juce::Time (r.integer (5));
    p.lastOpened = juce::Time (r.integer (6));
    p.trashed = ! r.isNull (7);
    return p;
}

bool ProjectStore::isAudioFile (const juce::File& f)
{
    return f.hasFileExtension ("wav;aif;aiff;flac;ogg") && ! f.getFileName().startsWith (".");
}

bool ProjectStore::nameTaken (const juce::String& name, const juce::String& exceptId)
{
    const auto rows = db.query ("SELECT count(*) FROM projects WHERE name = ?1 COLLATE NOCASE AND trashed IS NULL AND id <> ?2", { name, exceptId });
    return ! rows.empty() && rows[0].integer (0) > 0;
}

juce::String ProjectStore::validateName (const juce::String& raw, const juce::String& exceptId)
{
    const auto name = raw.trim();
    if (name.isEmpty())
        return "Give the project a name.";
    if (name.length() > maxNameLength)
        return "The name is too long (at most " + juce::String (maxNameLength) + " characters).";
    if (name.containsAnyOf ("\r\n\t"))
        return "The name cannot contain line breaks or tabs.";
    if (! name.containsAnyOf ("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789") && name.toUTF8().sizeInBytes() == (size_t) name.length() + 1)
        return "Use at least one letter or number in the name.";
    if (nameTaken (name, exceptId))
        return "You already have a project called \"" + name + "\".";
    return {};
}

juce::Result ProjectStore::create (const juce::String& rawName, juce::String* idOut)
{
    if (auto e = validateName (rawName); e.isNotEmpty())
        return fail (e);
    const auto name = rawName.trim();
    if (! root.exists() && ! root.createDirectory().wasOk())
        return fail ("The projects folder could not be created: " + root.getFullPathName());

    // a folder nothing else uses; never reuse an existing one (it may hold someone's files)
    auto folder = root.getChildFile (clipio::safeName (name));
    for (int n = 2; folder.exists() && n < 1000; ++n)
        folder = root.getChildFile (clipio::safeName (name) + " (" + juce::String (n) + ")");
    if (folder.exists())
        return fail ("No free folder name could be found for this project.");
    if (! folder.createDirectory().wasOk())
        return fail ("The project folder could not be created: " + folder.getFullPathName());

    const auto id = juce::Uuid().toString();
    const auto now = juce::Time::currentTimeMillis();
    if (auto e = db.execute ("INSERT INTO projects (id, name, folder, created, modified, last_opened) VALUES (?1, ?2, ?3, ?4, ?4, ?4)",
                             { id, name, folder.getFullPathName(), now }); e.isNotEmpty())
    {
        folder.deleteRecursively();        // the folder is new and empty: nothing of anyone's is lost
        return fail ("The project could not be saved: " + e);
    }
    if (idOut != nullptr)
        *idOut = id;
    return juce::Result::ok();
}

std::vector<Project> ProjectStore::list (bool trashed)
{
    std::vector<Project> out;
    for (auto& r : db.query (juce::String (kSelect) + (trashed ? " WHERE trashed IS NOT NULL ORDER BY trashed DESC" : " WHERE trashed IS NULL ORDER BY last_opened DESC, name COLLATE NOCASE")))
        out.push_back (fromRow (r));
    return out;
}

std::optional<Project> ProjectStore::find (const juce::String& id)
{
    const auto rows = db.query (juce::String (kSelect) + " WHERE id = ?1", { id });
    if (rows.empty())
        return std::nullopt;
    return fromRow (rows[0]);
}

juce::Result ProjectStore::open (const juce::String& id, Project* out)
{
    auto p = find (id);
    if (! p.has_value())
        return fail ("That project no longer exists.");
    if (p->trashed)
        return fail ("That project is in the trash. Restore it first.");
    if (! p->folder.isDirectory() && ! p->folder.createDirectory().wasOk())
        return fail ("The project's folder is missing and could not be created again: " + p->folder.getFullPathName());
    if (auto e = db.execute ("UPDATE projects SET last_opened = ?1 WHERE id = ?2", { juce::Time::currentTimeMillis(), id }); e.isNotEmpty())
        return fail (e);
    if (out != nullptr)
    {
        *out = *p;
        out->lastOpened = juce::Time::getCurrentTime();
    }
    return juce::Result::ok();
}

juce::Result ProjectStore::rename (const juce::String& id, const juce::String& newName)
{
    if (auto e = validateName (newName, id); e.isNotEmpty())
        return fail (e);
    if (auto e = db.execute ("UPDATE projects SET name = ?1, modified = ?2 WHERE id = ?3", { newName.trim(), juce::Time::currentTimeMillis(), id }); e.isNotEmpty())
        return fail (e);
    return db.changes() == 1 ? juce::Result::ok() : fail ("That project no longer exists.");
}

juce::Result ProjectStore::setNotes (const juce::String& id, const juce::String& notes)
{
    if (notes.length() > maxNotesLength)
        return fail ("The notes are too long (at most " + juce::String (maxNotesLength) + " characters).");
    if (auto e = db.execute ("UPDATE projects SET notes = ?1, modified = ?2 WHERE id = ?3", { notes, juce::Time::currentTimeMillis(), id }); e.isNotEmpty())
        return fail (e);
    return db.changes() == 1 ? juce::Result::ok() : fail ("That project no longer exists.");
}

juce::Result ProjectStore::moveToTrash (const juce::String& id)
{
    if (auto e = db.execute ("UPDATE projects SET trashed = ?1 WHERE id = ?2 AND trashed IS NULL", { juce::Time::currentTimeMillis(), id }); e.isNotEmpty())
        return fail (e);
    return db.changes() == 1 ? juce::Result::ok() : fail ("That project no longer exists or is already in the trash.");
}

juce::Result ProjectStore::restore (const juce::String& id)
{
    auto p = find (id);
    if (! p.has_value() || ! p->trashed)
        return fail ("That project is not in the trash.");
    auto name = p->name;
    for (int n = 2; nameTaken (name, id) && n < 1000; ++n)
        name = p->name.substring (0, maxNameLength - 12) + " (restored" + (n > 2 ? " " + juce::String (n - 1) : juce::String()) + ")";
    if (auto e = db.execute ("UPDATE projects SET trashed = NULL, name = ?1 WHERE id = ?2", { name, id }); e.isNotEmpty())
        return fail (e);
    return juce::Result::ok();
}

juce::Result ProjectStore::deletePermanently (const juce::String& id)
{
    auto p = find (id);
    if (! p.has_value())
        return fail ("That project no longer exists.");
    if (! p->trashed)
        return fail ("Move the project to the trash first.");
    // the folder goes to the recycle bin first: if that fails the record stays, so nothing is half-deleted
    if (p->folder.exists() && ! p->folder.moveToTrash())
        return fail ("The folder could not be moved to the recycle bin, so nothing was deleted: " + p->folder.getFullPathName());
    if (auto e = db.execute ("DELETE FROM projects WHERE id = ?1", { id }); e.isNotEmpty())
        return fail (e);
    return juce::Result::ok();
}

std::vector<ProjectItem> ProjectStore::items (const juce::String& id)
{
    std::vector<ProjectItem> out;
    const auto p = find (id);
    if (! p.has_value() || ! p->folder.isDirectory())
        return out;
    for (const auto& f : p->folder.findChildFiles (juce::File::findFiles, false))
        if (isAudioFile (f))
            out.push_back ({ f, f.getSize(), f.getLastModificationTime() });
    std::sort (out.begin(), out.end(), [] (const ProjectItem& a, const ProjectItem& b) { return a.modified.toMilliseconds() > b.modified.toMilliseconds(); });
    return out;
}

juce::Result ProjectStore::importFile (const juce::String& id, const juce::File& source, juce::File* copy)
{
    const auto p = find (id);
    if (! p.has_value() || p->trashed)
        return fail ("That project is not available.");
    if (! source.existsAsFile())
        return fail ("That file does not exist.");
    if (! isAudioFile (source))
        return fail ("Only WAV, AIFF, FLAC and OGG audio files can be added.");
    if (! p->folder.isDirectory() && ! p->folder.createDirectory().wasOk())
        return fail ("The project folder could not be created.");
    const auto target = clipio::uniqueFile (p->folder, clipio::safeName (source.getFileNameWithoutExtension()), source.getFileExtension());
    if (! source.copyFileTo (target))
        return fail ("The file could not be copied. Check the free space on the disk.");
    db.execute ("UPDATE projects SET modified = ?1 WHERE id = ?2", { juce::Time::currentTimeMillis(), id });
    if (copy != nullptr)
        *copy = target;
    return juce::Result::ok();
}

juce::Result ProjectStore::removeItem (const juce::String& id, const juce::File& file)
{
    const auto p = find (id);
    if (! p.has_value())
        return fail ("That project no longer exists.");
    // only plain audio files directly inside the project's own folder
    if (file.getParentDirectory() != p->folder || ! isAudioFile (file))
        return fail ("That file is not part of the project.");
    if (! file.existsAsFile())
        return fail ("That file no longer exists.");
    if (! file.moveToTrash())
        return fail ("The file could not be moved to the recycle bin, so it was not removed.");
    return juce::Result::ok();
}

std::optional<Project> ProjectStore::projectContaining (const juce::File& f)
{
    for (auto& p : list (false))
        if (f == p.folder || f.isAChildOf (p.folder))
            return p;
    return std::nullopt;
}
}
