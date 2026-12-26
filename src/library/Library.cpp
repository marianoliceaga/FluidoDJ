#include "library/Library.h"

#include "library/TagReader.h"

#include <algorithm>
#include <unordered_set>

namespace bati
{

namespace
{
    constexpr int batchSize = 100;

    TrackInfo readRow (const Database::Statement& row)
    {
        TrackInfo t;
        t.file     = juce::File (row.getString (0));
        t.modified = row.getInt (1);
        t.size     = row.getInt (2);
        t.artist   = row.getString (3);
        t.title    = row.getString (4);
        t.bpm      = row.getDouble (5);
        t.key      = MusicalKey::parse (row.getString (6));
        t.duration = row.getDouble (7);
        t.firstBeat = row.getDouble (8);
        t.genre    = row.getString (9);
        t.genreSource = row.getString (10);
        t.genreUrl = row.getString (11);
        t.album    = row.getString (12);
        if (t.hasGrid())
            t.tempoMap = TempoMap::fromString (row.getString (14));
        t.phrases = PhraseMap::fromString (row.getString (15));
        t.vocals = VocalMap::fromString (row.getString (16));
        return t;
    }
}

//== Scanner =====================================================================
class Library::Scanner : public juce::Thread
{
public:
    Scanner (Library& owner, juce::Array<juce::File> foldersToScan,
             std::unordered_map<juce::String, std::pair<juce::int64, juce::int64>> knownFiles,
             std::unordered_set<juce::String> removedFiles)
        : juce::Thread ("Library scanner"),
          library (&owner),
          folders (std::move (foldersToScan)),
          known (std::move (knownFiles)),
          removed (std::move (removedFiles))
    {
    }

    void run() override
    {
        juce::StringArray seen;
        std::vector<TrackInfo> batch;
        std::unordered_map<juce::String, juce::String> linkedFrom;
        int scanned = 0;

        const auto send = [&]
        {
            juce::MessageManager::callAsync ([lib = library, changed = std::move (batch),
                                              linked = std::move (linkedFrom), scanned]() mutable
            {
                if (auto* l = lib.get())
                    l->applyBatch (std::move (changed), std::move (linked), scanned);
            });
            batch.clear();
            linkedFrom.clear();
        };

        const auto completed = forEachAudioFile (folders, [&] (const juce::File& file, const juce::File& musicFolder,
                                                               juce::int64 modified, juce::int64 size)
        {
            if (threadShouldExit())
                return false;

            const auto path = file.getFullPathName();
            seen.add (path);
            ++scanned;

            if (removed.count (path) > 0) // taken out of the collection by the user
                return true;

            const auto it = known.find (path);

            if (it == known.end() || it->second.first != modified || it->second.second != size)
            {
                auto info = TagReader::read (file);
                info.modified = modified;
                info.size = size;
                batch.push_back (std::move (info));

                // Reached through a shortcut or link: it belongs to the music folder it was found in.
                if (! file.isAChildOf (musicFolder))
                    linkedFrom[path] = musicFolder.getFullPathName();
            }

            if ((int) batch.size() >= batchSize || scanned % 500 == 0)
                send();

            return true;
        });

        if (! completed)
            return finish (seen, false);

        send();
        finish (seen, true);
    }

private:
    void finish (const juce::StringArray& seen, bool completed)
    {
        juce::MessageManager::callAsync ([lib = library, seen, completed]
        {
            if (auto* l = lib.get())
                l->finishScan (seen, completed);
        });
    }

