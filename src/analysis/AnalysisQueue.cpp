#include "analysis/AnalysisQueue.h"

#include "analysis/TrackAnalyzer.h"
#include "library/TagReader.h"

namespace bati
{

AnalysisQueue::AnalysisQueue (Library& l, AudioEngine& e)
    : juce::Thread ("Track analysis"), library (l), engine (e)
{
    onlineAllowed = [] { return discogs::isAvailable(); };
    genreLookup = [] (const juce::String& artist, const juce::String& title)
    {
        juce::String error;
        return discogs::lookup (artist, title, error);
    };

    formats.registerBasicFormats();
    startThread (juce::Thread::Priority::low);
}

AnalysisQueue::~AnalysisQueue()
{
    cancelAll();
    signalThreadShouldExit();
    wakeUp.signal();
    stopThread (10000);
}

namespace
{
    /** What to write to a file's tags and keep in the library, given what its tags
        already say. A tag BPM close to the analysed one is replaced (in the library
        only) by the more precise value, which the beat grid needs. A very different one
        (half or double, or set by hand in another program) is kept, without a grid. */
    struct Merged
    {
        double bpm = 0.0, firstBeat = -1.0, bpmToWrite = 0.0;
        MusicalKey key, keyToWrite;
    };

    Merged merge (const TrackInfo& tags, double bpm, double firstBeat, const MusicalKey& key)
    {
        Merged m;
        m.bpm = bpm;
        m.firstBeat = firstBeat;
        m.key = tags.key.isValid() ? tags.key : key;

        if (tags.bpm > 0.0 && std::abs (tags.bpm - bpm) > 0.5)
        {
            m.bpm = tags.bpm;
            m.firstBeat = -1.0;
        }

        m.bpmToWrite = tags.bpm > 0.0 ? 0.0 : bpm;
        m.keyToWrite = tags.key.isValid() ? MusicalKey {} : key;
        return m;
    }

