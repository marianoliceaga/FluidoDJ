#include "library/History.h"

namespace bati
{

namespace
{
    juce::String csvField (const juce::String& text)
    {
        // Quote everything; double any quotes inside.
        return "\"" + text.replace ("\"", "\"\"") + "\"";
    }
}

History::History (Database& database)
    : db (database)
{
    db.execute ("CREATE TABLE IF NOT EXISTS sessions (id INTEGER PRIMARY KEY, started INTEGER, last_activity INTEGER);");
    db.execute ("CREATE TABLE IF NOT EXISTS plays (id INTEGER PRIMARY KEY, session INTEGER, played_at INTEGER,"
                " deck INTEGER, path TEXT, artist TEXT, title TEXT);");
    db.execute ("ALTER TABLE plays ADD COLUMN source TEXT DEFAULT '';"); // fails harmlessly once added
}

History::~History()
{
    if (currentSession != 0)
        touch (juce::Time::getCurrentTime());
}

void History::touch (juce::Time now)
{
    // Never move the last activity backwards (e.g. if the system clock changes).
    lastActivity = juce::jmax (lastActivity, now.toMilliseconds());

    Database::Statement (db, "UPDATE sessions SET last_activity = ? WHERE id = ?;")
        .bind (1, lastActivity)
        .bind (2, currentSession)
        .run();
}

void History::beginSession (juce::Time now)
{
    playedThisSession.clear();
    currentSession = 0;
    lastActivity = 0;

    Database::Statement last (db, "SELECT id, last_activity FROM sessions ORDER BY id DESC LIMIT 1;");

    if (last.step() && now.toMilliseconds() - last.getInt (1) < continueWithinMs)
    {
        currentSession = last.getInt (0);
        lastActivity = last.getInt (1);

        Database::Statement plays (db, "SELECT path FROM plays WHERE session = ?;");
        plays.bind (1, currentSession);
        while (plays.step())
            playedThisSession.insert (plays.getString (0));
    }
    else
    {
        Database::Statement (db, "INSERT INTO sessions (started, last_activity) VALUES (?, ?);")
            .bind (1, now.toMilliseconds())
            .bind (2, now.toMilliseconds())
            .run();
        currentSession = db.lastInsertId();
    }

    touch (now);
    sendChangeMessage();
}

void History::recordPlay (const TrackInfo& track, int deck, juce::Time when)
{
    if (currentSession == 0)
        beginSession (when);

    // A streamed track's file is a temporary download: its page is kept instead.
    Database::Statement (db, "INSERT INTO plays (session, played_at, deck, path, artist, title, source) VALUES (?, ?, ?, ?, ?, ?, ?);")
        .bind (1, currentSession)
        .bind (2, when.toMilliseconds())
        .bind (3, (juce::int64) deck)
        .bind (4, track.isStreamed() ? track.sourceUrl : track.file.getFullPathName())
        .bind (5, track.artist)
        .bind (6, track.getTitleOrFileName())
        .bind (7, track.source)
        .run();

    playedThisSession.insert (track.isStreamed() ? track.sourceUrl : track.file.getFullPathName());
    touch (when);
    sendChangeMessage();
}

std::vector<History::Session> History::getSessions() const
{
    std::vector<Session> sessions;
    Database::Statement query (db, "SELECT s.id, s.started, COUNT(p.id) FROM sessions s"
                                   " LEFT JOIN plays p ON p.session = s.id"
                                   " GROUP BY s.id HAVING COUNT(p.id) > 0 OR s.id = ?"
                                   " ORDER BY s.id DESC;");
    query.bind (1, currentSession);

    while (query.step())
        sessions.push_back ({ query.getInt (0), juce::Time (query.getInt (1)), (int) query.getInt (2) });

    return sessions;
}

std::vector<History::Play> History::getPlays (juce::int64 session) const
{
    std::vector<Play> plays;
    Database::Statement query (db, "SELECT played_at, deck, artist, title, path, source FROM plays WHERE session = ? ORDER BY played_at;");
    query.bind (1, session);

    while (query.step())
    {
        Play p;
        p.time   = juce::Time (query.getInt (0));
        p.deck   = (int) query.getInt (1);
        p.artist = query.getString (2);
        p.title  = query.getString (3);
        p.source = query.getString (5);

        if (p.source.isNotEmpty())
            p.sourceUrl = query.getString (4);
        else if (juce::File::isAbsolutePath (query.getString (4)))
            p.file = juce::File (query.getString (4));

        plays.push_back (std::move (p));
    }

    return plays;
}

std::unordered_map<juce::String, juce::int64> History::getLastPlayed() const
{
    std::unordered_map<juce::String, juce::int64> result;
    Database::Statement query (db, "SELECT path, MAX(played_at) FROM plays WHERE source = '' OR source IS NULL GROUP BY path;");

    while (query.step())
        result[query.getString (0)] = query.getInt (1);

    return result;
}

bool History::wasPlayedThisSession (const juce::File& file) const
{
    return wasPlayedThisSession (file.getFullPathName());
}

bool History::wasPlayedThisSession (const juce::String& location) const
{
    return location.isNotEmpty() && playedThisSession.count (location) > 0;
}

juce::String History::toText (const std::vector<Play>& plays, juce::Time sessionStart)
{
    juce::String text;
    text << "FluidoDJ - " << sessionStart.formatted ("%d/%m/%Y %H:%M") << juce::newLine << juce::newLine;

    int number = 1;
    for (const auto& p : plays)
    {
        text << juce::String (number++).paddedLeft ('0', 2) << ". " << p.time.formatted ("%H:%M") << "  ";
        text << (p.artist.isNotEmpty() ? p.artist + " - " + p.title : p.title);
        if (p.source.isNotEmpty())
            text << " [" << p.source << "]";
        text << juce::newLine;
    }

    return text;
}

juce::String History::toCsv (const std::vector<Play>& plays)
{
    juce::String csv ("Number,Time,Deck,Artist,Title,File,Source\r\n");

    int number = 1;
    for (const auto& p : plays)
        csv << number++ << "," << csvField (p.time.formatted ("%Y-%m-%d %H:%M:%S")) << ","
            << (p.deck == 0 ? "A" : "B") << "," << csvField (p.artist) << "," << csvField (p.title) << ","
            << csvField (p.getLocation()) << "," << csvField (p.source) << "\r\n";

    return csv;
}

} // namespace bati