    juce::WeakReference<Library> library;
    juce::Array<juce::File> folders;
    std::unordered_map<juce::String, std::pair<juce::int64, juce::int64>> known;
    std::unordered_set<juce::String> removed;
};

//== Walking music folders =======================================================
bool Library::isSupportedFile (const juce::File& file)
{
    for (const auto& w : juce::StringArray::fromTokens (getSupportedWildcard(), ";", {}))
        if (file.getFileName().matchesWildcard (w, true))
            return true;

    return false;
}

bool Library::forEachAudioFile (const juce::Array<juce::File>& folders, const AudioFileVisitor& visit)
{
    // Paths compared as Windows does: without case.
    const auto key = [] (const juce::File& f)
    {
       #if JUCE_WINDOWS
        return f.getFullPathName().toLowerCase();
       #else
        return f.getFullPathName();
       #endif
    };

    std::unordered_set<juce::String> walkedFolders, seenFiles;
    const auto wildcard = getSupportedWildcard() + ";*.lnk";

    for (const auto& musicFolder : folders)
    {
        // Folders still to walk for this music folder: itself, then shortcut targets.
        juce::Array<juce::File> pending { musicFolder };

        for (int i = 0; i < pending.size(); ++i)
        {
            const auto folder = pending[i];
            if (! walkedFolders.insert (key (folder)).second)
                continue;

            const auto report = [&] (const juce::File& file, juce::int64 modified, juce::int64 size)
            {
                return ! seenFiles.insert (key (file)).second || visit (file, musicFolder, modified, size);
            };

            for (const auto& entry : juce::RangedDirectoryIterator (folder, true, wildcard, juce::File::findFiles,
                                                                    juce::File::FollowSymlinks::noCycles))
            {
                const auto& file = entry.getFile();

                if (file.hasFileExtension (".lnk"))
                {
                    const auto target = file.getLinkedTarget();

                    if (target == file)
                        continue;

                    if (target.isDirectory())
                        pending.add (target);
                    else if (target.existsAsFile() && isSupportedFile (target)
                             && ! report (target, target.getLastModificationTime().toMilliseconds(), target.getSize()))
                        return false;

                    continue;
                }

                if (! report (file, entry.getModificationTime().toMilliseconds(), entry.getFileSize()))
                    return false;
            }
        }
    }

    return true;
}

//== Library =====================================================================
Library::Library (Database& database)
    : db (database)
{
    db.execute ("CREATE TABLE IF NOT EXISTS folders (path TEXT PRIMARY KEY);");
    db.execute ("CREATE TABLE IF NOT EXISTS hotcues (path TEXT, slot INTEGER, position REAL, PRIMARY KEY (path, slot));");
    db.execute ("CREATE TABLE IF NOT EXISTS tracks ("
                " path TEXT PRIMARY KEY, folder TEXT, modified INTEGER, size INTEGER,"
                " artist TEXT, title TEXT, bpm REAL, musical_key TEXT, duration REAL);");
    // Added in stage 5 (beat grid for sync); fails harmlessly if it already exists.
    db.execute ("ALTER TABLE tracks ADD COLUMN first_beat REAL DEFAULT -1;");
    // Added in stage 8: tracks imported from other apps stay even outside the folders.
    db.execute ("ALTER TABLE tracks ADD COLUMN imported INTEGER DEFAULT 0;");
    // Added in FluidoDJ (genre detection).
    db.execute ("ALTER TABLE tracks ADD COLUMN genre TEXT DEFAULT '';");
    db.execute ("ALTER TABLE tracks ADD COLUMN genre_source TEXT DEFAULT '';");
    db.execute ("ALTER TABLE tracks ADD COLUMN genre_url TEXT DEFAULT '';");
    // Tracks the user took out of the collection: kept so scans and imports skip them.
    db.execute ("ALTER TABLE tracks ADD COLUMN removed INTEGER DEFAULT 0;");
    // Added with the Traktor-style browser (Album column).
    db.execute ("ALTER TABLE tracks ADD COLUMN album TEXT DEFAULT '';");
    // Added with variable tempos (TempoMap::toString(), empty for a steady one). Grids
    // already stored are fixed ones and stay as they are.
    db.execute ("ALTER TABLE tracks ADD COLUMN tempo_map TEXT DEFAULT '';");
    // Added with the phrases and vocals on the waveform (empty: not analysed yet).
    db.execute ("ALTER TABLE tracks ADD COLUMN phrases TEXT DEFAULT '';");
    db.execute ("ALTER TABLE tracks ADD COLUMN vocals TEXT DEFAULT '';");

    // Beat grids stored before the kick-based detection (schema version < 2) could sit
    // on the bass line instead of the kick: forget them once, they are recomputed when
    // each track is loaded.
    {
        Database::Statement version (db, "PRAGMA user_version;");
        if (version.step() && version.getInt (0) < 2)
        {
            db.execute ("UPDATE tracks SET first_beat = -1;");
            db.execute ("PRAGMA user_version = 2;");
        }
    }

    // Libraries stored before the genre column (version < 3): read every file's tags
    // again on the next scan to fill it in.
    {
        Database::Statement version (db, "PRAGMA user_version;");
        if (version.step() && version.getInt (0) < 3)
        {
            db.execute ("UPDATE tracks SET modified = 0;");
            db.execute ("PRAGMA user_version = 3;");
        }
    }

    // Grids found before version 4 were anchored on any beat, not on beat 1 of the bar:
    // forget them once (grids imported from Traktor or Rekordbox already are). They come
    // back with the next analysis, or when the track is loaded.
    {
        Database::Statement version (db, "PRAGMA user_version;");
        if (version.step() && version.getInt (0) < 4)
        {
            db.execute ("UPDATE tracks SET first_beat = -1 WHERE imported = 0;");
            db.execute ("PRAGMA user_version = 4;");
        }
    }

    // Libraries stored before the album column (version < 5): read every file's tags
    // again on the next scan to fill it in.
    {
        Database::Statement version (db, "PRAGMA user_version;");
        if (version.step() && version.getInt (0) < 5)
        {
            db.execute ("UPDATE tracks SET modified = 0;");
            db.execute ("PRAGMA user_version = 5;");
        }
    }

    // Version 6 added the tempo_map column; nothing to convert.
    {
        Database::Statement version (db, "PRAGMA user_version;");
        if (version.step() && version.getInt (0) < 6)
            db.execute ("PRAGMA user_version = 6;");
    }

    // Version 7 added the phrases and vocals columns; nothing to convert.
    {
        Database::Statement version (db, "PRAGMA user_version;");
        if (version.step() && version.getInt (0) < 7)
            db.execute ("PRAGMA user_version = 7;");
    }
    loadFromDatabase();
}

Library::~Library()
{
    if (scanner != nullptr)
        scanner->stopThread (10000);
}

void Library::loadFromDatabase()
{
    tracks.clear();
    indexByPath.clear();
    removedPaths.clear();

    Database::Statement query (db, "SELECT path, modified, size, artist, title, bpm, musical_key, duration, first_beat,"
                                   " genre, genre_source, genre_url, album, removed, tempo_map, phrases, vocals FROM tracks;");

    while (query.step())
    {
        if (query.getInt (13) != 0)
        {
            removedPaths.insert (query.getString (0));
            continue;
        }

        indexByPath[query.getString (0)] = tracks.size();
        tracks.push_back (readRow (query));
    }
}

int Library::removeTracks (const juce::Array<juce::File>& files)
{
    int count = 0;

    db.transaction ([&]
    {
        Database::Statement mark (db, "UPDATE tracks SET removed = 1 WHERE path = ?;");
        Database::Statement cues (db, "DELETE FROM hotcues WHERE path = ?;");

        for (const auto& file : files)
        {
            const auto path = file.getFullPathName();
            if (! indexByPath.count (path))
                continue;

            mark.bind (1, path).run();
            mark.reset();
            cues.bind (1, path).run();
            cues.reset();
            ++count;
        }
    });

    if (count > 0)
    {
        loadFromDatabase();
        sendChangeMessage();
    }

    return count;
}

void Library::restoreRemovedTracks()
{
    if (removedPaths.empty())
        return;

    db.execute ("UPDATE tracks SET removed = 0 WHERE removed = 1;");
    loadFromDatabase();
    sendChangeMessage();
    rescan(); // files changed or deleted while they were out
}

const TrackInfo* Library::findTrack (const juce::File& file) const
{
    const auto it = indexByPath.find (file.getFullPathName());
    return it != indexByPath.end() ? &tracks[it->second] : nullptr;
}

juce::Array<juce::File> Library::getFolders() const
{
    juce::Array<juce::File> folders;
    Database::Statement query (db, "SELECT path FROM folders ORDER BY path;");

    while (query.step())
        folders.add (juce::File (query.getString (0)));

    return folders;
}

void Library::addFolder (const juce::File& folder)
{
    if (! folder.isDirectory())
        return;

    Database::Statement (db, "INSERT OR IGNORE INTO folders (path) VALUES (?);").bind (1, folder.getFullPathName()).run();
    sendChangeMessage();
    rescan();
}

void Library::removeFolder (const juce::File& folder)
{
    const auto path = folder.getFullPathName();
    Database::Statement (db, "DELETE FROM folders WHERE path = ?;").bind (1, path).run();
    Database::Statement (db, "DELETE FROM tracks WHERE folder = ?;").bind (1, path).run();
    loadFromDatabase();
    sendChangeMessage();
}

void Library::rescan()
{
    if (scanner != nullptr)
    {
        rescanPending = true; // restart when the current scan stops
        scanner->signalThreadShouldExit();
        return;
    }

    std::unordered_map<juce::String, std::pair<juce::int64, juce::int64>> known;
    for (const auto& t : tracks)
        known[t.file.getFullPathName()] = { t.modified, t.size };

    scannedCount = 0;
    scanner = std::make_unique<Scanner> (*this, getFolders(), std::move (known), removedPaths);
    scanner->startThread (juce::Thread::Priority::low);
    sendChangeMessage();
}

void Library::store (const TrackInfo& t, const juce::Array<juce::File>& folders, const juce::String& linkedFrom)
{
    // The folder a track belongs to: the library folder that contains it, or the one
    // whose shortcut or link led to it.
    juce::String folder;
    for (const auto& f : folders)
        if (t.file.isAChildOf (f))
            folder = f.getFullPathName();

    if (folder.isEmpty())
        folder = linkedFrom;

    // A rescan reads tags, which never contain the beat grid: keep the stored one
    // unless the BPM changed.
    Database::Statement (db, "INSERT INTO tracks (path, folder, modified, size, artist, title, bpm, musical_key, duration, first_beat, genre, genre_source, genre_url, album, tempo_map, phrases, vocals)"
                             " VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"
                             " ON CONFLICT (path) DO UPDATE SET folder = excluded.folder, modified = excluded.modified,"
                             " size = excluded.size, artist = excluded.artist, title = excluded.title,"
                             " first_beat = CASE WHEN excluded.first_beat >= 0 THEN excluded.first_beat"
                             "                   WHEN abs (excluded.bpm - tracks.bpm) < 0.005 THEN tracks.first_beat"
                             "                   ELSE -1 END,"
                             " tempo_map = CASE WHEN excluded.first_beat >= 0 THEN excluded.tempo_map"
                             "                  WHEN abs (excluded.bpm - tracks.bpm) < 0.005 THEN tracks.tempo_map"
                             "                  ELSE '' END,"
                             " bpm = excluded.bpm, musical_key = excluded.musical_key, duration = excluded.duration,"
                             " genre = excluded.genre, genre_source = excluded.genre_source, genre_url = excluded.genre_url,"
                             " album = excluded.album,"
                             " phrases = CASE WHEN excluded.phrases <> '' THEN excluded.phrases ELSE tracks.phrases END,"
                             " vocals = CASE WHEN excluded.vocals <> '' THEN excluded.vocals ELSE tracks.vocals END;")
        .bind (1, t.file.getFullPathName())
        .bind (2, folder)
        .bind (3, t.modified)
        .bind (4, t.size)
        .bind (5, t.artist)
        .bind (6, t.title)
        .bind (7, t.bpm)
        .bind (8, t.key.toCamelot())
        .bind (9, t.duration)
        .bind (10, t.firstBeat)
        .bind (11, t.genre)
        .bind (12, t.genreSource)
        .bind (13, t.genreUrl)
        .bind (14, t.album)
        .bind (15, t.tempoMap.toString())
        .bind (16, t.phrases.toString())
        .bind (17, t.vocals.toString())
        .run();
}

std::array<double, 8> Library::getHotcues (const juce::File& file) const
{
    std::array<double, 8> cues;
    cues.fill (-1.0);

    Database::Statement query (db, "SELECT slot, position FROM hotcues WHERE path = ?;");
    query.bind (1, file.getFullPathName());

    while (query.step())
        if (const auto slot = (int) query.getInt (0); juce::isPositiveAndBelow (slot, 8))
            cues[(size_t) slot] = query.getDouble (1);

    return cues;
}

void Library::setHotcues (const juce::File& file, const std::array<double, 8>& cues)
{
    const auto path = file.getFullPathName();

    db.transaction ([&]
    {
        Database::Statement (db, "DELETE FROM hotcues WHERE path = ?;").bind (1, path).run();
        Database::Statement insert (db, "INSERT INTO hotcues (path, slot, position) VALUES (?, ?, ?);");

        for (int slot = 0; slot < 8; ++slot)
        {
            if (cues[(size_t) slot] >= 0.0)
            {
                insert.bind (1, path).bind (2, (juce::int64) slot).bind (3, cues[(size_t) slot]).run();
                insert.reset();
            }
        }
    });
}

void Library::applyAnalysis (const juce::File& file, double bpm, const MusicalKey& key, double firstBeat,
                             const TempoMap& map)
{
    const auto it = indexByPath.find (file.getFullPathName());
    if (it == indexByPath.end())
        return;

    auto& track = tracks[it->second];
    if (bpm > 0.0)       track.bpm = bpm;
    if (key.isValid())   track.key = key;
    if (firstBeat >= 0.0) { track.firstBeat = firstBeat; track.tempoMap = map; }

    // Writing the tags changes the file; remember its new state so the next scan
    // does not re-read it for nothing.
    track.modified = file.getLastModificationTime().toMilliseconds();
    track.size = file.getSize();

    store (track, getFolders());
    sendChangeMessage();
}

void Library::applyMarks (const juce::File& file, const PhraseMap& phrases, const VocalMap& vocals)
{
    const auto it = indexByPath.find (file.getFullPathName());
    if (it == indexByPath.end())
        return;

    auto& track = tracks[it->second];
    track.takeMarks (phrases, vocals);
    track.modified = file.getLastModificationTime().toMilliseconds();
    track.size = file.getSize();

    store (track, getFolders());
    sendChangeMessage();
}

void Library::applyGenre (const juce::File& file, const juce::String& genre, const juce::String& source,
                          const juce::String& url)
{
    const auto it = indexByPath.find (file.getFullPathName());
    if (it == indexByPath.end() || genre.isEmpty())
        return;

    auto& track = tracks[it->second];
    track.genre = genre;
    track.genreSource = source;
    track.genreUrl = url;
    track.modified = file.getLastModificationTime().toMilliseconds();
    track.size = file.getSize();

    store (track, getFolders());
    sendChangeMessage();
}

void Library::applyBatch (std::vector<TrackInfo> changed, std::unordered_map<juce::String, juce::String> linkedFrom,
                          int scannedSoFar)
{
    scannedCount = scannedSoFar;

    // Removed while this batch was on its way.
    changed.erase (std::remove_if (changed.begin(), changed.end(),
                                   [this] (const TrackInfo& t) { return isRemoved (t.file); }),
                   changed.end());

    if (! changed.empty())
    {
        // A file read again keeps what the library knew and its tags lack: BPM and key
        // imported from other apps, and the beat grid while the BPM is the same.
        for (auto& t : changed)
        {
            if (const auto it = indexByPath.find (t.file.getFullPathName()); it != indexByPath.end())
            {
                const auto& existing = tracks[it->second];
                if (t.bpm <= 0.0)          t.bpm = existing.bpm;
                if (! t.key.isValid())     t.key = existing.key;
                if (t.genre.isEmpty())     t.genre = existing.genre;
                if (t.genre == existing.genre)
                {
                    t.genreSource = existing.genreSource; // written by the app: keep its origin
                    t.genreUrl = existing.genreUrl;
                }
                auto marks = existing;
                marks.takeMarks (t.phrases, t.vocals);
                t.phrases = marks.phrases;
                t.vocals = marks.vocals;
                if (t.firstBeat < 0.0 && std::abs (t.bpm - existing.bpm) < 0.005)
                {
                    t.firstBeat = existing.firstBeat;
                    t.tempoMap = existing.tempoMap;
                }
            }
        }

        const auto folders = getFolders();
        db.transaction ([&]
        {
            for (const auto& t : changed)
            {
                const auto linked = linkedFrom.find (t.file.getFullPathName());
                store (t, folders, linked != linkedFrom.end() ? linked->second : juce::String());
            }
        });

        for (auto& t : changed)
        {
            const auto path = t.file.getFullPathName();

            if (const auto it = indexByPath.find (path); it != indexByPath.end())
            {
                tracks[it->second] = std::move (t);
            }
            else
            {
                indexByPath[path] = tracks.size();
                tracks.push_back (std::move (t));
            }
        }
    }

    sendChangeMessage();
}

void Library::finishScan (juce::StringArray seenPaths, bool completed)
{
    if (scanner != nullptr)
        scanner->stopThread (10000);

    scanner = nullptr;

    // Only a complete scan can tell which files were deleted.
    if (completed)
    {
        std::unordered_map<juce::String, bool> seen;
        for (const auto& path : seenPaths)
            seen[path] = true;

        std::unordered_map<juce::String, bool> imported;
        {
            Database::Statement query (db, "SELECT path FROM tracks WHERE imported = 1;");
            while (query.step())
                imported[query.getString (0)] = true;
        }

        juce::StringArray removed;
        for (const auto& t : tracks)
        {
            const auto path = t.file.getFullPathName();

            if (imported.count (path) && t.file.existsAsFile())
                continue;
            // The scan walks every music folder (and what their shortcuts and links lead
            // to), so whatever it didn't see is gone or no longer reachable.
            if (! seen.count (path))
                removed.add (path);
        }

        // Removed tracks whose files are gone need not be remembered any more.
        for (const auto& path : removedPaths)
            if (! seen.count (path) && ! (imported.count (path) && juce::File (path).existsAsFile()))
                removed.add (path);

        if (! removed.isEmpty())
        {
            db.transaction ([&]
            {
                Database::Statement remove (db, "DELETE FROM tracks WHERE path = ?;");
                for (const auto& path : removed)
                {
                    remove.bind (1, path).run();
                    remove.reset();
                }
            });

            loadFromDatabase();
        }
    }

    sendChangeMessage();

    if (rescanPending)
    {
        rescanPending = false;
        rescan();
    }
}

//==============================================================================
std::vector<TrackInfo> Library::readNewFiles (const std::vector<CollectionImporter::Track>& list, const juce::StringArray& known)
{
    std::vector<TrackInfo> result;

    for (const auto& t : list)
    {
        if (known.contains (t.file.getFullPathName()) || ! t.file.existsAsFile())
            continue;

        if (isSupportedFile (t.file))
        {
            auto info = TagReader::read (t.file);
            info.modified = t.file.getLastModificationTime().toMilliseconds();
            info.size = t.file.getSize();
            result.push_back (std::move (info));
        }
    }

    return result;
}

Library::ImportResult Library::applyImport (const std::vector<CollectionImporter::Track>& list, std::vector<TrackInfo> newFiles)
{
    ImportResult result;
    std::unordered_map<juce::String, const CollectionImporter::Track*> byPath;
    for (const auto& t : list)
        byPath[t.file.getFullPathName()] = &t;

    // Fills what is still unknown; the grid only goes with the BPM it was made for.
    const auto complete = [] (TrackInfo& info, const CollectionImporter::Track& t)
    {
        bool changed = false;
        if (t.tempoMap.isVariable() && info.firstBeat < 0.0
             && (info.bpm <= 0.0 || TempoMap::isNearTempo (info.bpm, t.bpm)))
        {
            info.setGrid (t.tempoMap, juce::jmax (info.duration, t.duration));
            changed = true;
        }
        if (info.bpm <= 0.0 && t.bpm > 0.0)        { info.bpm = t.bpm; changed = true; }
        if (! info.key.isValid() && t.key.isValid()) { info.key = t.key; changed = true; }
        if (info.firstBeat < 0.0 && t.firstBeat >= 0.0 && std::abs (info.bpm - t.bpm) < 0.01)
            { info.firstBeat = t.firstBeat; changed = true; }
        return changed;
    };

    const auto folders = getFolders();

    db.transaction ([&]
    {
        Database::Statement mark (db, "UPDATE tracks SET imported = 1 WHERE path = ?;");

        for (auto& info : newFiles)
        {
            const auto path = info.file.getFullPathName();
            if (indexByPath.count (path) || ! byPath.count (path))
                continue;

            complete (info, *byPath[path]);
            store (info, folders);
            mark.bind (1, path).run();
            mark.reset();
            ++result.added;
        }

        for (const auto& t : list)
        {
            const auto path = t.file.getFullPathName();
            const auto it = indexByPath.find (path);

            if (it == indexByPath.end())
            {
                if (! t.file.existsAsFile())
                    ++result.missing;
                continue;
            }

            auto info = tracks[it->second];
            if (complete (info, t))
            {
                store (info, folders);
                ++result.completed;
            }
            else
            {
                ++result.unchanged;
            }
        }
    });

    loadFromDatabase();
    sendChangeMessage();
    return result;
}

Library::ImportResult Library::importTracksNow (const std::vector<CollectionImporter::Track>& list)
{
    juce::StringArray known;
    for (const auto& t : tracks)
        known.add (t.file.getFullPathName());
    for (const auto& path : removedPaths) // removed by the user: an import doesn't bring them back
        known.add (path);

    return applyImport (list, readNewFiles (list, known));
}

void Library::importTracks (std::vector<CollectionImporter::Track> list, std::function<void (ImportResult)> done)
{
    if (importing)
        return;

    importing = true;
    sendChangeMessage();

    juce::StringArray known;
    for (const auto& t : tracks)
        known.add (t.file.getFullPathName());
    for (const auto& path : removedPaths) // removed by the user: an import doesn't bring them back
        known.add (path);

    juce::WeakReference<Library> weak (this);

    juce::Thread::launch ([weak, list = std::move (list), known, done = std::move (done)]
    {
        auto newFiles = readNewFiles (list, known);

        juce::MessageManager::callAsync ([weak, list, newFiles = std::move (newFiles), done]() mutable
        {
            if (auto* library = weak.get())
            {
                library->importing = false;
                const auto result = library->applyImport (list, std::move (newFiles));
                if (done != nullptr)
                    done (result);
            }
        });
    });
}

} // namespace bati
