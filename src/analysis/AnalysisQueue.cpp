#include "analysis/AnalysisQueue.h"

#include <optional>

#include "analysis/TrackAnalyzer.h"
#include "genre/ClapGenre.h"
#include "library/TagReader.h"

namespace bati
{

AnalysisQueue::AnalysisQueue (Library& l, AudioEngine& e)
    : juce::Thread ("Track analysis"), library (l), engine (e)
{
    onlineAllowed = [] { return discogs::isAvailable(); };
    genreModel = [] (const std::vector<float>& input) { return genre::predictWithBestModel (input); };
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
    library.removeChangeListener (this);
    stopTimer();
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
        (half or double, or set by hand in another program) is kept, with the grid found
        at that tempo (`givenFirstBeat`). */
    struct Merged
    {
        double bpm = 0.0, firstBeat = -1.0, bpmToWrite = 0.0;
        TempoMap map;
        MusicalKey key, keyToWrite;
    };

    Merged merge (const TrackInfo& tags, double bpm, double firstBeat, const MusicalKey& key,
                  double givenFirstBeat = -1.0, const TempoMap& map = {})
    {
        Merged m;
        m.map = map;
        m.bpm = bpm;
        m.firstBeat = firstBeat;
        m.key = tags.key.isValid() ? tags.key : key;

        // (A variable grid was already looked for around the tags' BPM: its average stands.)
        if (tags.bpm > 0.0 && std::abs (tags.bpm - bpm) > 0.5 && ! map.isVariable())
        {
            m.bpm = tags.bpm;
            m.firstBeat = givenFirstBeat;
        }

        m.bpmToWrite = tags.bpm > 0.0 ? 0.0 : bpm;
        m.keyToWrite = tags.key.isValid() ? MusicalKey {} : key;
        return m;
    }

    bool hasBpmAndKey (const TrackInfo& tags) { return tags.bpm > 0.0 && tags.key.isValid(); }
    bool hasGrid (const TrackInfo& tags)      { return tags.hasGrid(); }
}

void AnalysisQueue::setOnlineGenreLookup (std::function<bool()> allowed)
{
    const juce::ScopedLock sl (lock);
    onlineAllowed = std::move (allowed);
}

void AnalysisQueue::setGenreModel (GenreModel model)
{
    const juce::ScopedLock sl (lock);
    genreModel = std::move (model);
    defaultGenreModel = false;
}

void AnalysisQueue::setGenreMemory (genre::GenreMemory* m)
{
    {
        const juce::ScopedLock sl (lock);
        memory = m;
    }
    library.removeChangeListener (this);
    if (m != nullptr)
    {
        m->updateLabels (library.getTracks());
        library.addChangeListener (this);
    }
}

void AnalysisQueue::changeListenerCallback (juce::ChangeBroadcaster*)
{
    startTimer (2000); // scans send many changes: take the labels once they settle
}

void AnalysisQueue::timerCallback()
{
    stopTimer();
    genre::GenreMemory* m = nullptr;
    {
        const juce::ScopedLock sl (lock);
        m = memory;
    }
    if (m != nullptr)
        m->updateLabels (library.getTracks());
}

bool AnalysisQueue::trainMemory()
{
    genre::GenreMemory* m = nullptr;
    {
        const juce::ScopedLock sl (lock);
        m = memory;
    }
    // Training takes seconds: at most every ten minutes, and only when idle.
    const auto now = juce::Time::getMillisecondCounter();
    if (m == nullptr || (lastTrained != 0 && now - lastTrained < 600000))
        return false;
    lastTrained = now;
    return m->trainIfChanged();
}

bool AnalysisQueue::learnOne()
{
    genre::GenreMemory* m = nullptr;
    {
        const juce::ScopedLock sl (lock);
        m = memory;
    }
    if (m == nullptr || ! genre::clap::isAvailable())
        return false;

    // The list is cheap to make; take it again now and then for new tags and files.
    const auto now = juce::Time::getMillisecondCounter();
    if (toLearn.isEmpty() ? now - toLearnRefreshed > 60000 : now - toLearnRefreshed > 600000)
    {
        toLearn = m->tracksToLearn (learnPerFamily);
        toLearnRefreshed = now;
    }

    while (! toLearn.isEmpty())
    {
        const auto file = toLearn.removeAndReturn (0);
        if (learnFailed.contains (file.getFullPathName()) || m->hasEmbedding (file) || ! file.existsAsFile())
            continue;

        auto embedding = genre::clap::collectionView (genre::clap::embedFile (file, formats));
        if (embedding.empty())
        {
            learnFailed.add (file.getFullPathName());
            continue;
        }

        ++learned;
        juce::MessageManager::callAsync ([weak = juce::WeakReference<AnalysisQueue> (this), file, e = std::move (embedding)]
        {
            if (auto* queue = weak.get())
                if (queue->memory != nullptr && queue->library.findTrack (file) != nullptr)
                    queue->memory->remember (file, e);
        });
        return true;
    }
    return false;
}

AnalysisQueue::GenreGuess AnalysisQueue::resolveGenre (const TrackInfo& info, const juce::File& file,
                                                     const std::function<std::vector<float>()>& features,
                                                     bool redo)
{
    GenreGuess guess;

    if (info.genre.isNotEmpty() && ! redo)
    {
        guess.genre = info.genre;
    }
    else if (const auto found = findGenreOnline (info, file, redo); found.isConfident())
    {
        guess = { found.genre, "Discogs", found.pageUrl, true, {} };
    }
    else
    {
        GenreModel model;
        genre::GenreMemory* m = nullptr;
        bool useDefault = false;
        {
            const juce::ScopedLock sl (lock);
            model = genreModel;
            m = memory;
            useDefault = defaultGenreModel;
        }

        if (model != nullptr)
        {
            const auto input = features();
            if (m != nullptr && (int) input.size() == genre::clap::inputSize)
                juce::MessageManager::callAsync ([weak = juce::WeakReference<AnalysisQueue> (this), file,
                                                  example = genre::clap::collectionView (input)]
                {
                    if (auto* queue = weak.get())
                        if (queue->memory != nullptr && queue->library.findTrack (file) != nullptr)
                            queue->memory->remember (file, example);
                });

            const auto prediction = useDefault ? genre::predictWithBestModel (input, m, file) : model (input);
            if (const auto text = prediction.tagText(); text.isNotEmpty())
                guess = { text, prediction.sure ? "FluidoDJ" : "FluidoDJ?", {}, true, {} };
        }
    }

    // Looking again found nothing: the tags' genre stays.
    if (guess.genre.isEmpty() && redo)
        guess.genre = info.genre;

    // A guess is not trusted with the tempo either.
    if (! guess.source.endsWithChar ('?'))
        guess.ranges = styles::tempoRanges (guess.genre);
    return guess;
}

void AnalysisQueue::setGenreLookup (GenreLookup lookup)
{
    const juce::ScopedLock sl (lock);
    genreLookup = std::move (lookup);
}

discogs::GenreMatch AnalysisQueue::findGenreOnline (const TrackInfo& info, const juce::File& file, bool redo)
{
    GenreLookup lookup;
    bool allowed = false;
    {
        const juce::ScopedLock sl (lock);
        lookup = genreLookup;
        allowed = onlineAllowed != nullptr && onlineAllowed();
    }

    if (! allowed || lookup == nullptr || (info.genre.isNotEmpty() && ! redo))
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
    if (triedOnline.contains (key) && ! redo)
        return {};
    triedOnline.addIfNotAlreadyThere (key);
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
                // The grid the library has (an import, or a grid edited before it went to
                // the file's tags): filling in writes it to the file without decoding.
                const auto* known = library.findTrack (f);
                pending.push_back ({ f, mode, known != nullptr ? *known : TrackInfo {} });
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
    Library::forEachAudioFile ({ folder }, [&] (const juce::File& file, const juce::File&, juce::int64, juce::int64)
    {
        files.add (file);
        return true;
    });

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

void AnalysisQueue::saveGrid (const juce::File& file, const TrackInfo& grid, bool bpmChanged)
{
    if (! grid.hasGrid())
        return;

    {
        const juce::ScopedLock sl (lock);
        gridsToSave.push_back ({ file, grid, bpmChanged });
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
        // Grids edited on a deck: a quick tag write each.
        std::optional<GridJob> grid;
        {
            const juce::ScopedLock sl (lock);
            if (! gridsToSave.empty())
            {
                grid = gridsToSave.front();
                gridsToSave.pop_front();
            }
        }

        if (grid.has_value())
        {
            // Editing a grid with several tempos can move the average: the BPM tag follows,
            // or the grid would not be taken back from the file.
            const auto& edited = grid->grid;
            const auto tagBpm = grid->file.existsAsFile() ? TagReader::read (grid->file).bpm : 0.0;
            const auto bpm = (edited.tempoMap.isVariable() || grid->writeBpm) && std::abs (tagBpm - edited.bpm) > 0.005 ? edited.bpm : 0.0;
            if (grid->file.existsAsFile()
                 && TagReader::writeTags (grid->file, bpm, {}, {}, edited.bpm, edited.firstBeat, edited.tempoMap))
                juce::MessageManager::callAsync ([weak = juce::WeakReference<AnalysisQueue> (this), g = *grid]
                {
                    if (auto* queue = weak.get())
                        queue->library.applyAnalysis (g.file, g.grid.bpm, {}, g.grid.firstBeat, g.grid.tempoMap); // notes the file's new date
                });
            continue;
        }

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

        if (loaded != nullptr)
        {
            std::vector<float> mono ((size_t) loaded->length);
            const auto* l = loaded->audio.getReadPointer (0);
            const auto* r = loaded->audio.getReadPointer (1);
            for (size_t i = 0; i < mono.size(); ++i)
                mono[i] = 0.5f * (l[i] + r[i]);

            // The genre first: its tempo range settles half or double readings.
            const auto local = ! loaded->info.isStreamed() && loaded->file.existsAsFile();
            const auto guess = resolveGenre (loaded->info, loaded->file, [&]
            {
                return genre::modelInput (mono.data(), (int) mono.size(), loaded->sampleRate);
            });
            const auto genreToWrite = guess.writeTag ? guess.genre : juce::String();

            const auto file = loaded->file;
            const auto weak = juce::WeakReference<AnalysisQueue> (this);

            if (genreOnly)
            {
                if (local && genreToWrite.isNotEmpty() && TagReader::read (file).genre.isEmpty())
                    TagReader::writeTags (file, 0.0, {}, genreToWrite);

                if (guess.source.isNotEmpty())
                    juce::MessageManager::callAsync ([weak, file, guess]
                    {
                        if (auto* queue = weak.get())
                            queue->library.applyGenre (file, guess.genre, guess.source, guess.url);
                    });
                continue;
            }

            const auto grids = TrackAnalyzer::detectGrids (mono.data(), (int) mono.size(), loaded->sampleRate, guess.ranges,
                                                           loaded->info.bpm);
            const auto& tempo = grids.tempo;
            const auto key = loaded->info.key.isValid() ? loaded->info.key
                                                        : TrackAnalyzer::detectKey (mono.data(), (int) mono.size(), loaded->sampleRate);

            // What the deck knows (tags, or the library) decides as for a file.
            TrackInfo known;
            known.bpm = loaded->info.bpm;
            const auto atKnownBpm = [&] (double bpmToUse)
            {
                return ! grids.map.isVariable() && bpmToUse > 0.0 && std::abs (bpmToUse - tempo.bpm) > 0.5
                     ? TrackAnalyzer::detectGrid (mono.data(), (int) mono.size(), loaded->sampleRate, bpmToUse)
                     : -1.0;
            };
            auto merged = merge (known, tempo.bpm, tempo.firstBeat, key, grids.givenBpmFirstBeat, grids.map);
            const auto bpm = merged.bpm;
            const auto first = merged.firstBeat;

            // A local file also gets the BPM, key, genre and grid its own tags lack.
            if (local)
            {
                const auto tags = TagReader::read (file);
                const auto genreForFile = tags.genre.isEmpty() ? genreToWrite : juce::String();
                if (! hasBpmAndKey (tags) || ! hasGrid (tags) || genreForFile.isNotEmpty())
                {
                    const auto fill = merge (tags, tempo.bpm, tempo.firstBeat, key,
                                             std::abs (tags.bpm - known.bpm) < 0.0101 ? merged.firstBeat : atKnownBpm (tags.bpm),
                                             tags.bpm <= 0.0 || TempoMap::isNearTempo (tags.bpm, tempo.bpm) ? grids.map : TempoMap {});
                    TagReader::writeTags (file, fill.bpmToWrite, fill.keyToWrite, genreForFile,
                                          hasGrid (tags) ? 0.0 : fill.bpm, fill.firstBeat, fill.map);
                }
            }

            juce::MessageManager::callAsync ([weak, file, bpm, key, first, map = merged.map, guess]
            {
                if (auto* queue = weak.get())
                {
                    queue->library.applyAnalysis (file, bpm, key, first, map);
                    if (guess.source.isNotEmpty())
                        queue->library.applyGenre (file, guess.genre, guess.source, guess.url);
                    queue->engine.updateTrackInfo (file, bpm, key, first, map);
                }
            });
            continue;
        }

        juce::File file;
        auto mode = Mode::fillMissing;
        TrackInfo known;
        {
            const juce::ScopedLock sl (lock);
            if (! pending.empty())
            {
                file = pending.front().file;
                mode = pending.front().mode;
                known = pending.front().known;
                pending.pop_front();
                working = true;
                cancelCurrent = false;
            }
        }

        if (file == juce::File())
        {
            working = false;
            if (! learnOne() && ! trainMemory())
                wakeUp.wait (500);
            continue;
        }

        // Filling in: files whose tags already have BPM, key and grid are not analysed
        // (but may still get a genre). Replacing finds the genre again too, over the one
        // in the tags (kept when nothing is found). Either way the genre tells the
        // analyser the tempo to expect.
        auto tags = TagReader::read (file);
        const auto findVariable = mode == Mode::findVariable;
        const auto gridOnly = mode == Mode::gridOnly || findVariable;

        // Grids only: no genre is looked for; the tags' own one still gives the tempo.
        GenreGuess guess;
        if (gridOnly)
            guess.ranges = styles::tempoRanges (tags.genre);
        else
            guess = resolveGenre (tags, file, [&] { return genre::modelInputFromFile (file, formats); },
                                  mode == Mode::replace);
        const auto genreToWrite = guess.writeTag ? guess.genre : juce::String();

        // A grid the library has for the tags' BPM (or for no BPM in the tags) counts as
        // the file's own: it only has to be written.
        const auto bpmInTags = tags.bpm > 0.0;
        auto gridFromLibrary = false;
        if (mode != Mode::replace && ! hasGrid (tags) && known.hasGrid()
             && (tags.bpm <= 0.0 || (known.tempoMap.isVariable() ? TempoMap::isNearTempo (tags.bpm, known.bpm)
                                                                 : std::abs (tags.bpm - known.bpm) < 0.0101)))
        {
            tags.bpm = known.bpm;
            tags.firstBeat = known.firstBeat;
            tags.tempoMap = known.tempoMap;
            gridFromLibrary = true;
        }

        if (mode == Mode::replace)
        {
            tags.bpm = 0.0;
            tags.key = {};
            tags.firstBeat = -1.0;
        }

        const auto skip = (mode == Mode::fillMissing && hasBpmAndKey (tags) && hasGrid (tags))
                           || (gridOnly && ! findVariable && hasGrid (tags));
        const auto result = skip ? TrackAnalyzer::Result {}
                                 : TrackAnalyzer::analyseFile (file, formats, &cancelCurrent, guess.ranges, tags.bpm);

        if ((result.ok || gridFromLibrary || guess.source.isNotEmpty()) && ! cancelCurrent && ! threadShouldExit())
        {
            // In replace mode the tags' BPM, key and grid were cleared above: all are written.
            auto merged = result.ok ? merge (tags, result.bpm, result.firstBeat, result.key, result.givenBpmFirstBeat, result.map) : Merged {};

            // A grid already known (tags or library) stays when filling in.
            // Looking for variable tempos, only a variable grid replaces it.
            const auto newVariable = findVariable && merged.map.isVariable();
            if (hasGrid (tags) && ! newVariable)
            {
                merged.bpm = tags.bpm;
                merged.firstBeat = tags.firstBeat;
                merged.map = tags.tempoMap;
            }

            if (! bpmInTags && merged.bpm > 0.0)
                merged.bpmToWrite = merged.bpm;

            // Grids only: the BPM and key tags are left as they are (the grid field
            // carries its own tempo), and the library gets no key.
            if (gridOnly)
            {
                merged.bpmToWrite = newVariable ? merged.bpm : 0.0;
                merged.keyToWrite = {};
                merged.key = {};
            }

            const auto writeGrid = gridFromLibrary || newVariable || (result.ok && ! hasGrid (tags) && merged.firstBeat >= 0.0);

            if ((merged.bpmToWrite > 0.0 || merged.keyToWrite.isValid() || genreToWrite.isNotEmpty() || writeGrid)
                 && ! TagReader::writeTags (file, merged.bpmToWrite, merged.keyToWrite, genreToWrite,
                                            writeGrid ? merged.bpm : 0.0, merged.firstBeat, merged.map))
                ++writeFailures;

            juce::MessageManager::callAsync ([weak = juce::WeakReference<AnalysisQueue> (this), file, merged,
                                              ok = result.ok || gridFromLibrary, guess]
            {
                if (auto* queue = weak.get())
                {
                    if (ok)
                    {
                        queue->library.applyAnalysis (file, merged.bpm, merged.key, merged.firstBeat, merged.map);
                        queue->engine.updateTrackInfo (file, merged.bpm, merged.key, merged.firstBeat, merged.map);
                    }

                    if (guess.source.isNotEmpty())
                        queue->library.applyGenre (file, guess.genre, guess.source, guess.url);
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
