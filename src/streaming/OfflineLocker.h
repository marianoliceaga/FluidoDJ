#pragma once

#include "streaming/StreamingTrack.h"

#include <map>

namespace bati
{

/** Tracks kept on disk so a subscriber can play them without a connection (Beatport
    Streaming calls this the offline library; Professional plans allow 1000 tracks).

    The locker lives in its own folder with an index file. Its tracks are only usable while
    the subscription is confirmed: each service must check it online at least every
    `recheckDays` days; past that, or when the user signs out or the plan stops allowing
    offline, the tracks stay hidden or are deleted. The files are kept exactly as the service
    delivered them: any encryption the service requires is applied by the provider before
    add() and undone in StreamingService before a deck reads the track. */
class OfflineLocker
{
public:
    static constexpr int recheckDays = 30;

    explicit OfflineLocker (juce::File folder);

    const juce::File& getFolder() const { return folder; }

    /** The tracks of one service, newest first. */
    std::vector<StreamingTrack> getTracks (const juce::String& provider) const;
    int count (const juce::String& provider) const;
    bool contains (const juce::String& uid) const { return entries.count (uid) > 0; }

    /** The stored file of a track, or a non-existent file. */
    juce::File getFile (const juce::String& uid) const;

    /** Where a download for the locker is written before add() (inside the folder, so
        add() only renames it). */
    juce::File makeTemporaryFile (const StreamingTrack&) const;

    /** Moves the downloaded file into the locker. Fails (and deletes the file) when the
        service already holds `limit` tracks. */
    bool add (const StreamingTrack&, const juce::File& downloaded, int limit, juce::String& error);

    bool remove (const juce::String& uid);

    /** Deletes every track of a service (sign-out, subscription ended). */
    void clear (const juce::String& provider);

    /** The subscription was confirmed online now: the tracks are usable for recheckDays. */
    void setVerified (const juce::String& provider, juce::int64 nowMs);
    juce::int64 getVerified (const juce::String& provider) const;

    /** True while the last confirmation is less than recheckDays old. */
    bool isUsable (const juce::String& provider, juce::int64 nowMs) const;

    /** Track details as stored in the index (public for the tests). */
    static juce::var toVar (const StreamingTrack&);
    static StreamingTrack fromVar (const juce::var&);

private:
    struct Entry
    {
        StreamingTrack track;
        juce::String fileName;
        juce::int64 added = 0;
    };

    void load();
    bool save() const;
    juce::File indexFile() const { return folder.getChildFile ("index.json"); }

    juce::File folder;
    std::map<juce::String, Entry> entries;         // by uid
    std::map<juce::String, juce::int64> verified;  // by provider
};

} // namespace bati
