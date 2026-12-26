#pragma once

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_events/juce_events.h>

#include "audio/AudioEngine.h"
#include "genre/Discogs.h"
#include "genre/GenreMemory.h"
#include "genre/GenreModel.h"
#include "genre/StyleCatalog.h"
#include "library/Library.h"

#include <deque>

namespace bati
{

/** Analyses tracks one after another in the background. Each result is stored in
    the library (database), written to the file's tags and shown on any deck that
    has the track loaded.

    Only the "Analyse BPM/Key/Genre" command on chosen tracks replaces what a file
    already has (BPM, key, genre and beat grid). Everything else (tracks loaded on a
    deck, "Analyse all tracks without BPM/Key/Genre", folders) only fills in what is
    missing: a BPM, key or genre already in the file's tags is never overwritten.
    "Analyse the grids" (Mode::gridOnly) only adds a grid to files without one.

    Every analysis also finds the beat grid (tempo + first downbeat, see TrackAnalyzer)
    and keeps it in the library and in the file (TagReader::gridField). A track whose
    tags have BPM and key but no grid is decoded for the grid. When the tags' BPM is far
    from the detected one (half, double, or set by hand), that BPM stays and the grid is
    built at it.

    Phrases (PhraseAnalyzer) and vocals (VocalDetector, when its models are there) come
    last, as they take the longest: the rest is stored and shown before. They go to the
    library and to fields of FluidoDJ's own in the file. "Analyse BPM/Key/Genre" finds them
    again; phrases corrected by hand are never replaced. A track loaded on a deck interrupts
    them, so its beat grid never waits.

    Genre: the file's own, else the one its streaming service gives, else (when the
    online lookup is on) Discogs', else the offline model's (genre::predictWithBestModel).
    A genre found online is used only when it is sure enough. The model's guess is
    always written to the tags; an unsure one is marked in the library and shown with
    "?". Replacing looks the genre up again and keeps the old one when nothing is found.
    The genre's typical tempo settles half or double BPM readings. */
class AnalysisQueue : public juce::ChangeBroadcaster,
                      private juce::Thread,
                      private juce::ChangeListener,
                      private juce::Timer
{
public:
    AnalysisQueue (Library&, AudioEngine&);
    ~AnalysisQueue() override;

    enum class Mode
    {
        replace,     // write the new BPM and key over the old ones
        fillMissing, // write only what the file's tags lack; skip files that have both
        findVariable, // for chosen tracks: gives a variable grid to those whose tempo is not
                     // steady (with its average in the BPM tag); the others keep their grid
        gridOnly     // only the beat grid, for files that have none: BPM, key and genre
                     // are not written (the grid is built at the tags' BPM when there is one)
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

    /** Writes a grid edited on a deck into the file's tags (in the background, so a long
        save never holds the interface). The library is updated when it is done. The BPM
        tag is only written when the edit changed the tempo. */
    void saveGrid (const juce::File&, const TrackInfo& grid, bool bpmChanged = false);

    /** For a loaded track that already has its beat grid but no genre: looks only the
        genre up (and writes it to a local file's tags). */
    void findGenreOfLoaded (LoadedTrack::Ptr);

    /** For a loaded track that already has its beat grid: finds its phrases and vocals if
        they are missing (after everything else asked for loaded tracks). */
    void findMarksOfLoaded (LoadedTrack::Ptr);

    /** Writes phrases corrected on a deck into the file's tags, in the background. */
    void savePhrases (const juce::File&, const PhraseMap&);

    /** Whether an analysis would find phrases or vocals the track does not have yet. */
    static bool lacksMarks (const TrackInfo&);
    void cancelAll();

    bool isBusy() const;
    /** Done and total for the current batch (reset when the queue empties). */
    int getDone() const   { return done.load(); }
    int getTotal() const  { return total.load(); }
    /** Files whose tags could not be written (read-only or in use) in the current batch. */
    int getWriteFailures() const { return writeFailures.load(); }

    /** Whether to look missing genres up online (Discogs), asked before each lookup
        from the analysis thread. Default: when the build has a Discogs key. */
    void setOnlineGenreLookup (std::function<bool()> allowed);

    /** Replaces the online lookup (tests). */
    using GenreLookup = std::function<discogs::GenreMatch (const juce::String& artist, const juce::String& title)>;
    void setGenreLookup (GenreLookup);

    /** Replaces the offline model (tests). Default: the best built-in one trained on real
        music (genre::predictWithBestModel), which gets CLAP's embedding when the app has
        CLAP and genre::extract()'s features otherwise. */
    using GenreModel = std::function<genre::Prediction (const std::vector<float>& input)>;
    void setGenreModel (GenreModel);

    /** What the app learns from the Collection (genre/GenreMemory.h), or nullptr. With it,
        every CLAP embedding the analysis makes is kept, the Collection's own genres vote
        on new tracks, and while the queue is idle the thread embeds tracks with an own
        genre (up to learnPerFamily a family) so the vote has examples. */
    void setGenreMemory (genre::GenreMemory*);
    static constexpr int learnPerFamily = 400;

    /** Tracks embedded by the idle learning so far (this session). */
    int getLearned() const { return learned.load(); }

private:
    void run() override;
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;

    /** Embeds one Collection track for the memory, when there is one to do. Analysis
        thread only. Returns false when there was nothing to learn. */
    bool learnOne();

    /** Retrains the Collection's classifier when its examples changed (idle, throttled).
        Analysis thread only. */
    bool trainMemory();

    /** Phrases and vocals of some audio, the ones asked for. False when interrupted
        (`marks` is then not complete). Analysis thread only. */
    struct Marks { PhraseMap phrases; VocalMap vocals; };
    bool findMarks (Marks&, const float* mono, int numSamples, double sampleRate, const TempoMap& grid,
                    bool phrases, bool vocals);
    /** Stores marks in the library and shows them on the decks. */
    void publishMarks (const juce::File&, const Marks&);

    /** A genre for a track whose tags have none, from Discogs: once per artist and
        title per session, and only with the lookup on. Analysis thread only. */
    discogs::GenreMatch findGenreOnline (const TrackInfo&, const juce::File&, bool redo = false);

    /** The genre to use for a track, and what to do with it. */
    struct GenreGuess
    {
        juce::String genre;           // empty = unknown
        juce::String source, url;     // set when the app found it (store it in the library)
        bool writeTag = false;        // goes into the file's tags
        std::vector<styles::BpmRange> ranges; // tempo to expect
    };

    /** Tags, then Discogs, then the offline model (features computed only if needed).
        redo: ignore the genre the tags have and look again. */
    GenreGuess resolveGenre (const TrackInfo&, const juce::File&, const std::function<std::vector<float>()>& features,
                             bool redo = false);

    Library& library;
    AudioEngine& engine;
    juce::AudioFormatManager formats;

    mutable juce::CriticalSection lock;
    struct Job
    {
        juce::File file;
        Mode mode;
        TrackInfo known {};
        bool marksOnly = false; // the rest was done before a loaded track interrupted it
    };
    struct PhraseJob { juce::File file; PhraseMap phrases; };
    std::deque<PhraseJob> phrasesToSave;
    struct GridJob { juce::File file; TrackInfo grid; bool writeBpm = false; };
    std::deque<GridJob> gridsToSave;
    std::deque<Job> pending;
    enum class LoadedWork { everything, genre, marks };
    struct LoadedJob
    {
        LoadedTrack::Ptr track;
        LoadedWork work = LoadedWork::everything;
        TempoMap grid {};       // marks: the grid the phrases sit on
        bool phrases = false, vocals = false; // which marks are missing
    };
    std::deque<LoadedJob> loadedPending;
    void queueLoaded (LoadedJob);
    juce::WaitableEvent wakeUp;
    std::atomic<bool> cancelCurrent { false };
    std::atomic<bool> stopMarks { false }; // interrupts the phrases and vocals only
    std::atomic<int> done { 0 }, total { 0 }, writeFailures { 0 };
    std::atomic<bool> working { false };

    std::function<bool()> onlineAllowed; // guarded by lock
    GenreLookup genreLookup;             // guarded by lock
    GenreModel genreModel;               // guarded by lock
    bool defaultGenreModel = true;       // guarded by lock
    genre::GenreMemory* memory = nullptr; // guarded by lock (set once, before use)
    juce::Array<juce::File> toLearn;     // analysis thread only
    juce::StringArray learnFailed;       // analysis thread only
    juce::uint32 toLearnRefreshed = 0;   // analysis thread only
    juce::uint32 lastTrained = 0;        // analysis thread only
    std::atomic<int> learned { 0 };
    juce::StringArray triedOnline;    // analysis thread only

    JUCE_DECLARE_WEAK_REFERENCEABLE (AnalysisQueue)
};

} // namespace bati