    bool hasBpmAndKey (const TrackInfo& tags) { return tags.bpm > 0.0 && tags.key.isValid(); }
}

void AnalysisQueue::setOnlineGenreLookup (std::function<bool()> allowed)
{
    const juce::ScopedLock sl (lock);
    onlineAllowed = std::move (allowed);
}

void AnalysisQueue::setGenreLookup (GenreLookup lookup)
{
    const juce::ScopedLock sl (lock);
    genreLookup = std::move (lookup);
}

discogs::GenreMatch AnalysisQueue::findGenreOnline (const TrackInfo& info, const juce::File& file)
{
    GenreLookup lookup;
    bool allowed = false;
    {
        const juce::ScopedLock sl (lock);
        lookup = genreLookup;
        allowed = onlineAllowed != nullptr && onlineAllowed();
    }

    if (! allowed || lookup == nullptr || info.genre.isNotEmpty())
        return {};

    // Without artist and title tags, a file name like "Artist - Title.mp3" will do.
    auto artist = info.artist.trim();
    auto title = info.title.trim();
    if ((artist.isEmpty() || title.isEmpty()) && ! info.isStreamed())
    {
        const auto name = file.getFileNameWithoutExtension();
        if (name.contains (" - "))
        {
            artist = name.upToFirstOccurrenceOf (" - ", false, false).trim();
            title = name.fromFirstOccurrenceOf (" - ", false, false).trim();
        }
    }

    if (artist.isEmpty() || title.isEmpty())
        return {};

    const auto key = (artist + "\n" + title).toLowerCase();
    if (triedOnline.contains (key))
        return {};
    triedOnline.add (key);
    return lookup (artist, title);
}

void AnalysisQueue::add (const juce::Array<juce::File>& files, Mode mode)
{
    {
        const juce::ScopedLock sl (lock);

        if (pending.empty() && ! working)
        {
            done = 0;
            total = 0;
            writeFailures = 0;
        }

        for (const auto& f : files)
        {
            if (std::none_of (pending.begin(), pending.end(), [&f] (const Job& j) { return j.file == f; }))
            {
                pending.push_back ({ f, mode });
                ++total;
            }
        }
    }

    wakeUp.signal();
    sendChangeMessage();
}

int AnalysisQueue::addFolder (const juce::File& folder)
{
    juce::Array<juce::File> files;
    for (const auto& entry : juce::RangedDirectoryIterator (folder, true, Library::getSupportedWildcard(),
                                                            juce::File::findFiles))
        files.add (entry.getFile());

    files.sort();
    add (files, Mode::fillMissing);
    return files.size();
}

void AnalysisQueue::analyseLoaded (LoadedTrack::Ptr track)
{
    if (track == nullptr)
        return;

    {
        const juce::ScopedLock sl (lock);
        loadedPending.push_back ({ track, false });
    }

    wakeUp.signal();
}

void AnalysisQueue::findGenreOfLoaded (LoadedTrack::Ptr track)
{
    if (track == nullptr || track->info.genre.isNotEmpty())
        return;

    {
        const juce::ScopedLock sl (lock);
        loadedPending.push_back ({ track, true });
    }

    wakeUp.signal();
}

void AnalysisQueue::cancelAll()
{
    {
        const juce::ScopedLock sl (lock);
        pending.clear();
    }

    cancelCurrent = true;
    sendChangeMessage();
}

bool AnalysisQueue::isBusy() const
{
    const juce::ScopedLock sl (lock);
    return working || ! pending.empty();
}

void AnalysisQueue::run()
{
    while (! threadShouldExit())
    {
        // Tracks just loaded on a deck come first: sync needs their beat grid now.
        LoadedTrack::Ptr loaded;
        bool genreOnly = false;
        {
            const juce::ScopedLock sl (lock);
            if (! loadedPending.empty())
            {
                loaded = loadedPending.front().track;
                genreOnly = loadedPending.front().genreOnly;
                loadedPending.pop_front();
            }
        }

        if (loaded != nullptr && genreOnly)
        {
            const auto found = findGenreOnline (loaded->info, loaded->file);
            if (found.isConfident())
            {
                const auto local = ! loaded->info.isStreamed() && loaded->file.existsAsFile();
                if (local && TagReader::read (loaded->file).genre.isEmpty())
                    TagReader::writeTags (loaded->file, 0.0, {}, found.genre);

                const auto file = loaded->file;
                juce::MessageManager::callAsync ([weak = juce::WeakReference<AnalysisQueue> (this), file, found]
                {
                    if (auto* queue = weak.get())
                        queue->library.applyGenre (file, found.genre, "Discogs", found.pageUrl);
                });
            }
            continue;
        }

        if (loaded != nullptr)
        {
            std::vector<float> mono ((size_t) loaded->length);
            const auto* l = loaded->audio.getReadPointer (0);
            const auto* r = loaded->audio.getReadPointer (1);
            for (size_t i = 0; i < mono.size(); ++i)
                mono[i] = 0.5f * (l[i] + r[i]);

            // The genre first: its tempo range settles half or double readings.
            const auto local = ! loaded->info.isStreamed() && loaded->file.existsAsFile();
            const auto found = findGenreOnline (loaded->info, loaded->file);
            const auto genre = loaded->info.genre.isNotEmpty() ? loaded->info.genre
                             : found.isConfident()             ? found.genre : juce::String();

            const auto tempo = TrackAnalyzer::detectTempo (mono.data(), (int) mono.size(), loaded->sampleRate,
                                                           styles::tempoRanges (genre));
            const auto key = loaded->info.key.isValid() ? loaded->info.key
                                                        : TrackAnalyzer::detectKey (mono.data(), (int) mono.size(), loaded->sampleRate);

            // What the deck knows (tags, or the library) decides as for a file.
            TrackInfo known;
            known.bpm = loaded->info.bpm;
            auto merged = merge (known, tempo.bpm, tempo.firstBeat, key);
            const auto bpm = merged.bpm;
            const auto first = merged.firstBeat;

            // A local file also gets the BPM, key and genre its own tags lack.
            const auto newGenre = found.isConfident() ? found : discogs::GenreMatch {};
            if (local)
            {
                const auto tags = TagReader::read (loaded->file);
                const auto genreToWrite = tags.genre.isEmpty() ? newGenre.genre : juce::String();
                if (! hasBpmAndKey (tags) || genreToWrite.isNotEmpty())
                {
                    const auto fill = merge (tags, tempo.bpm, tempo.firstBeat, key);
                    TagReader::writeTags (loaded->file, fill.bpmToWrite, fill.keyToWrite, genreToWrite);
                }
            }

            const auto file = loaded->file;
            juce::MessageManager::callAsync ([weak = juce::WeakReference<AnalysisQueue> (this), file, bpm, key, first, newGenre]
            {
                if (auto* queue = weak.get())
                {
                    queue->library.applyAnalysis (file, bpm, key, first);
                    if (newGenre.genre.isNotEmpty())
                        queue->library.applyGenre (file, newGenre.genre, "Discogs", newGenre.pageUrl);
                    queue->engine.updateTrackInfo (file, bpm, key, first);
                }
            });
            continue;
        }

        juce::File file;
        auto mode = Mode::fillMissing;
        {
            const juce::ScopedLock sl (lock);
            if (! pending.empty())
            {
                file = pending.front().file;
                mode = pending.front().mode;
                pending.pop_front();
                working = true;
                cancelCurrent = false;
            }
        }

        if (file == juce::File())
        {
            working = false;
            wakeUp.wait (500);
            continue;
        }

        // Filling in: files whose tags already have both are not decoded (but may still
        // get a genre). Either way the genre tells the analyser the tempo to expect.
        auto tags = TagReader::read (file);
        const auto found = findGenreOnline (tags, file);
        const auto newGenre = found.isConfident() ? found : discogs::GenreMatch {};
        const auto genre = tags.genre.isNotEmpty() ? tags.genre : newGenre.genre;

        if (mode == Mode::replace)
        {
            tags.bpm = 0.0;
            tags.key = {};
        }

        const auto skip = mode == Mode::fillMissing && hasBpmAndKey (tags);
        const auto result = skip ? TrackAnalyzer::Result {}
                                 : TrackAnalyzer::analyseFile (file, formats, &cancelCurrent, styles::tempoRanges (genre));

        if ((result.ok || newGenre.genre.isNotEmpty()) && ! cancelCurrent && ! threadShouldExit())
        {
            // In replace mode the tags' BPM and key were cleared above: both are written.
            const auto merged = result.ok ? merge (tags, result.bpm, result.firstBeat, result.key) : Merged {};

            if ((merged.bpmToWrite > 0.0 || merged.keyToWrite.isValid() || newGenre.genre.isNotEmpty())
                 && ! TagReader::writeTags (file, merged.bpmToWrite, merged.keyToWrite, newGenre.genre))
                ++writeFailures;

            juce::MessageManager::callAsync ([weak = juce::WeakReference<AnalysisQueue> (this), file, merged, ok = result.ok, newGenre]
            {
                if (auto* queue = weak.get())
                {
                    if (ok)
                    {
                        queue->library.applyAnalysis (file, merged.bpm, merged.key, merged.firstBeat);
                        queue->engine.updateTrackInfo (file, merged.bpm, merged.key, merged.firstBeat);
                    }

                    if (newGenre.genre.isNotEmpty())
                        queue->library.applyGenre (file, newGenre.genre, "Discogs", newGenre.pageUrl);
                }
            });
        }

        ++done;

        {
            const juce::ScopedLock sl (lock);
            working = ! pending.empty();
        }

        juce::MessageManager::callAsync ([weak = juce::WeakReference<AnalysisQueue> (this)]
        {
            if (auto* queue = weak.get())
                queue->sendChangeMessage();
        });
    }
}

} // namespace bati
