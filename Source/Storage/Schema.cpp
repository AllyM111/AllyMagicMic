#include "Schema.h"

namespace amm
{
const std::vector<juce::String>& schemaMigrations()
{
    static const std::vector<juce::String> m = {
        // 1: voice library and projects
        "CREATE TABLE user_presets ("
        "  id TEXT PRIMARY KEY, name TEXT NOT NULL, description TEXT NOT NULL DEFAULT '', config TEXT NOT NULL,"
        "  created INTEGER NOT NULL, modified INTEGER NOT NULL);"
        "CREATE TABLE favourites (preset_id TEXT PRIMARY KEY);"
        "CREATE TABLE projects ("
        "  id TEXT PRIMARY KEY, name TEXT NOT NULL, folder TEXT NOT NULL, notes TEXT NOT NULL DEFAULT '',"
        "  created INTEGER NOT NULL, modified INTEGER NOT NULL, last_opened INTEGER NOT NULL, trashed INTEGER);"
        "CREATE INDEX projects_recent ON projects (last_opened DESC)"
    };
    return m;
}

juce::String openAppDatabase (Database& db, const juce::File& file)
{
    if (auto e = db.open (file); e.isNotEmpty())
        return e;
    if (auto e = db.migrate (schemaMigrations()); e.isNotEmpty())
    {
        db.close();
        return e;
    }
    return {};
}
}
