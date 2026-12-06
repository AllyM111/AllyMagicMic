#pragma once
#include "Database.h"

namespace amm
{
/** Every table the application keeps in its database, as ordered migrations. Never edit an existing entry: add a new one. */
const std::vector<juce::String>& schemaMigrations();

/** Opens (or creates) the application database and brings it to the current schema. Returns an error or empty. */
juce::String openAppDatabase (Database&, const juce::File&);
}
