#pragma once
#include <juce_core/juce_core.h>
#include <functional>
#include <memory>
#include <vector>

struct sqlite3;
struct sqlite3_stmt;

namespace amm
{
/** One value in a query: null, integer, real or text. */
struct DbValue
{
    enum class Type { null, integer, real, text } type = Type::null;
    juce::int64 i = 0;
    double r = 0.0;
    juce::String s;

    DbValue() = default;
    DbValue (int v) : type (Type::integer), i (v) {}
    DbValue (juce::int64 v) : type (Type::integer), i (v) {}
    DbValue (bool v) : type (Type::integer), i (v ? 1 : 0) {}
    DbValue (double v) : type (Type::real), r (v) {}
    DbValue (const juce::String& v) : type (Type::text), s (v) {}
    DbValue (const char* v) : type (Type::text), s (v) {}
    static DbValue null() { return {}; }
};

/** One result row (column values by index). */
struct DbRow
{
    std::vector<DbValue> cols;
    juce::int64 integer (size_t c) const { return c < cols.size() ? (cols[c].type == DbValue::Type::real ? (juce::int64) cols[c].r : cols[c].i) : 0; }
    double real (size_t c) const { return c < cols.size() ? (cols[c].type == DbValue::Type::real ? cols[c].r : (double) cols[c].i) : 0.0; }
    juce::String text (size_t c) const { return c < cols.size() ? cols[c].s : juce::String(); }
    bool isNull (size_t c) const { return c >= cols.size() || cols[c].type == DbValue::Type::null; }
};

/** Small RAII wrapper over SQLite: every statement is prepared with bound parameters (never built from text), errors come
    back as messages instead of crashing, and the schema is versioned with PRAGMA user_version migrations.
    Not thread-safe: use from the message thread only. */
class Database
{
public:
    Database();
    ~Database();
    Database (const Database&) = delete;
    Database& operator= (const Database&) = delete;

    /** Opens (creating if needed) a database file; ":memory:" gives a temporary one. Returns an error message or empty. */
    juce::String open (const juce::File& file);
    juce::String openInMemory();
    void close();
    bool isOpen() const noexcept { return db != nullptr; }

    /** Runs a statement that returns no rows. Returns an error message or empty. */
    juce::String execute (const juce::String& sql, const std::vector<DbValue>& params = {});
    /** Runs a query. `error` (optional) receives a message on failure. */
    std::vector<DbRow> query (const juce::String& sql, const std::vector<DbValue>& params = {}, juce::String* error = nullptr);

    juce::int64 lastInsertRowId() const;
    int changes() const;

    /** Runs `body` in a transaction: committed if it returns an empty string, rolled back (and the message returned) otherwise. */
    juce::String transaction (const std::function<juce::String()>& body);

    /** Applies migrations whose index is >= the stored user_version, each in its own transaction. Returns an error or empty. */
    juce::String migrate (const std::vector<juce::String>& migrations);
    int userVersion();

    static juce::String sqliteVersion();

private:
    juce::String bindAndStep (sqlite3_stmt*, const std::vector<DbValue>&, std::vector<DbRow>*);
    sqlite3* db = nullptr;
    juce::String openPath (const juce::String&);
    int depth = 0;
};
}
