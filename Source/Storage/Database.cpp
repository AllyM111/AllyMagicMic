#include "Database.h"
#include <sqlite3.h>

namespace amm
{
Database::Database() = default;
Database::~Database() { close(); }

void Database::close()
{
    if (db != nullptr)
    {
        sqlite3_close_v2 (db);
        db = nullptr;
    }
    depth = 0;
}

juce::String Database::sqliteVersion() { return sqlite3_libversion(); }

juce::String Database::open (const juce::File& file)
{
    close();
    const auto dir = file.getParentDirectory();
    if (! dir.exists() && ! dir.createDirectory().wasOk())
        return "The folder for the database could not be created: " + dir.getFullPathName();
    return openPath (file.getFullPathName());
}

juce::String Database::openPath (const juce::String& path)
{
    close();
    if (sqlite3_open_v2 (path.toRawUTF8(), &db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX, nullptr) != SQLITE_OK)
    {
        const juce::String msg = db != nullptr ? sqlite3_errmsg (db) : "out of memory";
        close();
        return "The database could not be opened: " + msg;
    }
    sqlite3_busy_timeout (db, 2000);
    if (auto e = execute ("PRAGMA foreign_keys = ON"); e.isNotEmpty()) { close(); return e; }
    // a damaged file only shows up when it is first read
    juce::String err;
    query ("SELECT count(*) FROM sqlite_master", {}, &err);
    if (err.isNotEmpty())
    {
        close();
        return "The database file is damaged or is not a database: " + err;
    }
    return {};
}

juce::String Database::openInMemory() { return openPath (":memory:"); }

juce::String Database::bindAndStep (sqlite3_stmt* st, const std::vector<DbValue>& params, std::vector<DbRow>* rows)
{
    for (size_t i = 0; i < params.size(); ++i)
    {
        const int idx = (int) i + 1;
        const auto& p = params[i];
        int rc = SQLITE_OK;
        switch (p.type)
        {
            case DbValue::Type::null:    rc = sqlite3_bind_null (st, idx); break;
            case DbValue::Type::integer: rc = sqlite3_bind_int64 (st, idx, p.i); break;
            case DbValue::Type::real:    rc = sqlite3_bind_double (st, idx, p.r); break;
            case DbValue::Type::text:    rc = sqlite3_bind_text (st, idx, p.s.toRawUTF8(), -1, SQLITE_TRANSIENT); break;
        }
        if (rc != SQLITE_OK)
            return juce::String ("Could not bind a value: ") + sqlite3_errmsg (db);
    }
    for (;;)
    {
        const int rc = sqlite3_step (st);
        if (rc == SQLITE_DONE)
            return {};
        if (rc != SQLITE_ROW)
            return sqlite3_errmsg (db);
        if (rows != nullptr)
        {
            DbRow row;
            const int n = sqlite3_column_count (st);
            for (int c = 0; c < n; ++c)
            {
                DbValue v;
                switch (sqlite3_column_type (st, c))
                {
                    case SQLITE_INTEGER: v = DbValue ((juce::int64) sqlite3_column_int64 (st, c)); break;
                    case SQLITE_FLOAT:   v = DbValue (sqlite3_column_double (st, c)); break;
                    case SQLITE_TEXT:    v = DbValue (juce::String::fromUTF8 ((const char*) sqlite3_column_text (st, c))); break;
                    default:             break;
                }
                row.cols.push_back (std::move (v));
            }
            rows->push_back (std::move (row));
        }
    }
}

juce::String Database::execute (const juce::String& sql, const std::vector<DbValue>& params)
{
    if (db == nullptr)
        return "The database is not open.";
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2 (db, sql.toRawUTF8(), -1, &st, nullptr) != SQLITE_OK)
        return juce::String (sqlite3_errmsg (db));
    const auto err = bindAndStep (st, params, nullptr);
    sqlite3_finalize (st);
    return err;
}

std::vector<DbRow> Database::query (const juce::String& sql, const std::vector<DbValue>& params, juce::String* error)
{
    std::vector<DbRow> rows;
    if (error != nullptr) error->clear();
    if (db == nullptr)
    {
        if (error != nullptr) *error = "The database is not open.";
        return rows;
    }
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2 (db, sql.toRawUTF8(), -1, &st, nullptr) != SQLITE_OK)
    {
        if (error != nullptr) *error = sqlite3_errmsg (db);
        return rows;
    }
    const auto err = bindAndStep (st, params, &rows);
    sqlite3_finalize (st);
    if (err.isNotEmpty())
    {
        rows.clear();
        if (error != nullptr) *error = err;
    }
    return rows;
}

juce::int64 Database::lastInsertRowId() const { return db != nullptr ? (juce::int64) sqlite3_last_insert_rowid (db) : 0; }
int Database::changes() const { return db != nullptr ? sqlite3_changes (db) : 0; }

juce::String Database::transaction (const std::function<juce::String()>& body)
{
    if (db == nullptr)
        return "The database is not open.";
    const bool outer = depth == 0;
    const auto savepoint = "amm_sp_" + juce::String (depth);
    if (auto e = execute (outer ? "BEGIN IMMEDIATE" : "SAVEPOINT " + savepoint); e.isNotEmpty())
        return e;
    ++depth;
    const auto err = body();
    --depth;
    if (err.isEmpty())
        return execute (outer ? "COMMIT" : "RELEASE " + savepoint);
    if (outer)
        execute ("ROLLBACK");
    else
    {
        execute ("ROLLBACK TO " + savepoint);
        execute ("RELEASE " + savepoint);
    }
    return err;
}

int Database::userVersion()
{
    const auto rows = query ("PRAGMA user_version");
    return rows.empty() ? 0 : (int) rows[0].integer (0);
}

juce::String Database::migrate (const std::vector<juce::String>& migrations)
{
    const int current = userVersion();
    if (current > (int) migrations.size())
        return "This data was created by a newer version of Ally Magic Mic (schema " + juce::String (current) + "). Update the app to open it.";
    for (int v = current; v < (int) migrations.size(); ++v)
    {
        const auto err = transaction ([&]() -> juce::String
        {
            for (const auto& statement : juce::StringArray::fromTokens (migrations[(size_t) v], ";", ""))
                if (statement.trim().isNotEmpty())
                    if (auto e = execute (statement); e.isNotEmpty())
                        return e;
            return execute ("PRAGMA user_version = " + juce::String (v + 1));
        });
        if (err.isNotEmpty())
            return "Upgrading the data to version " + juce::String (v + 1) + " failed: " + err;
    }
    return {};
}
}
