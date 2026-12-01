#include "analysis/AnalysisQueue.h"

#include "analysis/TrackAnalyzer.h"
#include "library/TagReader.h"

namespace bati
{

AnalysisQueue::AnalysisQueue (Library& l, AudioEngine& e)
    : juce::Thread ("Track analysis"), library (l), engine (e)
{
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
        loadedPending.push_back (track);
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
        {
            const juce::ScopedLock sl (lock);
            if (! loadedPending.empty())
            {
                loaded = loadedPending.front();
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

            const auto tempo = TrackAnalyzer::detectTempo (mono.data(), (int) mono.size(), loaded->sampleRate);
            const auto key = loaded->info.key.isValid() ? loaded->info.key
                                                        : TrackAnalyzer::detectKey (mono.data(), (int) mono.size(), loaded->sampleRate);

            // What the deck knows (tags, or the library) decides as for a file.
            TrackInfo known;
            known.bpm = loaded->info.bpm;
            auto merged = merge (known, tempo.bpm, tempo.firstBeat, key);
            const auto bpm = merged.bpm;
            const auto first = merged.firstBeat;

            // A local file also gets the BPM and key its own tags lack.
            if (! loaded->info.isStreamed() && loaded->file.existsAsFile())
            {
                const auto tags = TagReader::read (loaded->file);
                if (! hasBpmAndKey (tags))
                {
                    const auto fill = merge (tags, tempo.bpm, tempo.firstBeat, key);
                    TagReader::writeBpmAndKey (loaded->file, fill.bpmToWrite, fill.keyToWrite);
                }
            }

            const auto file = loaded->file;
            juce::MessageManager::callAsync ([weak = juce::WeakReference<AnalysisQueue> (this), file, bpm, key, first]
            {
                if (auto* queue = weak.get())
                {
                    queue->library.applyAnalysis (file, bpm, key, first);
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

        // Filling in: files whose tags already have both are skipped without decoding.
        const auto tags = mode == Mode::fillMissing ? TagReader::read (file) : TrackInfo {};
        const auto skip = mode == Mode::fillMissing && hasBpmAndKey (tags);
        const auto result = skip ? TrackAnalyzer::Result {} : TrackAnalyzer::analyseFile (file, formats, &cancelCurrent);

        if (result.ok && ! cancelCurrent && ! threadShouldExit())
        {
            auto merged = merge (tags, result.bpm, result.firstBeat, result.key);
            if (mode == Mode::replace)
                merged = { result.bpm, result.firstBeat, result.bpm, result.key, result.key };

            if ((merged.bpmToWrite > 0.0 || merged.keyToWrite.isValid())
                 && ! TagReader::writeBpmAndKey (file, merged.bpmToWrite, merged.keyToWrite))
                ++writeFailures;

            juce::MessageManager::callAsync ([weak = juce::WeakReference<AnalysisQueue> (this), file, merged]
            {
                if (auto* queue = weak.get())
                {
                    queue->library.applyAnalysis (file, merged.bpm, merged.key, merged.firstBeat);
                    queue->engine.updateTrackInfo (file, merged.bpm, merged.key, merged.firstBeat);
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
