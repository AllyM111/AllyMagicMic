#pragma once
#include <optional>
#include "Effects/EffectsSettings.h"
#include "Storage/Database.h"

namespace amm
{
/** A preset as the Voice Library shows it: one of the built-in presets or one the user made. */
struct PresetEntry
{
    juce::String id;
    juce::String name;
    juce::String description;
    bool builtIn = false;
    bool favourite = false;
    EffectsSettings fx;
    juce::Time created, modified;
};

/** The user's own presets and the favourites list, stored in the application database. Built-in presets are never stored or
    changed: they can be favourited and duplicated (a duplicate is a normal, editable user preset). */
class PresetStore
{
public:
    static constexpr int maxUserPresets = 500;
    static constexpr int maxNameLength = 60;
    static constexpr int maxDescriptionLength = 300;

    explicit PresetStore (Database& d) : db (d) {}

    std::vector<PresetEntry> all();                         // built-in first (in their own order), then the user's by name
    std::optional<PresetEntry> find (const juce::String& id);
    int userPresetCount();

    juce::Result create (const juce::String& name, const juce::String& description, const EffectsSettings&, juce::String* idOut = nullptr);
    juce::Result rename (const juce::String& id, const juce::String& newName);
    juce::Result setDescription (const juce::String& id, const juce::String& description);
    juce::Result updateEffects (const juce::String& id, const EffectsSettings&);
    juce::Result duplicate (const juce::String& id, juce::String* newIdOut = nullptr);
    juce::Result remove (const juce::String& id);
    juce::Result setFavourite (const juce::String& id, bool favourite);

    /** Empty when the name is acceptable (1..60 characters, not used by another preset, built-in or yours). */
    juce::String validateName (const juce::String& name, const juce::String& exceptId = {});
    /** "Name copy", "Name copy 2", ... guaranteed free. */
    juce::String uniqueName (const juce::String& base);

    /** Backup: all of the user's presets to one JSON file, and back. Import never overwrites: names are made unique. */
    juce::Result exportToFile (const juce::File&);
    juce::Result importFromFile (const juce::File&, int* importedCount = nullptr);

private:
    bool nameTaken (const juce::String& name, const juce::String& exceptId);
    Database& db;
};
}
