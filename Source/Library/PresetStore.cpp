#include "PresetStore.h"
#include <set>
#include "EffectsJson.h"
#include "Effects/VoicePreset.h"

namespace amm
{
static juce::Result fail (const juce::String& m) { return juce::Result::fail (m); }

static PresetEntry fromRow (const DbRow& r)
{
    PresetEntry e;
    e.id = r.text (0);
    e.name = r.text (1);
    e.description = r.text (2);
    e.fx = effectsjson::fromJson (r.text (3)).value_or (EffectsSettings());
    e.created = juce::Time (r.integer (4));
    e.modified = juce::Time (r.integer (5));
    return e;
}

static const char* const kSelect = "SELECT id, name, description, config, created, modified FROM user_presets";

std::vector<PresetEntry> PresetStore::all()
{
    std::vector<PresetEntry> result;
    std::set<juce::String> favourites;
    for (auto& r : db.query ("SELECT preset_id FROM favourites"))
        favourites.insert (r.text (0));

    for (const auto& p : presets::all())
    {
        PresetEntry e;
        e.id = p.id;
        e.name = p.name;
        e.description = p.description;
        e.builtIn = true;
        e.favourite = favourites.count (p.id) > 0;
        e.fx = p.toEffects();
        result.push_back (std::move (e));
    }
    for (auto& r : db.query (juce::String (kSelect) + " ORDER BY name COLLATE NOCASE"))
    {
        auto e = fromRow (r);
        e.favourite = favourites.count (e.id) > 0;
        result.push_back (std::move (e));
    }
    return result;
}

std::optional<PresetEntry> PresetStore::find (const juce::String& id)
{
    for (auto& e : all())
        if (e.id == id)
            return e;
    return std::nullopt;
}

int PresetStore::userPresetCount()
{
    const auto rows = db.query ("SELECT count(*) FROM user_presets");
    return rows.empty() ? 0 : (int) rows[0].integer (0);
}

bool PresetStore::nameTaken (const juce::String& name, const juce::String& exceptId)
{
    for (const auto& p : presets::all())
        if (p.id != exceptId && p.name.equalsIgnoreCase (name))
            return true;
    const auto rows = db.query ("SELECT count(*) FROM user_presets WHERE name = ?1 COLLATE NOCASE AND id <> ?2", { name, exceptId });
    return ! rows.empty() && rows[0].integer (0) > 0;
}

juce::String PresetStore::validateName (const juce::String& raw, const juce::String& exceptId)
{
    const auto name = raw.trim();
    if (name.isEmpty())
        return "Give the preset a name.";
    if (name.length() > maxNameLength)
        return "The name is too long (at most " + juce::String (maxNameLength) + " characters).";
    if (name.containsAnyOf ("\r\n\t"))
        return "The name cannot contain line breaks or tabs.";
    if (nameTaken (name, exceptId))
        return "There is already a preset called \"" + name + "\". Choose another name.";
    return {};
}

juce::String PresetStore::uniqueName (const juce::String& base)
{
    auto root = base.trim().substring (0, maxNameLength - 12);
    if (root.isEmpty())
        root = "Preset";
    if (! nameTaken (root, {}))
        return root;
    for (int n = 1; n < 10000; ++n)
    {
        const auto candidate = root + (n == 1 ? " copy" : " copy " + juce::String (n));
        if (! nameTaken (candidate, {}))
            return candidate;
    }
    return root + " " + juce::Uuid().toString().substring (0, 6);
}

juce::Result PresetStore::create (const juce::String& name, const juce::String& description, const EffectsSettings& fx, juce::String* idOut)
{
    if (auto e = validateName (name); e.isNotEmpty())
        return fail (e);
    if (description.length() > maxDescriptionLength)
        return fail ("The description is too long (at most " + juce::String (maxDescriptionLength) + " characters).");
    if (userPresetCount() >= maxUserPresets)
        return fail ("You have reached the limit of " + juce::String (maxUserPresets) + " presets. Delete some first.");
    const auto id = juce::Uuid().toString();
    const auto now = juce::Time::currentTimeMillis();
    if (auto e = db.execute ("INSERT INTO user_presets (id, name, description, config, created, modified) VALUES (?1, ?2, ?3, ?4, ?5, ?5)",
                             { id, name.trim(), description.trim(), effectsjson::toJson (fx), now }); e.isNotEmpty())
        return fail ("The preset could not be saved: " + e);
    if (idOut != nullptr)
        *idOut = id;
    return juce::Result::ok();
}

juce::Result PresetStore::rename (const juce::String& id, const juce::String& newName)
{
    for (const auto& p : presets::all())
        if (p.id == id)
            return fail ("Built-in presets cannot be renamed. Duplicate it to make your own copy.");
    if (auto e = validateName (newName, id); e.isNotEmpty())
        return fail (e);
    if (auto e = db.execute ("UPDATE user_presets SET name = ?1, modified = ?2 WHERE id = ?3", { newName.trim(), juce::Time::currentTimeMillis(), id }); e.isNotEmpty())
        return fail (e);
    return db.changes() == 1 ? juce::Result::ok() : fail ("That preset no longer exists.");
}

juce::Result PresetStore::setDescription (const juce::String& id, const juce::String& description)
{
    if (description.length() > maxDescriptionLength)
        return fail ("The description is too long (at most " + juce::String (maxDescriptionLength) + " characters).");
    if (auto e = db.execute ("UPDATE user_presets SET description = ?1, modified = ?2 WHERE id = ?3", { description.trim(), juce::Time::currentTimeMillis(), id }); e.isNotEmpty())
        return fail (e);
    return db.changes() == 1 ? juce::Result::ok() : fail ("That preset cannot be changed (it is built in or no longer exists).");
}

juce::Result PresetStore::updateEffects (const juce::String& id, const EffectsSettings& fx)
{
    if (auto e = db.execute ("UPDATE user_presets SET config = ?1, modified = ?2 WHERE id = ?3", { effectsjson::toJson (fx), juce::Time::currentTimeMillis(), id }); e.isNotEmpty())
        return fail (e);
    return db.changes() == 1 ? juce::Result::ok() : fail ("That preset cannot be changed (it is built in or no longer exists).");
}

juce::Result PresetStore::duplicate (const juce::String& id, juce::String* newIdOut)
{
    const auto source = find (id);
    if (! source.has_value())
        return fail ("That preset no longer exists.");
    return create (uniqueName (source->name), source->description, source->fx, newIdOut);
}

juce::Result PresetStore::remove (const juce::String& id)
{
    for (const auto& p : presets::all())
        if (p.id == id)
            return fail ("Built-in presets cannot be deleted.");
    const auto err = db.transaction ([&]() -> juce::String
    {
        if (auto e = db.execute ("DELETE FROM user_presets WHERE id = ?1", { id }); e.isNotEmpty())
            return e;
        if (db.changes() != 1)
            return "That preset no longer exists.";
        return db.execute ("DELETE FROM favourites WHERE preset_id = ?1", { id });
    });
    return err.isEmpty() ? juce::Result::ok() : fail (err);
}

juce::Result PresetStore::setFavourite (const juce::String& id, bool favourite)
{
    if (! find (id).has_value())
        return fail ("That preset no longer exists.");
    const auto e = favourite ? db.execute ("INSERT OR IGNORE INTO favourites (preset_id) VALUES (?1)", { id })
                             : db.execute ("DELETE FROM favourites WHERE preset_id = ?1", { id });
    return e.isEmpty() ? juce::Result::ok() : fail (e);
}

juce::Result PresetStore::exportToFile (const juce::File& file)
{
    juce::Array<juce::var> list;
    for (auto& e : db.query (juce::String (kSelect) + " ORDER BY name COLLATE NOCASE"))
    {
        auto p = fromRow (e);
        auto* o = new juce::DynamicObject();
        o->setProperty ("name", p.name);
        o->setProperty ("description", p.description);
        o->setProperty ("effects", effectsjson::toVar (p.fx));
        list.add (juce::var (o));
    }
    auto* root = new juce::DynamicObject();
    root->setProperty ("format", "AllyMagicMic.presets");
    root->setProperty ("version", 1);
    root->setProperty ("presets", list);
    file.getParentDirectory().createDirectory();
    if (! file.replaceWithText (juce::JSON::toString (juce::var (root), false), false, false, "\n"))
        return fail ("The backup could not be written to " + file.getFullPathName());
    return juce::Result::ok();
}

juce::Result PresetStore::importFromFile (const juce::File& file, int* importedCount)
{
    if (importedCount != nullptr) *importedCount = 0;
    if (! file.existsAsFile())
        return fail ("That file does not exist.");
    if (file.getSize() > 20 * 1024 * 1024)
        return fail ("That file is too large to be a preset backup.");
    juce::var parsed;
    if (auto r = juce::JSON::parse (file.loadFileAsString(), parsed); r.failed())
        return fail ("That file is not a preset backup: " + r.getErrorMessage());
    auto* root = parsed.getDynamicObject();
    if (root == nullptr || root->getProperty ("format").toString() != "AllyMagicMic.presets" || root->getProperty ("presets").getArray() == nullptr)
        return fail ("That file is not an Ally Magic Mic preset backup.");

    struct Item { juce::String name, description; EffectsSettings fx; };
    std::vector<Item> items;
    for (const auto& v : *root->getProperty ("presets").getArray())
    {
        auto* o = v.getDynamicObject();
        if (o == nullptr) continue;
        auto fx = effectsjson::fromVar (o->getProperty ("effects"));
        if (! fx.has_value()) continue;
        items.push_back ({ o->getProperty ("name").toString().trim().substring (0, maxNameLength), o->getProperty ("description").toString().substring (0, maxDescriptionLength), *fx });
    }
    if (items.empty())
        return fail ("There are no presets in that file.");
    if (userPresetCount() + (int) items.size() > maxUserPresets)
        return fail ("Importing " + juce::String ((int) items.size()) + " presets would go over the limit of " + juce::String (maxUserPresets) + ".");

    int added = 0;
    const auto err = db.transaction ([&]() -> juce::String
    {
        for (auto& it : items)
        {
            const auto r = create (uniqueName (it.name.isEmpty() ? juce::String ("Imported preset") : it.name), it.description, it.fx);
            if (r.failed())
                return r.getErrorMessage();
            ++added;
        }
        return {};
    });
    if (err.isNotEmpty())
        return fail (err);
    if (importedCount != nullptr) *importedCount = added;
    return juce::Result::ok();
}
}
