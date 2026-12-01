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
    has the track loaded.

    Only the "Analyse BPM/Key" command on chosen tracks replaces what a file already
    has. Everything else (tracks loaded on a deck, "Analyse all tracks without
    BPM/Key", folders) only fills in what is missing: a BPM or key already in the
    file's tags is never overwritten. */
class AnalysisQueue : public juce::ChangeBroadcaster,
                      private juce::Thread
{
public:
    AnalysisQueue (Library&, AudioEngine&);
    ~AnalysisQueue() override;

    enum class Mode
    {
        replace,     // write the new BPM and key over the old ones
        fillMissing  // write only what the file's tags lack; skip files that have both
    };

    /** Adds files to the queue (files already queued are skipped). The results are
        written to the files' tags too. */
    void add (const juce::Array<juce::File>&, Mode = Mode::fillMissing);

    /** Every audio file in a folder and its subfolders, in fillMissing mode. The files
        don't have to be in the library. Returns how many files were found. */
    int addFolder (const juce::File& folder);

    /** Analyses a track already loaded on a deck (from memory, ahead of the queue).
        The result goes to the library and, for a local file, fills in the BPM and key
        its tags lack. Streamed tracks (temporary downloads) only get it on the deck. */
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
    struct Job { juce::File file; Mode mode; };
    std::deque<Job> pending;
    std::deque<LoadedTrack::Ptr> loadedPending;
    juce::WaitableEvent wakeUp;
    std::atomic<bool> cancelCurrent { false };
    std::atomic<int> done { 0 }, total { 0 }, writeFailures { 0 };
    std::atomic<bool> working { false };

    JUCE_DECLARE_WEAK_REFERENCEABLE (AnalysisQueue)
};

} // namespace bati
