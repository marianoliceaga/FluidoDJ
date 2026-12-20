#pragma once

#include <juce_core/juce_core.h>

#include <functional>

struct sqlite3;
struct sqlite3_stmt;

namespace bati
{

/** Minimal SQLite wrapper. Used only from the message thread. */
class Database
{
public:
    /** Opens (or creates) the database file. ":memory:" gives an in-memory one. */
    explicit Database (const juce::String& path);
    ~Database();

    bool isOpen() const { return db != nullptr; }

    /** A prepared statement; bind with 1-based indexes, then step(). */
    class Statement
    {
    public:
        Statement (Database&, const char* sql);
        ~Statement();

        Statement& bind (int index, const juce::String&);
        Statement& bind (int index, juce::int64);
        Statement& bind (int index, double);
        Statement& bindNull (int index);
        Statement& bind (int index, const juce::MemoryBlock&);

        /** Returns true while there is a row to read. */
        bool step();
        /** Runs to completion; returns false on error. */
        bool run();
        void reset();

        juce::String getString (int column) const;
        juce::int64 getInt (int column) const;
        double getDouble (int column) const;
        juce::MemoryBlock getBlob (int column) const;

    private:
        sqlite3_stmt* stmt = nullptr;
        bool failed = false;
    };

    bool execute (const char* sql);
    juce::int64 lastInsertId() const;

    /** Runs fn inside a transaction (much faster for many writes). Calls can nest. */
    void transaction (const std::function<void()>& fn);

private:
    sqlite3* db = nullptr;
    int transactionDepth = 0;

    JUCE_DECLARE_NON_COPYABLE (Database)
};

} // namespace bati
