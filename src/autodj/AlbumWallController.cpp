#include "autodj/AlbumWallController.h"

#include "genre/StyleCatalog.h"
#include "library/Library.h"

#include <algorithm>

namespace bati
{

using namespace autodj;

//==============================================================================
LoadedTrack::Ptr AlbumWallTrackCache::find (const juce::String& location) const
{
    for (const auto& [where, track] : entries)
        if (where == location)
            return track;

    return nullptr;
}

void AlbumWallTrackCache::add (const juce::String& location, LoadedTrack::Ptr track)
{
    entries.erase (std::remove_if (entries.begin(), entries.end(), [&] (const auto& e) { return e.first == location; }),
                   entries.end());
    entries.emplace_back (location, std::move (track));

    while (entries.size() > capacity)
        entries.erase (entries.begin());
}

namespace
{
    /** Decodes a file without reading its tags again (the library already has them). */
    LoadedTrack::Ptr decodeFile (juce::AudioFormatManager& formats, const juce::String& location)
    {
        const juce::File file (location);
        if (! file.existsAsFile())
            return nullptr;

        TrackInfo info;
        info.file = file;
        return AudioEngine::decode (formats, file, &info);
    }

    //==========================================================================
    /** One of the channel's two players, on a FluidoDJ Deck of AlbumWall's channel. Tracks
        are decoded in the background unless the analysis left them ready; a play asked for
        while loading starts as soon as the track is in. */
    class ChannelDeck final : public MixDeck
    {
    public:
        ChannelDeck (AlbumWallChannel& c, int v, AlbumWallTrackCache& cache_, juce::AudioFormatManager& f, juce::ThreadPool& p)
            : channel (c), voice (v), cache (cache_), formats (f), pool (p)
        {
        }

        ~ChannelDeck() override { *alive = false; }

        void load (const CandidateTrack& track) override
        {
            ++generation;
            location = track.location;
            loaded = false;
            loadFailed = false;
            pendingPlay.reset();
            playedOnce = false;
            paused = false;

            if (auto ready = cache.find (location))
            {
                deck().setTrack (ready);
                loaded = true;
                return;
            }

            const auto gen = generation;
            const auto where = location;
            pool.addJob ([this, gen, where, token = alive, &f = formats]
            {
                auto decoded = decodeFile (f, where);
                juce::MessageManager::callAsync ([this, gen, where, token, decoded]
                {
                    if (*token && gen == generation)
                        arrived (where, decoded);
                });
            });
        }

        bool play (double atSec) override
        {
            if (loadFailed)
                return false;

            paused = false;
            if (! loaded)
            {
                pendingPlay = atSec;
                return true;
            }

            start (atSec);
            return true;
        }

        void pause() override
        {
            paused = true;
            deck().setPlaying (false);
        }

        void resume() override
        {
            paused = false;
            if (loaded && playedOnce)
                deck().setPlaying (true);
        }

        void stop() override
        {
            ++generation;
            deck().setPlaying (false);
            deck().setTrack (nullptr);
            loaded = false;
            pendingPlay.reset();
            playedOnce = false;
        }

        double position() const override
        {
            return loaded ? deck().getPositionSeconds() : pendingPlay.value_or (0.0);
        }

        std::optional<double> duration() const override
        {
            return loaded ? std::optional<double> (deck().getLengthSeconds()) : std::nullopt;
        }

        bool ended() const override
        {
            return loaded && playedOnce && ! paused && ! deck().isPlaying()
                && deck().getPositionSeconds() >= deck().getLengthSeconds() - 0.05;
        }

        void setGain (double value) override                       { channel.setGain (voice, value); }
        void fade (bool in, double sec) override                    { channel.fade (voice, in, sec); }
        void ramp (double to, double sec, double delay, GainCurve c) override { channel.ramp (voice, to, sec, delay, c); }
        void setLowCut (bool on, double delay) override             { channel.setLowCut (voice, on, delay); }
        void setLevel (double gain, double rampSec) override        { channel.setLevel (voice, gain, rampSec); }
        void sweepHighPass (double hz, double sec, double delay) override { channel.sweepHighPass (voice, hz, sec, delay); }

        void setRate (double r) override
        {
            rateValue = r;
            deck().setSyncTempo (r - 1.0);
        }

        double rate() const override { return rateValue; }

        void seek (double atSec) override
        {
            if (loaded)
                deck().seekToSeconds (juce::jmax (0.0, atSec));
            else if (pendingPlay)
                pendingPlay = atSec;
        }

    private:
        Deck& deck() const { return channel.getDeck (voice); }

        void start (double atSec)
        {
            deck().seekToSeconds (juce::jmax (0.0, atSec));
            deck().setPlaying (true);
            playedOnce = true;
        }

