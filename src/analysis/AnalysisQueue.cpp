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

void AnalysisQueue::add (const juce::Array<juce::File>& files)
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
            if (std::find (pending.begin(), pending.end(), f) == pending.end())
            {
                pending.push_back (f);
                ++total;
            }
        }
    }

    wakeUp.signal();
    sendChangeMessage();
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

            // A BPM from the tags (or an older analysis) close to ours is replaced by the
            // more precise one; a very different one (half/double, or set by the user in
            // another program) is kept, and then there is no grid for phase sync.
            auto bpm = tempo.bpm;
            auto first = tempo.firstBeat;
            if (loaded->info.bpm > 0.0 && std::abs (loaded->info.bpm - tempo.bpm) > 0.5)
            {
                bpm = loaded->info.bpm;
                first = -1.0;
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
        {
            const juce::ScopedLock sl (lock);
            if (! pending.empty())
            {
                file = pending.front();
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

        const auto result = TrackAnalyzer::analyseFile (file, formats, &cancelCurrent);

        if (result.ok && ! cancelCurrent && ! threadShouldExit())
        {
            if (! TagReader::writeBpmAndKey (file, result.bpm, result.key))
                ++writeFailures;

            juce::MessageManager::callAsync ([weak = juce::WeakReference<AnalysisQueue> (this), file, result]
            {
                if (auto* queue = weak.get())
                {
                    queue->library.applyAnalysis (file, result.bpm, result.key, result.firstBeat);
                    queue->engine.updateTrackInfo (file, result.bpm, result.key, result.firstBeat);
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
