#pragma once

#include "audio/AudioEngine.h"
#include "autodj/AutoDjSession.h"
#include "autodj/MixAnalysis.h"
#include "autodj/MixPlayer.h"
#include "library/TrackInfo.h"

#include <map>
#include <set>

namespace bati
{

class Library;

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
    where it is audible, its loudness and its beat grids at both ends (MixAnalysis). A track
    that cannot be decoded is unplayable. Results arrive on the message thread. */
class AlbumWallBeatSource final : public autodj::BeatSource
{
public:
    AlbumWallBeatSource (juce::AudioFormatManager&, AlbumWallTrackCache&);
    ~AlbumWallBeatSource() override;

    std::optional<autodj::BeatGrid> grid (const autodj::MixItem&, bool out) const override;
    std::optional<autodj::MixPoints> cues (const autodj::MixItem&) const override;
    bool unplayable (const autodj::MixItem&) const override;
    std::optional<double> loudness (const autodj::MixItem&) const override;
    void prepare (const autodj::MixItem&) override;

    /** Forgets everything (a new session). */
    void clear();

private:
    static juce::String keyOf (const autodj::MixItem&);
    const autodj::TrackPrep* find (const autodj::MixItem&) const;

    juce::AudioFormatManager& formats;
    AlbumWallTrackCache& cache;
    juce::ThreadPool pool { juce::ThreadPoolOptions{}.withThreadName ("AlbumWall analysis").withNumberOfThreads (1) };
    std::map<juce::String, autodj::TrackPrep> results;
    std::set<juce::String> requested, failed;
    std::shared_ptr<bool> alive = std::make_shared<bool> (true);
};

//==============================================================================
/** Runs AlbumWall on its mixer channel: the session (plan, replacements, endless extension),
    the player that mixes it, the analysis of upcoming tracks and the channel's two players.
    Message thread. */
class AlbumWallController : private juce::Timer
{
public:
    AlbumWallController (AudioEngine&, Library&);
    ~AlbumWallController() override;

    /** Temporary "Arrancar AlbumWall" (until the panel of stage 7): an endless session over
        the library, at the tempo most of it has, with an 8 s crossfade. False, with a
        reason in getLastError(), when there is nothing to play. */
    bool startFixedSession();

    /** Plans `spec` over `pool` and starts playing it. False, with getLastError(), when
        nothing can be planned. */
    bool startSession (const autodj::SessionSpec& spec, const autodj::TrackPool& pool);

    void stop();
    bool isRunning() const;

    void setNormalize (bool on);
    bool isNormalizing() const { return normalize; }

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

    /** The fixed session for a pool: endless, flat, the middle half of its tempos. */
    static autodj::SessionSpec fixedSpec (const autodj::TrackPool&);

    /** One scheduler step: the player follows the audio and the session extends itself.
        Called ten times a second while playing; public for the tests. */
    void tick();

private:
    void timerCallback() override { tick(); }
    void changed (const autodj::PlayerState&);

    AudioEngine& engine;
    Library& library;
    AlbumWallTrackCache cache;
    AlbumWallBeatSource beats;
    juce::ThreadPool loader { juce::ThreadPoolOptions{}.withThreadName ("AlbumWall loader").withNumberOfThreads (1) };
    std::unique_ptr<autodj::Effects> effects;
    std::unique_ptr<autodj::MixPlayer> player;
    autodj::AutoDjSession session;
    bool normalize = true;
    juce::String lastError;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AlbumWallController)
};

} // namespace bati
