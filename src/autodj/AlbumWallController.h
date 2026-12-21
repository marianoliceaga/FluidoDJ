#pragma once

#include "audio/AudioEngine.h"
#include "autodj/AutoDjSession.h"
#include "autodj/MixAnalysis.h"
#include "autodj/MixPlayer.h"
#include "library/TrackInfo.h"
#include "streaming/StreamingProvider.h"

#include <map>
#include <mutex>
#include <optional>
#include <set>

namespace bati
{

class Library;
class Playlists;
class AnalysisQueue;
class StreamingService;

//==============================================================================
/** Internet tracks AlbumWall plans with: their location is "stream:" + uid, and the audio
    is downloaded to a private temporary folder ahead of the track's turn (by the analysis,
    or by prefetch()). Files no longer needed are deleted; the folder goes with the app. */
class AlbumWallDownloads
{
public:
    static constexpr const char* prefix = "stream:";

    explicit AlbumWallDownloads (juce::File folder);
    ~AlbumWallDownloads();

    /** Makes a found track downloadable. Message thread. */
    void add (StreamingProvider&, const StreamingTrack&);

    static juce::String locationOf (const StreamingTrack& t) { return prefix + t.getUid(); }
    static bool isStream (const juce::String& location)     { return location.startsWith (prefix); }

    /** A file for a location: the path itself, or the downloaded copy of a stream,
        downloading it now if needed (blocks). Empty when it cannot be had. Any thread. */
    juce::File resolve (const juce::String& location);

    /** Downloads in the background. */
    void prefetch (const juce::String& location);

    /** Deletes the downloads of every stream not in `keep`. Message thread. */
    void forgetExcept (const std::set<juce::String>& keep);

    juce::File getFolder() const { return folder; }

private:
    struct Entry
    {
        StreamingProvider* provider = nullptr;
        StreamingTrack track;
        juce::File file;
        std::shared_ptr<std::mutex> busy = std::make_shared<std::mutex>();
        bool done = false, failed = false;
    };

    const juce::File folder;
    std::mutex lock;
    std::map<juce::String, Entry> entries;
    std::atomic<bool> closing { false };
    juce::ThreadPool pool { juce::ThreadPoolOptions{}.withThreadName ("AlbumWall downloads").withNumberOfThreads (1) };
};

/** Where AlbumWall looks for tracks. */
struct AlbumWallSources
{
    bool library = true, audius = false, archive = false;
    /** Playlist only: the tracks of these playlists (and of every playlist inside these
        folders) instead of the other sources. Collection tracks stand in when none of
        them fits or they have all played. */
    bool playlist = false;
    std::vector<juce::int64> playlists;
    bool operator== (const AlbumWallSources&) const = default;
};

/** Decoded tracks shared by AlbumWall's analysis and its players, so that a track analysed
    ahead of its turn starts at once. Keeps the few most recent ones. Message thread. */
class AlbumWallTrackCache
{
public:
    static constexpr size_t capacity = 3;

    LoadedTrack::Ptr find (const juce::String& location) const;
    void add (const juce::String& location, LoadedTrack::Ptr);

private:
    std::vector<std::pair<juce::String, LoadedTrack::Ptr>> entries; // most recent last
};

//==============================================================================
/** What AlbumWall learns about each planned track, measured on a background thread:
    where it is audible, its loudness, its beat grids at both ends and its first drop
    (MixAnalysis). A track that cannot be decoded is unplayable. Results arrive on the message thread. */
class AlbumWallBeatSource final : public autodj::BeatSource
{
public:
    AlbumWallBeatSource (juce::AudioFormatManager&, AlbumWallTrackCache&, AlbumWallDownloads&);
    ~AlbumWallBeatSource() override;

    std::optional<autodj::BeatGrid> grid (const autodj::MixItem&, bool out) const override;
    std::optional<autodj::MixPoints> cues (const autodj::MixItem&) const override;
    bool unplayable (const autodj::MixItem&) const override;
    std::optional<double> loudness (const autodj::MixItem&) const override;
    std::optional<double> firstDrop (const autodj::MixItem&) const override;
    void prepare (const autodj::MixItem&) override;

    /** Forgets everything (a new session). */
    void clear();

private:
    static juce::String keyOf (const autodj::MixItem&);
    const autodj::TrackPrep* find (const autodj::MixItem&) const;

