#pragma once

#include <juce_events/juce_events.h>

#include "library/CollectionImporter.h"
#include "library/Database.h"
#include "library/Playlists.h"
#include "library/TrackInfo.h"

#include <array>
#include <functional>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace bati
{

/** The track collection: music folders chosen by the user, scanned in the
    background, kept in the database and in memory for fast searching. */
class Library : public juce::ChangeBroadcaster
{
public:
    explicit Library (Database&);
    ~Library() override;

    static juce::String getSupportedWildcard() { return "*.mp3;*.wav;*.aif;*.aiff;*.flac"; }
    static bool isSupportedFile (const juce::File&);

    /** Called for each audio file found by forEachAudioFile, with the music folder it was
        found under, its date (ms) and size. Returns false to stop the walk. */
    using AudioFileVisitor = std::function<bool (const juce::File& file, const juce::File& musicFolder,
                                                 juce::int64 modified, juce::int64 size)>;

    /** Walks the folders and all their subfolders for supported audio files. Follows
        symbolic links and junctions (skipping ones that loop back) and Windows shortcuts
        (.lnk) to folders or audio files. Each file is reported once. Returns false if
        the visitor stopped the walk. */
    static bool forEachAudioFile (const juce::Array<juce::File>& folders, const AudioFileVisitor&);

    const std::vector<TrackInfo>& getTracks() const { return tracks; }
    const TrackInfo* findTrack (const juce::File&) const;

    juce::Array<juce::File> getFolders() const;
    void addFolder (const juce::File&);
    void removeFolder (const juce::File&);

    /** Scans all folders in the background: adds new files, re-reads changed ones,
        removes deleted ones. Only files whose date or size changed are re-read. */
    void rescan();
    bool isScanning() const { return scanner != nullptr; }

    /** Takes tracks out of the collection without touching the files. They stay out when
        the folders are scanned again or imported again, until restoreRemovedTracks().
        Their hotcues are deleted. Returns how many were removed. */
    int removeTracks (const juce::Array<juce::File>&);

    /** Brings every removed track back (and rescans, to catch files changed meanwhile). */
    void restoreRemovedTracks();

    int getRemovedCount() const { return (int) removedPaths.size(); }
    bool isRemoved (const juce::File& f) const { return removedPaths.count (f.getFullPathName()) > 0; }

    /** Hotcues of a file (seconds, -1 = empty); any file, in the collection or not. */
    std::array<double, 8> getHotcues (const juce::File&) const;
    void setHotcues (const juce::File&, const std::array<double, 8>&);

    /** Stores an analysis result (and the file's new date/size if its tags were rewritten). */
    void applyAnalysis (const juce::File&, double bpm, const MusicalKey&, double firstBeat = -1.0,
                        const TempoMap& = {});

    /** Stores the phrases and vocals that are known (TrackInfo::takeMarks), and the file's
        new date/size if they were written to it. */
    void applyMarks (const juce::File&, const PhraseMap&, const VocalMap&);

    /** Stores a genre found for a track (and the file's new date/size if it was written). */
    void applyGenre (const juce::File&, const juce::String& genre, const juce::String& source, const juce::String& url);
    int getScannedCount() const { return scannedCount; }

    //== Import from other apps =====================================================
    struct ImportResult { int added = 0, completed = 0, unchanged = 0, missing = 0; };

    /** Adds the tracks to the collection and fills in BPM, key and grid that are still
        unknown here (never overwrites). Files that don't exist are skipped. Imported
        tracks stay in the collection even if they are outside the music folders.
        Tags of new files are read on a background thread; `done` runs on the message thread. */
    void importTracks (std::vector<CollectionImporter::Track>, std::function<void (ImportResult)> done);

    /** Same, synchronously (tests). */
    ImportResult importTracksNow (const std::vector<CollectionImporter::Track>&);

    bool isImporting() const { return importing; }

    /** The user's playlists (kept in the same database). */
    Playlists& getPlaylists() { return playlists; }

private:
    class Scanner;

    void loadFromDatabase();
    static std::vector<TrackInfo> readNewFiles (const std::vector<CollectionImporter::Track>&, const juce::StringArray& known);
    ImportResult applyImport (const std::vector<CollectionImporter::Track>&, std::vector<TrackInfo> newFiles);
    void store (const TrackInfo&, const juce::Array<juce::File>& folders, const juce::String& linkedFrom = {});
    void applyBatch (std::vector<TrackInfo> changed, std::unordered_map<juce::String, juce::String> linkedFrom, int scannedSoFar);
    void finishScan (juce::StringArray seenPaths, bool completed);

    Database& db;
    Playlists playlists { db };
    std::vector<TrackInfo> tracks;
    std::unordered_map<juce::String, size_t> indexByPath;
    std::unordered_set<juce::String> removedPaths; // taken out by the user (rows kept with removed = 1)
    std::unique_ptr<Scanner> scanner;
    int scannedCount = 0;
    bool rescanPending = false;
    bool importing = false;

    JUCE_DECLARE_WEAK_REFERENCEABLE (Library)
    JUCE_DECLARE_NON_COPYABLE (Library)
};

} // namespace bati
