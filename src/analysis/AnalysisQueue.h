#pragma once

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_events/juce_events.h>

#include "audio/AudioEngine.h"
#include "library/Library.h"

#include <deque>

namespace bati
{

/** Analyses tracks one after another in the background. Each result is stored in
    the library (database), written to the file's tags and shown on any deck that
    has the track loaded. */
class AnalysisQueue : public juce::ChangeBroadcaster,
                      private juce::Thread
{
public:
    AnalysisQueue (Library&, AudioEngine&);
    ~AnalysisQueue() override;

    /** Adds files to the queue (files already queued are skipped). The results are
        written to the files' tags too. */
    void add (const juce::Array<juce::File>&);

    /** Analyses a track already loaded on a deck (from memory, ahead of the queue).
        The result is kept in the library database only; the file is not modified. */
    void analyseLoaded (LoadedTrack::Ptr);
    void cancelAll();

    bool isBusy() const;
    /** Done and total for the current batch (reset when the queue empties). */
    int getDone() const   { return done.load(); }
    int getTotal() const  { return total.load(); }
    /** Files whose tags could not be written (read-only or in use) in the current batch. */
    int getWriteFailures() const { return writeFailures.load(); }

private:
    void run() override;

    Library& library;
    AudioEngine& engine;
    juce::AudioFormatManager formats;

    mutable juce::CriticalSection lock;
    std::deque<juce::File> pending;
    std::deque<LoadedTrack::Ptr> loadedPending;
    juce::WaitableEvent wakeUp;
    std::atomic<bool> cancelCurrent { false };
    std::atomic<int> done { 0 }, total { 0 }, writeFailures { 0 };
    std::atomic<bool> working { false };

    JUCE_DECLARE_WEAK_REFERENCEABLE (AnalysisQueue)
};

} // namespace bati
