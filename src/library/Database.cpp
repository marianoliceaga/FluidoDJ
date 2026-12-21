#include "library/Database.h"

#include <sqlite3.h>

namespace bati
{

Database::Database (const juce::String& path)
{
    if (sqlite3_open (path.toRawUTF8(), &db) != SQLITE_OK)
    {
        DBG ("Cannot open database: " << path);
        sqlite3_close (db);
        db = nullptr;
        return;
    }

    execute ("PRAGMA journal_mode=WAL;");
    execute ("PRAGMA foreign_keys=ON;");
}

Database::~Database()
{
    if (db != nullptr)
        sqlite3_close (db);
}

bool Database::execute (const char* sql)
{
    if (db == nullptr)
        return false;

    char* error = nullptr;
    const auto ok = sqlite3_exec (db, sql, nullptr, nullptr, &error) == SQLITE_OK;

    if (! ok)
    {
        DBG ("SQL error: " << (error != nullptr ? error : "?") << " in: " << sql);
        sqlite3_free (error);
    }

    return ok;
}

juce::int64 Database::lastInsertId() const
{
    return db != nullptr ? (juce::int64) sqlite3_last_insert_rowid (db) : 0;
}

void Database::transaction (const std::function<void()>& fn)
{
    // Nested calls run inside the outer transaction.
    if (transactionDepth++ == 0)
        execute ("BEGIN;");

    fn();

    if (--transactionDepth == 0)
        execute ("COMMIT;");
}

//== Statement ===================================================================
Database::Statement::Statement (Database& database, const char* sql)
{
    if (database.db == nullptr || sqlite3_prepare_v2 (database.db, sql, -1, &stmt, nullptr) != SQLITE_OK)
    {
        DBG ("SQL prepare failed: " << sql);
        stmt = nullptr;
        failed = true;
    }
}

Database::Statement::~Statement()
{
    sqlite3_finalize (stmt);
}

Database::Statement& Database::Statement::bind (int index, const juce::String& value)
{
    if (stmt != nullptr)
        sqlite3_bind_text (stmt, index, value.toRawUTF8(), -1, SQLITE_TRANSIENT);
    return *this;
}

Database::Statement& Database::Statement::bind (int index, juce::int64 value)
{
    if (stmt != nullptr)
        sqlite3_bind_int64 (stmt, index, (sqlite3_int64) value);
    return *this;
}

Database::Statement& Database::Statement::bind (int index, double value)
{
    if (stmt != nullptr)
        sqlite3_bind_double (stmt, index, value);
    return *this;
}

Database::Statement& Database::Statement::bindNull (int index)
{
    if (stmt != nullptr)
        sqlite3_bind_null (stmt, index);
    return *this;
}

Database::Statement& Database::Statement::bind (int index, const juce::MemoryBlock& value)
{
    if (stmt != nullptr)
        sqlite3_bind_blob (stmt, index, value.getData(), (int) value.getSize(), SQLITE_TRANSIENT);
    return *this;
}

bool Database::Statement::step()
{
    return stmt != nullptr && sqlite3_step (stmt) == SQLITE_ROW;
}

bool Database::Statement::run()
{
    if (stmt == nullptr)
        return false;

    int result;
    while ((result = sqlite3_step (stmt)) == SQLITE_ROW) {}
    sqlite3_reset (stmt);
    return result == SQLITE_DONE;
}

void Database::Statement::reset()
{
    if (stmt != nullptr)
    {
        sqlite3_reset (stmt);
        sqlite3_clear_bindings (stmt);
    }
}

juce::String Database::Statement::getString (int column) const
{
    const auto* text = stmt != nullptr ? sqlite3_column_text (stmt, column) : nullptr;
    return text != nullptr ? juce::String::fromUTF8 (reinterpret_cast<const char*> (text)) : juce::String();
}

juce::int64 Database::Statement::getInt (int column) const
{
    return stmt != nullptr ? (juce::int64) sqlite3_column_int64 (stmt, column) : 0;
}

double Database::Statement::getDouble (int column) const
{
    return stmt != nullptr ? sqlite3_column_double (stmt, column) : 0.0;
}

juce::MemoryBlock Database::Statement::getBlob (int column) const
{
    if (stmt == nullptr)
        return {};
    const auto* data = sqlite3_column_blob (stmt, column);
    const auto size = sqlite3_column_bytes (stmt, column);
    return data != nullptr && size > 0 ? juce::MemoryBlock (data, (size_t) size) : juce::MemoryBlock();
}

} // namespace bati