        void arrived (const juce::String& where, LoadedTrack::Ptr decoded)
        {
            if (decoded == nullptr)
            {
                loadFailed = true;
                if (pendingPlay && onError)
                    onError();
                return;
            }

            cache.add (where, decoded);
            deck().setTrack (decoded);
            loaded = true;

            if (pendingPlay && ! paused)
            {
                const auto at = *pendingPlay;
                pendingPlay.reset();
                start (at);
            }
        }

        AlbumWallChannel& channel;
        const int voice;
        AlbumWallTrackCache& cache;
        juce::AudioFormatManager& formats;
        juce::ThreadPool& pool;
        std::shared_ptr<bool> alive = std::make_shared<bool> (true);

        juce::String location;
        int generation = 0;
        bool loaded = false, loadFailed = false, playedOnce = false, paused = false;
        std::optional<double> pendingPlay;
        double rateValue = 1.0;
    };

    /** The riser on AlbumWall's channel. */
    class ChannelEffects final : public Effects
    {
    public:
        explicit ChannelEffects (AlbumWallChannel& c) : channel (c) {}
        void riser (double sec, double delay) override { channel.riser (sec, delay); }
        void cancel() override                         { channel.cancelRiser(); }

    private:
        AlbumWallChannel& channel;
    };
}

//==============================================================================
AlbumWallBeatSource::AlbumWallBeatSource (juce::AudioFormatManager& f, AlbumWallTrackCache& c)
    : formats (f), cache (c)
{
}

AlbumWallBeatSource::~AlbumWallBeatSource()
{
    *alive = false;
    pool.removeAllJobs (true, 10000);
}

juce::String AlbumWallBeatSource::keyOf (const MixItem& item)
{
    return item.track().id + "|" + juce::String (item.entry.cueInSec) + "|" + juce::String (item.entry.cueOutSec);
}

const TrackPrep* AlbumWallBeatSource::find (const MixItem& item) const
{
    const auto it = results.find (keyOf (item));
    return it != results.end() ? &it->second : nullptr;
}

std::optional<BeatGrid> AlbumWallBeatSource::grid (const MixItem& item, bool out) const
{
    const auto* prep = find (item);
    return prep != nullptr ? (out ? prep->out : prep->in) : std::nullopt;
}

std::optional<MixPoints> AlbumWallBeatSource::cues (const MixItem& item) const
{
    const auto* prep = find (item);
    return prep != nullptr ? prep->points : std::nullopt;
}

std::optional<double> AlbumWallBeatSource::loudness (const MixItem& item) const
{
    const auto* prep = find (item);
    return prep != nullptr ? prep->lufs : std::nullopt;
}

bool AlbumWallBeatSource::unplayable (const MixItem& item) const
{
    return failed.count (keyOf (item)) > 0;
}

void AlbumWallBeatSource::prepare (const MixItem& item)
{
    const auto key = keyOf (item);
    const auto& track = item.track();
    if (! track.playable || track.location.isEmpty() || ! requested.insert (key).second)
        return;

    const auto location = track.location;
    const auto cueIn = item.entry.cueInSec, cueOut = item.entry.cueOutSec;
    const auto catalogBpm = track.bpm && track.bpm->bpm > 0.0 ? std::optional<double> (track.bpm->bpm) : std::nullopt;

    pool.addJob ([this, key, location, cueIn, cueOut, catalogBpm, token = alive]
    {
        if (! *token)
            return;

        auto decoded = decodeFile (formats, location);
        std::optional<TrackPrep> prep;

        if (decoded != nullptr)
        {
            AudioView view { { decoded->audio.getReadPointer (0), decoded->audio.getReadPointer (1) },
                             (int) decoded->length, decoded->sampleRate };
            prep = prepareTrack (view, cueIn, cueOut, catalogBpm);
        }

        juce::MessageManager::callAsync ([this, key, location, decoded, prep, token]
        {
            if (! *token)
                return;

            if (! prep)
            {
                failed.insert (key);
                return;
            }

            results[key] = *prep;
            cache.add (location, decoded);
        });
    });
}

void AlbumWallBeatSource::clear()
{
    // A measurement under way finishes in the background and is thrown away.
    pool.removeAllJobs (false, 0);
    *alive = false;
    alive = std::make_shared<bool> (true);
    results.clear();
    requested.clear();
    failed.clear();
}

//==============================================================================
AlbumWallController::AlbumWallController (AudioEngine& e, Library& l)
    : engine (e), library (l), beats (e.getFormatManager(), cache)
{
    effects = std::make_unique<ChannelEffects> (engine.getAlbumWall());

    auto voice = std::make_shared<int> (0);
    player = std::make_unique<MixPlayer> (
        [this, voice]() -> std::unique_ptr<MixDeck>
        {
            return std::make_unique<ChannelDeck> (engine.getAlbumWall(), (*voice)++ % AlbumWallChannel::numVoices,
                                                  cache, engine.getFormatManager(), loader);
        },
        [this] (const PlayerState& s) { changed (s); },
        &beats, effects.get());

    player->setReplacer ([this] (int index) -> std::optional<MixPlan>
    {
        if (session.replaceUnplayable (index))
            return session.getPlan();
        return std::nullopt;
    });
}

AlbumWallController::~AlbumWallController()
{
    stopTimer();
    player->stop();
    loader.removeAllJobs (true, 10000);
}

TrackPool AlbumWallController::poolFrom (const std::vector<TrackInfo>& tracks)
{
    TrackPool pool;

    for (const auto& info : tracks)
    {
        if (info.bpm <= 0.0 || info.isStreamed() || info.duration < 30.0)
            continue;

        auto track = std::make_shared<CandidateTrack>();
        const auto path = info.file.getFullPathName();
        track->id = "local:" + path;
        track->provider = "library";
        track->location = path;
        track->title = info.getTitleOrFileName();
        if (info.artist.isNotEmpty())
            track->artists.add (info.artist);
        track->durationSec = info.duration;

        if (info.genre.isNotEmpty() && ! info.isGenreGuess())
        {
            for (const auto& style : { styles::normalise (info.genre), styles::normalise (styles::genreFamily (info.genre)) })
                if (style.isNotEmpty())
                    track->styles.addIfNotAlreadyThere (style);
        }

        BpmInfo bpm;
        bpm.bpm = info.bpm;
        bpm.key = info.key;
        bpm.source = "tags";
        bpm.confidence = 0.85;
        track->bpm = bpm;
        pool.push_back (track);
    }

    return pool;
}

SessionSpec AlbumWallController::fixedSpec (const TrackPool& pool)
{
    std::vector<double> bpms;
    for (const auto& t : pool)
        if (t->bpm)
            bpms.push_back (t->bpm->bpm);

    std::sort (bpms.begin(), bpms.end());

    SessionSpec spec;
    spec.infinite = true;
    spec.shape = CurveShape::flat;
    spec.crossfadeSec = 8.0;
    spec.seed = (juce::uint32) juce::Random::getSystemRandom().nextInt (1 << 30) + 1;

    if (! bpms.empty())
    {
        auto lo = bpms[bpms.size() / 4];
        auto hi = bpms[bpms.size() * 3 / 4];
        // At least a few BPM wide, so that a library of one tempo still has room.
        const auto mid = (lo + hi) / 2.0;
        lo = std::min (lo, mid - 3.0);
        hi = std::max (hi, mid + 3.0);
        spec.bpmRange = BpmBand { std::floor (lo), std::ceil (hi) };
    }

    return spec;
}

bool AlbumWallController::startFixedSession()
{
    lastError = {};
    const auto pool = poolFrom (library.getTracks());

    if (pool.size() < 2)
    {
        lastError = TRANS ("AlbumWall needs at least two tracks with a known BPM in the library.");
        return false;
    }

    return startSession (fixedSpec (pool), pool);
}

bool AlbumWallController::startSession (const SessionSpec& spec, const TrackPool& pool)
{
    lastError = {};

    try
    {
        session.start (spec, pool);
    }
    catch (const std::exception& e)
    {
        lastError = e.what();
        return false;
    }

    if (session.getPlan().entries.empty())
    {
        lastError = TRANS ("No tracks fit the session.");
        return false;
    }

    player->stop();
    beats.clear();
    player->setNormalize (normalize);
    engine.getAlbumWall().setNormalize (normalize);
    player->load (session.getPlan());
    player->play();
    startTimer (100);
    return true;
}

void AlbumWallController::stop()
{
    stopTimer();
    player->stop();
}

bool AlbumWallController::isRunning() const
{
    const auto status = player->snapshot().status;
    return status == PlayerState::Status::playing || status == PlayerState::Status::paused;
}

void AlbumWallController::setNormalize (bool on)
{
    normalize = on;
    player->setNormalize (on);
    engine.getAlbumWall().setNormalize (on);
}

const CandidateTrack* AlbumWallController::getCurrentTrack() const
{
    if (! isRunning())
        return nullptr;

    const auto& entries = session.getPlan().entries;
    const auto index = (size_t) player->snapshot().index;
    return index < entries.size() ? entries[index].track.get() : nullptr;
}

void AlbumWallController::tick()
{
    player->tick();

    const auto& state = player->snapshot();
    if (state.status == PlayerState::Status::playing && session.extendIfNeeded (state.sessionSec))
        player->update (session.getPlan());
}

void AlbumWallController::changed (const PlayerState& state)
{
    if (state.status == PlayerState::Status::ended || state.status == PlayerState::Status::idle)
        stopTimer();

    if (onChange)
        onChange (state);
}

} // namespace bati