    juce::AudioFormatManager& formats;
    AlbumWallTrackCache& cache;
    AlbumWallDownloads& downloads;
    juce::ThreadPool pool { juce::ThreadPoolOptions{}.withThreadName ("AlbumWall analysis").withNumberOfThreads (1) };
    std::map<juce::String, autodj::TrackPrep> results;
    std::set<juce::String> requested, failed;
    std::shared_ptr<bool> alive = std::make_shared<bool> (true);
};

//==============================================================================
/** Runs AlbumWall on its mixer channel: the session (plan, replacements, endless extension),
    the player that mixes it, the analysis of upcoming tracks and the channel's two players,
    and the panel's actions on the session. Sends a change message (async) whenever the plan,
    the player or the search change. Message thread. */
class AlbumWallController : public juce::ChangeBroadcaster,
                            private juce::Timer,
                            private juce::ChangeListener
{
public:
    AlbumWallController (AudioEngine&, Library&);
    ~AlbumWallController() override;

    /** The services for internet sources and for analysing library tracks without BPM.
        Without them (tests) only the library's tracks with a BPM are used. */
    void setServices (StreamingService*, AnalysisQueue*);

    //== Sessions ====================================================================
    /** "Generar sesión": gathers tracks from the sources, plans `spec` and loads it, playing
        it when `play`. Waits for the internet sources first (isSearching()); the result,
        or the reason it failed (getLastError()), comes with a change message. A seed of 0
        picks a random one. */
    void generate (const autodj::SessionSpec&, AlbumWallSources, bool play);

    /** "Aplicar cambios": the new spec (and any newly chosen source) for what has not played. */
    void apply (const autodj::SessionSpec&, AlbumWallSources);

    /** Plans `spec` over `pool` and starts playing it. False, with getLastError(), when
        nothing can be planned. */
    bool startSession (const autodj::SessionSpec& spec, const autodj::TrackPool& pool);

    /** The form's current values, for Play on the strip with no session yet. */
    void setFormValues (const autodj::SessionSpec& spec, AlbumWallSources sources) { formSpec = spec; formSources = sources; }

    /** Playlist only: the spec with the playlist's flag (its styles, if any, filter the playlist). */
    static autodj::SessionSpec forPlaylist (autodj::SessionSpec);

    /** Playlist only: the library's tracks as AlbumWall's, those not in `playlistIds` marked
        as fallback ones. Exposed for the tests. */
    static autodj::TrackPool playlistPool (const std::vector<TrackInfo>&, const std::set<juce::String>& playlistIds);

    /** The "local:" ids of every track in these playlists or playlist folders. */
    static std::set<juce::String> playlistTrackIds (const Playlists&, const std::vector<juce::int64>& nodes);

    bool isPlaylistSession() const { return playlistIds.has_value(); }
    Library& getLibrary() { return library; }

    bool isSearching() const { return searchesLeft > 0; }
    /** What the sources found, or why they failed ("Audius: 120 tracks"). */
    const juce::StringArray& getSourceNotes() const { return sourceNotes; }
    /** Tracks without BPM being analysed for the session. */
    int getAnalysesPending() const { return (int) (awaitingLibrary.size() + awaitingStreams.size()); }

    //== Transport ===================================================================
    /** Play on the strip: resumes, starts the loaded plan, or generates one from the form's
        values when there is none. */
    void playPause();
    /** Plays from `index` of the plan. */
    void playFrom (int index);
    void skip();
    bool drop (autodj::DropMode);

    void stop();
    bool isRunning() const;
    bool isPlaying() const;
    bool hasSession() const { return session.hasPlan() && ! session.getPlan().entries.empty(); }

    void setNormalize (bool on);
    bool isNormalizing() const { return normalize; }

    //== Take Over / Back to AlbumWall ===============================================
    /** The deck Take Over would give the track to, or -1 when it cannot now: AlbumWall is
        not playing, it is in a transition or a drop, or both decks play. */
    int takeOverTarget() const;
    bool canTakeOver() const { return takeOverTarget() >= 0; }

    /** "Tomar el control": the track playing moves to a deck at the same position, tempo
        and level (the deck gets the strip's EQ, filter and volume, and the crossfader moves
        if it would hide it), and AlbumWall stops, keeping its plan. False when it cannot. */
    bool takeOver();

    /** From Take Over until Back to AlbumWall: the DJ mixes by hand. */
    bool isTakenOver() const { return manual.has_value(); }

    /** The deck Back to AlbumWall would take the track from, or -1 when none plays or
        AlbumWall is playing. */
    int backSource() const;
    bool canGoBack() const { return backSource() >= 0; }

    /** "Volver a AlbumWall": the track playing on a deck moves into AlbumWall at the same
        position and tempo; AlbumWall follows it with a track that suits it and mixes into
        it at its end (Skip: now), then plans the rest again towards the session's curve,
        whose clock kept running. With no session, one is made from the form first. */
    bool backToAlbumWall();

    /** True while a track moves between AlbumWall and a deck. */
    bool isHandingOver() const { return handing.has_value(); }

    /** The deck with the keyboard focus, for Take Over when both decks are free. */
    std::function<int()> focusedDeck;

    //== Plan edits ==================================================================
    /** The last entry that started (everything up to it stays), or -1. */
    int keepIndex() const;
    void togglePin (int index);
    void remove (int index);
    void swap (int index);
    void restoreRemoved();
    /** A BPM and key set by hand (bpm 0 takes the correction away). Library tracks keep it. */
    void setOverride (const juce::String& trackId, double bpm, const MusicalKey&);

    const autodj::PlayerState& getState() const { return player->snapshot(); }
    const autodj::AutoDjSession& getSession() const { return session; }
    juce::String getLastError() const { return lastError; }

    /** The track playing (the one in charge during a transition), when any. */
    const autodj::CandidateTrack* getCurrentTrack() const;

    /** Called on every player change (status, transition, notices). */
    std::function<void (const autodj::PlayerState&)> onChange;

    /** The library as AlbumWall's tracks: files with a known BPM, styled by their genre
        and its family. Exposed for the tests. */
    static autodj::TrackPool poolFrom (const std::vector<TrackInfo>&);

    /** Library files without a BPM that could serve `spec`: their genre is one of its styles
        (or a neighbour), or any file when it asks for no style. */
    static juce::Array<juce::File> missingBpmFor (const std::vector<TrackInfo>&, const autodj::SessionSpec&, int maxFiles);

    /** An internet track as AlbumWall's, found looking for `style`; null when it is not
        playable or its length is out of 1.5 to 12 minutes. */
    static autodj::TrackPtr trackFrom (const StreamingTrack&, const juce::String& style);

    /** An endless, flat session over the middle half of a pool's tempos. */
    static autodj::SessionSpec fixedSpec (const autodj::TrackPool&);

    /** One scheduler step: the player follows the audio and the session extends itself.
        Called ten times a second while playing; public for the tests. */
    void tick();

private:
    void timerCallback() override { tick(); }
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void changed (const autodj::PlayerState&);
    /** After a plan edit: the player follows the new plan. */
    void planChanged();
    /** Tracks the user removed from the collection leave the session's pool and plan. */
    void dropRemovedTracks();
    void searchSources (const autodj::SessionSpec&, AlbumWallSources);
    void searchFinished();
    void received (const juce::String& providerName, const StreamingResults&, const juce::String& style);
    void analyseMissing (const autodj::SessionSpec&);
    /** Playlist only: the playlists' tracks without a BPM are analysed. */
    void analysePlaylist();
    /** Gathers the playlists' tracks for a new search (playlistIds, notes). */
    void readPlaylists (const AlbumWallSources&);
    void addPlaylistNotes();
    void analyseStream (const autodj::TrackPtr&);
    void streamAnalysed (const juce::String& id, std::optional<autodj::AnalysisSummary>);
    void libraryChanged();
    void tidyDownloads();
    int playingVoice() const;
    bool resumeFrom (int deckIndex);
    void finishHandover();
    void countPlaysByHand (double seconds);

    AudioEngine& engine;
    Library& library;
    StreamingService* streaming = nullptr;
    AnalysisQueue* analysis = nullptr;
    AlbumWallTrackCache cache;
    AlbumWallDownloads downloads;
    AlbumWallBeatSource beats;
    juce::ThreadPool loader { juce::ThreadPoolOptions{}.withThreadName ("AlbumWall loader").withNumberOfThreads (1) };
    juce::ThreadPool streamAnalysis { juce::ThreadPoolOptions{}.withThreadName ("AlbumWall stream analysis").withNumberOfThreads (1) };
    std::unique_ptr<autodj::Effects> effects;
    std::unique_ptr<autodj::MixPlayer> player;
    autodj::AutoDjSession session;
    bool normalize = true;
    juce::String lastError;

    autodj::SessionSpec formSpec;
    AlbumWallSources formSources;

    // A search under way: what it is for and what it found so far.
    struct Search
    {
        autodj::SessionSpec spec;
        bool generate = true, play = false;
        std::map<juce::String, autodj::TrackPtr> found; // by id
    };
    std::optional<Search> search;
    int searchesLeft = 0, searchGeneration = 0;
    juce::StringArray sourceNotes;
    std::map<juce::String, int> foundPerSource;
    std::set<juce::String> searchedSources; // provider ids searched for this session

    std::set<juce::String> awaitingLibrary;  // "local:" ids queued for analysis
    std::set<juce::String> awaitingStreams;  // stream ids being analysed
    std::set<juce::String> knownLibraryIds;  // library tracks already given to the session
    std::optional<std::set<juce::String>> playlistIds; // playlist only: the chosen playlists' track ids
    int playlistOutside = 0;                 // playlist files that are not in the collection
    int lastIndex = -1;                      // the entry playing at the last player change

    // Take Over: the session's clock when it happened and the last entry that had started.
    struct Manual
    {
        double sessionSec = 0.0;
        double sinceMs = 0.0;
        int keep = -1;
    };
    std::optional<Manual> manual;
    double normalizeDb = 0.0;                // Normalizar's gain when AlbumWall last handed a track over

    struct Handing
    {
        AudioEngine::Handover direction = AudioEngine::Handover::toDeck;
        int deck = 0, voice = 0;
    };
    std::optional<Handing> handing;
    bool pendingBack = false;                // Back to AlbumWall waits for a session to be made
    std::map<juce::String, double> heardByHand; // seconds each file played on the decks
    juce::StringArray playedByHand;          // ids of the tracks played long enough by hand
    std::shared_ptr<bool> alive = std::make_shared<bool> (true);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AlbumWallController)
};

} // namespace bati
