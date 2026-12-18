#pragma once

#include <juce_events/juce_events.h>

#include "library/Database.h"
#include "library/TrackInfo.h"

#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace bati
{

/** Played tracks, grouped in sessions (one per app launch; reopening within an hour
    continues the previous one). */
class History : public juce::ChangeBroadcaster
{
public:
    struct Session
    {
        juce::int64 id = 0;
        juce::Time started;
        int numPlays = 0;
    };

    struct Play
    {
        juce::Time time;
        int deck = 0;
        juce::String artist, title;
        juce::File file;              // local tracks
        juce::String source, sourceUrl; // streamed tracks: service and track page (no file)

        /** The file's path, or the track's page for a streamed track. */
        juce::String getLocation() const { return source.isNotEmpty() ? sourceUrl : file.getFullPathName(); }
    };

    static constexpr juce::int64 continueWithinMs = 60 * 60 * 1000;

    explicit History (Database&);
    ~History() override;

    /** Starts a new session, or continues the last one if it was active within an hour. */
    void beginSession (juce::Time now = juce::Time::getCurrentTime());
    juce::int64 getCurrentSession() const { return currentSession; }

    void recordPlay (const TrackInfo&, int deck, juce::Time when = juce::Time::getCurrentTime());

    /** Sessions with at least one play, plus the current one; newest first. */
    std::vector<Session> getSessions() const;
    std::vector<Play> getPlays (juce::int64 session) const;

    /** When each local file was last played (ms since epoch), by full path. */
    std::unordered_map<juce::String, juce::int64> getLastPlayed() const;

    bool wasPlayedThisSession (const juce::File&) const;
    /** By file path, or by page URL for streamed tracks. */
    bool wasPlayedThisSession (const juce::String& location) const;

    static juce::String toText (const std::vector<Play>&, juce::Time sessionStart);
    static juce::String toCsv (const std::vector<Play>&);

private:
    void touch (juce::Time now);

    Database& db;
    juce::int64 currentSession = 0;
    juce::int64 lastActivity = 0; // ms since epoch
    std::unordered_set<juce::String> playedThisSession;

    JUCE_DECLARE_NON_COPYABLE (History)
};

} // namespace bati
