#include "autodj/AlbumWallController.h"

#include "audio/PlaybackGate.h"

#include "analysis/AnalysisQueue.h"
#include "analysis/TrackAnalyzer.h"
#include "genre/StyleCatalog.h"
#include "library/Library.h"
#include "streaming/StreamingService.h"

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
    LoadedTrack::Ptr decodeFile (juce::AudioFormatManager& formats, AlbumWallDownloads& downloads, const juce::String& location)
    {
        const auto file = downloads.resolve (location);
        if (! file.existsAsFile())
            return nullptr;

        TrackInfo info;
        info.file = file;
        return AudioEngine::decode (formats, file, &info);
    }

    //==========================================================================
    /** The smallest tempo fader range that holds `tempo`. */
    double rangeFor (double tempo)
    {
        for (const auto r : Deck::tempoRanges)
            if (std::abs (tempo) <= r)
                return r;
        return Deck::tempoRanges[std::size (Deck::tempoRanges) - 1];
    }

    double toDb (double gain)   { return 20.0 * std::log10 (std::max (gain, 1e-6)); }
    double fromDb (double db)   { return std::pow (10.0, db / 20.0); }

    //==========================================================================
    /** One of AlbumWall's two players: deck A or B itself. AlbumWall's moves go to the
        deck's mixer controls (AlbumWallAutomation). Tracks are decoded in the background
        unless the analysis left them ready; a play asked for while loading starts as soon
        as the track is in. A deck AlbumWall has let go of (Take Over) is never touched. */
    class EngineDeck final : public MixDeck
    {
    public:
        using InfoFor = std::function<TrackInfo (const CandidateTrack&, const juce::File&)>;

        EngineDeck (AudioEngine& e, int i, AlbumWallTrackCache& cache_, juce::ThreadPool& p,
                    AlbumWallDownloads& d, InfoFor info)
            : engine (e), index (i), cache (cache_), pool (p), downloads (d), infoFor (std::move (info))
        {
        }

        ~EngineDeck() override { *alive = false; }

        void load (const CandidateTrack& track) override
        {
            ++generation;
            owned = true;
            candidate = track;
            location = track.location;
            loaded = false;
            loadFailed = false;
            pendingPlay.reset();
            playedOnce = false;
            paused = false;

            // AlbumWall needs this deck: whatever it had stops (it is the silent one).
            auto& d = deck();
            d.setPlaying (false);
            d.setSync (false);
            d.setKeyLock (true);
            d.setKeyShift (0);
            if (d.isLooping())
                d.toggleAutoLoop (false);

            if (auto ready = cache.find (location))
            {
                put (ready);
                return;
            }

            const auto gen = generation;
            const auto where = location;
            d.setLoading (true);
            loading = true;
            pool.addJob ([this, gen, where, token = alive, &f = engine.getFormatManager(), &dl = downloads]
            {
                auto decoded = decodeFile (f, dl, where);
                juce::MessageManager::callAsync ([this, gen, where, token, decoded]
                {
                    if (*token && gen == generation)
                        arrived (where, decoded);
                });
            });
        }

        bool play (double atSec) override
        {
            if (loadFailed || ! owned)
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
            if (owned)
                deck().setPlaying (false);
        }

        void resume() override
        {
            paused = false;
            if (owned && loaded && playedOnce)
                deck().setPlaying (true);
        }

        void stop() override
        {
            ++generation;
            endLoading();
            if (owned)
            {
                deck().setPlaying (false);
                // Moves still to come are dropped; a bass cut in place comes back.
                engine.getAlbumWall().cancel (index);
            }
            owned = false;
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
            return owned && loaded && playedOnce && ! paused && ! deck().isPlaying()
                && deck().getPositionSeconds() >= deck().getLengthSeconds() - 0.05;
        }

        void setGain (double value) override                       { if (owned) automation().setGain (index, value); }
        void fade (bool in, double sec) override                    { if (owned) automation().fade (index, in, sec); }
        void ramp (double to, double sec, double delay, GainCurve c) override { if (owned) automation().ramp (index, to, sec, delay, c); }
        void setLowCut (bool on, double delay) override             { if (owned) automation().setLowCut (index, on, delay); }
        void setLevel (double gain, double rampSec) override        { if (owned) automation().setLevel (index, gain, rampSec); }
        void sweepHighPass (double hz, double sec, double delay) override { if (owned) automation().sweepHighPass (index, hz, sec, delay); }

        void setRate (double r) override
        {
            rateValue = r;
            if (! owned)
                return;

            auto& d = deck();
            if (d.getTempoRange() < std::abs (r - 1.0))
                d.setTempoRange (rangeFor (r - 1.0));
            d.setSyncTempo (r - 1.0);
        }

        double rate() const override { return rateValue; }

        void seek (double atSec) override
        {
            if (! owned)
                return;

            if (loaded)
                deck().seekToSeconds (juce::jmax (0.0, atSec));
            else if (pendingPlay)
                pendingPlay = atSec;
        }

        bool adopt (const CandidateTrack& track) override
        {
            ++generation;
            auto& d = deck();
            if (! d.hasTrack() || ! d.isPlaying())
                return false;

            owned = true;
            candidate = track;
            location = track.location;
            loaded = true;
            loadFailed = false;
            pendingPlay.reset();
            playedOnce = true;
            paused = false;
            rateValue = 1.0 + d.getTempo();
            d.setSync (false);
            return true;
        }

        void forget() override
        {
            ++generation;
            endLoading();
            if (owned)
                engine.getAlbumWall().cancel (index);
            owned = false;
            loaded = false;
            pendingPlay.reset();
            playedOnce = false;
        }

    private:
        Deck& deck() const { return engine.getDeck (index); }
        AlbumWallAutomation& automation() const { return engine.getAlbumWall(); }

        /** Our own load is over (or abandoned): the deck stops showing "loading". */
        void endLoading()
        {
            if (loading)
                deck().setLoading (false);
            loading = false;
        }

        void start (double atSec)
        {
            deck().seekToSeconds (juce::jmax (0.0, atSec));
            deck().setPlaying (true);
            playedOnce = true;
        }

        /** On the deck, with what the library (or the source) knows about it shown. */
        void put (LoadedTrack::Ptr track)
        {
            if (infoFor != nullptr && track->info.title.isEmpty() && track->info.bpm <= 0.0)
            {
                auto info = infoFor (candidate, track->file);
                info.file = track->file;
                track->info = info;
            }

            engine.putTrack (index, track);
            loaded = true;
        }

        void arrived (const juce::String& where, LoadedTrack::Ptr decoded)
        {
            endLoading();

            if (decoded == nullptr)
            {
                loadFailed = true;
                if (pendingPlay && onError)
                    onError();
                return;
            }

            cache.add (where, decoded);
            put (decoded);

            if (pendingPlay && ! paused)
            {
                const auto at = *pendingPlay;
                pendingPlay.reset();
                start (at);
            }
        }

        AudioEngine& engine;
        const int index;
        AlbumWallTrackCache& cache;
        juce::ThreadPool& pool;
        AlbumWallDownloads& downloads;
        InfoFor infoFor;
        std::shared_ptr<bool> alive = std::make_shared<bool> (true);

        CandidateTrack candidate;
        juce::String location;
        int generation = 0;
        bool owned = false, loaded = false, loadFailed = false, playedOnce = false, paused = false, loading = false;
        std::optional<double> pendingPlay;
        double rateValue = 1.0;
    };

    /** The riser, on the master. */
    class MasterEffects final : public Effects
    {
    public:
        explicit MasterEffects (AlbumWallAutomation& a) : automation (a) {}
        void riser (double sec, double delay) override { automation.riser (sec, delay); }
        void cancel() override                         { automation.cancelRiser(); }

    private:
        AlbumWallAutomation& automation;
    };
}

//==============================================================================
AlbumWallBeatSource::AlbumWallBeatSource (juce::AudioFormatManager& f, AlbumWallTrackCache& c, AlbumWallDownloads& d)
    : formats (f), cache (c), downloads (d)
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

std::optional<double> AlbumWallBeatSource::firstDrop (const MixItem& item) const
{
    const auto* prep = find (item);
    return prep != nullptr ? prep->drop : std::nullopt;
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

        auto decoded = decodeFile (formats, downloads, location);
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
AlbumWallDownloads::AlbumWallDownloads (juce::File f) : folder (std::move (f))
{
    folder.deleteRecursively();
    folder.createDirectory();
}

AlbumWallDownloads::~AlbumWallDownloads()
{
    closing = true;
    pool.removeAllJobs (true, 20000);
    folder.deleteRecursively();
}

void AlbumWallDownloads::add (StreamingProvider& provider, const StreamingTrack& track)
{
    const std::lock_guard<std::mutex> l (lock);
    auto& entry = entries[locationOf (track)];
    if (entry.provider != nullptr)
        return;

    entry.provider = &provider;
    entry.track = track;
    entry.file = folder.getChildFile (juce::File::createLegalFileName (track.getUid().replaceCharacter (':', '_'))
                                      + "." + (track.fileExtension.isNotEmpty() ? track.fileExtension : juce::String ("mp3")));
}

juce::File AlbumWallDownloads::resolve (const juce::String& location)
{
    if (! isStream (location))
        return juce::File::isAbsolutePath (location) ? juce::File (location) : juce::File();

    std::shared_ptr<std::mutex> busy;
    StreamingProvider* provider = nullptr;
    StreamingTrack track;
    juce::File file;
    {
        const std::lock_guard<std::mutex> l (lock);
        const auto it = entries.find (location);
        if (it == entries.end() || it->second.failed)
            return {};
        if (it->second.done)
            return it->second.file;

        busy = it->second.busy;
        provider = it->second.provider;
        track = it->second.track;
        file = it->second.file;
    }

    // One download per track: a second caller waits for the first.
    const std::lock_guard<std::mutex> one (*busy);
    {
        const std::lock_guard<std::mutex> l (lock);
        const auto& entry = entries[location];
        if (entry.done)
            return entry.file;
        if (entry.failed)
            return {};
    }

    const auto ok = StreamingService::downloadTo (*provider, track, file, &closing);

    const std::lock_guard<std::mutex> l (lock);
    auto& entry = entries[location];
    entry.done = ok;
    entry.failed = ! ok && ! closing;
    return ok ? file : juce::File();
}

void AlbumWallDownloads::prefetch (const juce::String& location)
{
    if (! isStream (location))
        return;

    {
        const std::lock_guard<std::mutex> l (lock);
        const auto it = entries.find (location);
        if (it == entries.end() || it->second.done || it->second.failed)
            return;
    }

    pool.addJob ([this, location] { resolve (location); });
}

void AlbumWallDownloads::forgetExcept (const std::set<juce::String>& keep)
{
    const std::lock_guard<std::mutex> l (lock);

    for (auto& [location, entry] : entries)
    {
        if (entry.done && keep.count (location) == 0)
        {
            entry.file.deleteFile();
            entry.done = false;
        }
    }
}

//==============================================================================
AlbumWallController::AlbumWallController (AudioEngine& e, Library& l)
    : engine (e), library (l),
      downloads (juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("FluidoDJ-albumwall")),
      beats (e.getFormatManager(), cache, downloads)
{
    effects = std::make_unique<MasterEffects> (engine.getAlbumWall());

    // Player 0 is deck A, player 1 deck B.
    auto next = std::make_shared<int> (0);
    player = std::make_unique<MixPlayer> (
        [this, next]() -> std::unique_ptr<MixDeck>
        {
            return std::make_unique<EngineDeck> (engine, (*next)++ % AudioEngine::numDecks, cache, loader, downloads,
                                                 [this] (const CandidateTrack& t, const juce::File& f) { return infoFor (t, f); });
        },
        [this] (const PlayerState& s) { changed (s); },
        &beats, effects.get());

    player->setReplacer ([this] (int index) -> std::optional<MixPlan>
    {
        if (session.replaceUnplayable (index))
        {
            sendChangeMessage();
            return session.getPlan();
        }
        return std::nullopt;
    });

    library.addChangeListener (this);

    // The DJ's Play/Pause, Cue or Load on a deck while AlbumWall plays on them is a Take Over.
    engine.beforeLoad = [this] (int d) { return allowDeckAction (d); };
    for (int d = 0; d < AudioEngine::numDecks; ++d)
        engine.getDeck (d).beforeTransport = [this, d] { return allowDeckAction (d); };
}

AlbumWallController::~AlbumWallController()
{
    *alive = false;
    engine.beforeLoad = nullptr;
    for (int d = 0; d < AudioEngine::numDecks; ++d)
        engine.getDeck (d).beforeTransport = nullptr;
    engine.getAlbumWall().setDriving (false);
    library.removeChangeListener (this);
    if (analysis != nullptr)
        analysis->removeChangeListener (this);

    stopTimer();
    player->stop();
    loader.removeAllJobs (true, 10000);
    streamAnalysis.removeAllJobs (true, 20000);
}

void AlbumWallController::setServices (StreamingService* s, AnalysisQueue* a)
{
    if (analysis != nullptr)
        analysis->removeChangeListener (this);

    streaming = s;
    analysis = a;

    if (analysis != nullptr)
        analysis->addChangeListener (this);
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

juce::Array<juce::File> AlbumWallController::missingBpmFor (const std::vector<TrackInfo>& tracks, const SessionSpec& spec, int maxFiles)
{
    std::set<juce::String> wanted;
    for (const auto& st : stylesOf (spec))
    {
        wanted.insert (styles::normalise (st));
        for (const auto& nb : styles::neighbours (st))
            wanted.insert (styles::normalise (nb));
    }

    juce::Array<juce::File> files;

    for (const auto& info : tracks)
    {
        if (files.size() >= maxFiles)
            break;

        if (info.bpm > 0.0 || info.isStreamed() || (info.duration > 0.0 && info.duration < 30.0))
            continue;

        const auto fits = wanted.empty()
            || (info.genre.isNotEmpty()
                && (wanted.count (styles::normalise (info.genre)) > 0
                    || wanted.count (styles::normalise (styles::genreFamily (info.genre))) > 0));

        if (fits)
            files.add (info.file);
    }

    return files;
}

TrackPtr AlbumWallController::trackFrom (const StreamingTrack& t, const juce::String& style)
{
    if (! t.playable || t.duration < 90.0 || t.duration > 720.0)
        return nullptr;

    auto track = std::make_shared<CandidateTrack>();
    track->id = t.getUid();
    track->provider = t.provider;
    track->location = AlbumWallDownloads::locationOf (t);
    track->title = t.title;
    if (t.artist.isNotEmpty())
        track->artists.add (t.artist);
    track->durationSec = t.duration;

    for (const auto& st : { style, t.genre })
        if (const auto n = styles::normalise (st); n.isNotEmpty())
            track->styles.addIfNotAlreadyThere (n);

    if (t.bpm > 0.0)
    {
        const auto fixed = styles::correctOctave (t.bpm, track->styles);
        BpmInfo bpm;
        bpm.bpm = std::round (fixed.bpm * 10.0) / 10.0;
        bpm.key = t.key;
        bpm.source = t.provider;
        bpm.confidence = fixed.adjusted ? 0.6 : 0.75;
        bpm.octaveAdjusted = fixed.adjusted;
        bpm.resolvedAt = juce::Time::getCurrentTime().toISO8601 (true);
        track->bpm = bpm;
    }

    return track;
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

//== Sessions ====================================================================
void AlbumWallController::generate (const SessionSpec& requested, AlbumWallSources sources, bool play)
{
    auto spec = requested;
    if (spec.seed == 0)
        spec.seed = (juce::uint32) juce::Random::getSystemRandom().nextInt (1 << 30) + 1;

    if (play && ! PlaybackGate::request())
        play = false;

    lastError = {};
    search = Search { spec, true, play, {} };
    awaitingLibrary.clear();
    awaitingStreams.clear();
    searchedSources.clear();
    knownLibraryIds.clear();

    if (sources.library)
        for (const auto& t : poolFrom (library.getTracks()))
        {
            search->found[t->id] = t;
            knownLibraryIds.insert (t->id);
        }

    if (sources.library)
        analyseMissing (spec);

    searchSources (spec, sources);
}

void AlbumWallController::apply (const SessionSpec& spec, AlbumWallSources sources)
{
    if (! hasSession())
        return generate (spec, sources, false);

    lastError = {};
    search = Search { spec, false, false, {} };

    if (sources.library)
    {
        for (const auto& t : poolFrom (library.getTracks()))
            if (knownLibraryIds.insert (t->id).second)
                search->found[t->id] = t;

        analyseMissing (spec);
    }

    searchSources (spec, sources);
}

void AlbumWallController::searchSources (const SessionSpec& spec, AlbumWallSources sources)
{
    ++searchGeneration;
    searchesLeft = 0;
    sourceNotes.clear();
    foundPerSource.clear();

    juce::StringArray providerIds;
    if (sources.audius)  providerIds.add ("audius");
    if (sources.archive) providerIds.add ("archive");

    auto styleList = stylesOf (spec);
    if (styleList.isEmpty())
        styleList.add ({});
    while (styleList.size() > 6)
        styleList.remove (styleList.size() - 1);

    // Tempo windows for the services that filter by tempo; Audius sometimes reports half
    // tempo, so those are asked for too.
    std::vector<BpmBand> windows = bpmWindowsFor (spec);
    if (spec.allowHalfDouble)
        for (const auto w : bpmWindowsFor (spec))
            windows.push_back ({ std::floor (w.min / 2.0), std::ceil (w.max / 2.0) });
    if (windows.empty())
        windows.push_back ({});

    const auto generation = searchGeneration;

    for (const auto& id : providerIds)
    {
        auto* provider = streaming != nullptr ? streaming->getProvider (id) : nullptr;
        if (provider == nullptr)
            continue;

        searchedSources.insert (id);
        const auto byTempo = id == "audius";

        for (const auto& style : styleList)
            for (const auto& w : byTempo ? windows : std::vector<BpmBand> { BpmBand {} })
            {
                StreamingProvider::StyleQuery q;
                q.style = style;
                q.bpmMin = w.min;
                q.bpmMax = w.max;
                ++searchesLeft;

                streaming->searchStyle (*provider, q,
                    [this, token = alive, generation, provider, style] (StreamingResults results)
                    {
                        if (! *token || generation != searchGeneration)
                            return;

                        for (const auto& t : results.tracks)
                            downloads.add (*provider, t);

                        received (provider->getName(), results, style);
                        if (--searchesLeft == 0)
                            searchFinished();
                    });
            }
    }

    if (searchesLeft == 0)
        searchFinished();
    else
        sendChangeMessage();
}

void AlbumWallController::received (const juce::String& providerName, const StreamingResults& results, const juce::String& style)
{
    if (! search)
        return;

    if (results.error.isNotEmpty())
    {
        const auto note = providerName + ": " + results.error;
        sourceNotes.addIfNotAlreadyThere (note);
    }

    auto& count = foundPerSource[providerName];

    for (const auto& t : results.tracks)
    {
        auto track = trackFrom (t, style);
        if (track == nullptr)
            continue;

        auto& slot = search->found[track->id];
        if (slot == nullptr)
        {
            slot = track;
            ++count;
        }
        else if (! slot->styles.contains (track->styles[0]))
        {
            auto merged = std::make_shared<CandidateTrack> (*slot);
            merged->styles.addIfNotAlreadyThere (track->styles[0]);
            slot = merged;
        }
    }
}

void AlbumWallController::searchFinished()
{
    if (! search)
        return;

    for (const auto& [name, count] : foundPerSource)
        sourceNotes.insert (0, TRANS ("{source}: {n} tracks").replace ("{source}", name).replace ("{n}", juce::String (count)));

    auto current = std::move (*search);
    search.reset();

    TrackPool pool;
    for (const auto& [id, t] : current.found)
        pool.push_back (t);

    if (current.generate)
    {
        lastError = {};

        try
        {
            session.start (current.spec, pool);
        }
        catch (const std::exception& e)
        {
            lastError = e.what();
        }

        if (lastError.isEmpty() && session.getPlan().entries.empty())
            lastError = pool.empty() ? TRANS ("No tracks found in the chosen sources.") : TRANS ("No tracks fit the session.");

        player->stop();
        beats.clear();
        downloads.forgetExcept ({});

        if (lastError.isEmpty())
        {
            player->setNormalize (normalize);
            engine.getAlbumWall().setNormalize (normalize);
            player->load (session.getPlan());

            // A new session while mixing by hand: its clock starts now.
            if (manual)
                manual = Manual { 0.0, juce::Time::getMillisecondCounterHiRes(), -1 };

            if (pendingBack)
            {
                pendingBack = false;
                if (const auto d = backSource(); d >= 0)
                    resumeFrom (d);
            }
            else if (current.play)
            {
                manual.reset();
                beginDriving();
                player->play();
                startTimer (100);
            }
        }
        else
        {
            pendingBack = false;
        }
    }
    else
    {
        session.apply (current.spec, pool, keepIndex());
        planChanged();
    }

    // Internet tracks without a tempo (the Archive gives none) are measured in the background.
    int queued = 0;
    for (const auto& t : pool)
        if (! t->bpm && AlbumWallDownloads::isStream (t->location) && queued++ < 16)
            analyseStream (t);

    sendChangeMessage();
}

bool AlbumWallController::startSession (const SessionSpec& spec, const TrackPool& pool)
{
    lastError = {};
    search.reset();
    ++searchGeneration;
    searchesLeft = 0;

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
    manual.reset();
    beginDriving();
    player->play();
    startTimer (100);
    sendChangeMessage();
    return true;
}

//== Background analysis =========================================================
void AlbumWallController::analyseMissing (const SessionSpec& spec)
{
    if (analysis == nullptr)
        return;

    const auto files = missingBpmFor (library.getTracks(), spec, 200);
    for (const auto& f : files)
        awaitingLibrary.insert ("local:" + f.getFullPathName());

    if (! files.isEmpty())
        analysis->add (files, AnalysisQueue::Mode::fillMissing);
}

void AlbumWallController::analyseStream (const TrackPtr& track)
{
    if (! awaitingStreams.insert (track->id).second)
        return;

    const auto id = track->id;
    const auto location = track->location;
    std::vector<styles::BpmRange> ranges;
    for (const auto& st : track->styles)
        for (const auto& r : styles::tempoRanges (st))
            ranges.push_back (r);

    streamAnalysis.addJob ([this, id, location, ranges, token = alive, &formats = engine.getFormatManager()]
    {
        if (! *token)
            return;

        std::optional<AnalysisSummary> summary;
        const auto file = downloads.resolve (location);

        if (file.existsAsFile())
        {
            std::atomic<bool> cancel { false };
            const auto result = TrackAnalyzer::analyseFile (file, formats, &cancel, ranges);
            if (result.ok)
            {
                AnalysisSummary s;
                s.bpm = result.bpm;
                s.key = result.key;
                s.bpmConfidence = result.bpm > 0.0 ? 0.8 : 0.0;
                s.keyConfidence = result.keyConfidence;
                s.analyzedAt = juce::Time::getCurrentTime().toISO8601 (true);
                summary = s;
            }
        }

        juce::MessageManager::callAsync ([this, id, summary, token]
        {
            if (*token)
                streamAnalysed (id, summary);
        });
    });
}

void AlbumWallController::streamAnalysed (const juce::String& id, std::optional<AnalysisSummary> summary)
{
    if (awaitingStreams.erase (id) == 0)
        return;

    if (summary && summary->bpm > 0.0 && session.hasPlan())
    {
        session.addAnalyses ({ { id, *summary } }, keepIndex());
        planChanged();
    }

    tidyDownloads();
    sendChangeMessage();
}

void AlbumWallController::changeListenerCallback (juce::ChangeBroadcaster*)
{
    libraryChanged();
}

void AlbumWallController::dropRemovedTracks()
{
    if (library.getRemovedCount() == 0)
        return;

    const auto removed = [this] (const autodj::TrackPtr& t)
    {
        return t->provider == "library" && library.isRemoved (juce::File (t->location));
    };

    if (search.has_value())
        for (auto it = search->found.begin(); it != search->found.end();)
            it = removed (it->second) ? search->found.erase (it) : std::next (it);

    juce::StringArray gone;
    for (const auto& t : session.getPool())
        if (removed (t))
            gone.add (t->id);

    for (const auto& id : gone)
        awaitingLibrary.erase (id);

    if (! gone.isEmpty())
    {
        session.dropTracks (gone, keepIndex());
        if (session.hasPlan())
            planChanged();
    }
}

void AlbumWallController::libraryChanged()
{
    dropRemovedTracks();

    if (awaitingLibrary.empty())
        return;

    // Library tracks analysed since the session asked for them join it.
    TrackPool ready;
    for (const auto& t : poolFrom (library.getTracks()))
        if (awaitingLibrary.erase (t->id) > 0 && knownLibraryIds.insert (t->id).second)
            ready.push_back (t);

    if (analysis != nullptr && ! analysis->isBusy())
        awaitingLibrary.clear();

    if (! ready.empty() && session.hasPlan())
    {
        session.apply (session.getSpec(), ready, keepIndex());
        planChanged();
    }
    else
    {
        sendChangeMessage();
    }
}

void AlbumWallController::tidyDownloads()
{
    // Keep what is playing and the next few tracks; analysis downloads in progress keep theirs.
    std::set<juce::String> keep;
    const auto& entries = session.getPlan().entries;
    const auto from = juce::jmax (0, keepIndex() - 1);

    for (auto i = from; i < juce::jmin ((int) entries.size(), from + 5); ++i)
        keep.insert (entries[(size_t) i].track->location);

    for (const auto& t : session.getPool())
        if (awaitingStreams.count (t->id) > 0)
            keep.insert (t->location);

    downloads.forgetExcept (keep);
}

//== Transport ===================================================================
void AlbumWallController::playPause()
{
    if (manual)
    {
        // Play while mixing by hand is Back to AlbumWall; with no deck playing, AlbumWall
        // simply goes on with its plan after the track it played last.
        if (! backToAlbumWall())
        {
            const auto next = manual->keep + 1;
            if (next < (int) session.getPlan().entries.size())
                playFrom (next);
            else
                sendChangeMessage();
        }
        return;
    }

    const auto status = player->snapshot().status;

    if (status == PlayerState::Status::playing)
    {
        player->pause();
    }
    else if (status != PlayerState::Status::paused && backSource() >= 0)
    {
        // A deck plays already: AlbumWall starts from it (Back to AlbumWall).
        backToAlbumWall();
    }
    else if (! PlaybackGate::request())
    {
        return;
    }
    else if (status == PlayerState::Status::paused)
    {
        beginDriving();
        player->play();
        startTimer (100);
    }
    else if (hasSession() && ! isSearching())
    {
        if (status == PlayerState::Status::ended)
            player->load (session.getPlan());

        beginDriving();
        player->play();
        startTimer (100);
    }
    else if (! isSearching())
    {
        generate (formSpec, formSources, true);
    }
}

void AlbumWallController::playFrom (int index)
{
    if (! hasSession() || index < 0 || index >= (int) session.getPlan().entries.size())
        return;

    // With a deck playing by hand, AlbumWall starts from it instead of cutting it.
    if (! isRunning() && backSource() >= 0)
    {
        backToAlbumWall();
        return;
    }

    // Jumping inside a session that plays is not a start; starting one is gated.
    if (player->snapshot().status != PlayerState::Status::playing && ! PlaybackGate::request())
        return;

    if (player->snapshot().status == PlayerState::Status::ended)
        player->load (session.getPlan());

    manual.reset();
    beginDriving();
    player->play (index);
    startTimer (100);
}

void AlbumWallController::beginDriving()
{
    // AlbumWall mixes with the channel faders, the crossfader in the middle.
    if (! engine.getAlbumWall().isDriving())
        engine.getMaster().crossfader = 0.0f;

    engine.getAlbumWall().setNormalize (normalize);
    engine.getAlbumWall().setDriving (true);
}

TrackInfo AlbumWallController::infoFor (const CandidateTrack& t, const juce::File& file) const
{
    if (! AlbumWallDownloads::isStream (t.location))
        if (const auto* known = library.findTrack (file))
            return *known;

    TrackInfo info;
    info.file = file;
    info.title = t.title;
    info.artist = t.artists.joinIntoString (", ");
    info.duration = t.durationSec;
    if (t.bpm)
    {
        info.bpm = t.bpm->bpm;
        info.key = t.bpm->key;
    }
    if (! t.styles.isEmpty())
        info.genre = t.styles[0];

    if (AlbumWallDownloads::isStream (t.location))
        info.source = t.provider == "archive" ? juce::String ("Internet Archive")
                                              : t.provider.substring (0, 1).toUpperCase() + t.provider.substring (1);
    return info;
}

void AlbumWallController::skip()
{
    if (isRunning())
        player->skip();
}

bool AlbumWallController::drop (DropMode mode)
{
    return isRunning() && player->drop (mode);
}

void AlbumWallController::stop()
{
    stopTimer();
    manual.reset();
    pendingBack = false;
    fadingOut.reset();
    player->stop();
    engine.getAlbumWall().setDriving (false);
}

bool AlbumWallController::isRunning() const
{
    const auto status = player->snapshot().status;
    return status == PlayerState::Status::playing || status == PlayerState::Status::paused;
}

bool AlbumWallController::isPlaying() const
{
    return player->snapshot().status == PlayerState::Status::playing;
}

void AlbumWallController::setNormalize (bool on)
{
    normalize = on;
    player->setNormalize (on);
    engine.getAlbumWall().setNormalize (on);
}

//== Plan edits ==================================================================
int AlbumWallController::keepIndex() const
{
    if (manual)
        return manual->keep;

    return isRunning() ? player->snapshot().index : -1;
}

void AlbumWallController::planChanged()
{
    if (isRunning())
        player->update (session.getPlan());
    else
        player->load (session.getPlan());

    sendChangeMessage();
}

void AlbumWallController::togglePin (int index)
{
    if (index <= keepIndex())
        return;

    session.togglePin (index);
    planChanged();
}

void AlbumWallController::remove (int index)
{
    if (index <= keepIndex())
        return;

    session.remove (index, keepIndex());
    planChanged();
}

void AlbumWallController::swap (int index)
{
    if (index <= keepIndex())
        return;

    session.swap (index, keepIndex());
    planChanged();
}

void AlbumWallController::restoreRemoved()
{
    session.restoreRemoved (keepIndex());
    planChanged();
}

void AlbumWallController::setOverride (const juce::String& trackId, double bpm, const MusicalKey& key)
{
    if (bpm > 0.0)
    {
        session.setOverride (trackId, { bpm, key }, keepIndex());

        if (trackId.startsWith ("local:"))
            if (const auto path = trackId.fromFirstOccurrenceOf ("local:", false, false); juce::File::isAbsolutePath (path))
                library.applyAnalysis (juce::File (path), bpm, key);
    }
    else
    {
        session.clearOverride (trackId, keepIndex());
    }

    planChanged();
}

//== Take Over / Back to AlbumWall ===============================================
bool AlbumWallController::sounds (int deckIndex) const
{
    auto& e = const_cast<AudioEngine&> (engine);
    if (! e.getDeck (deckIndex).isPlaying() || ! e.getDeck (deckIndex).hasTrack())
        return false;

    // Playing, but with the crossfader all the way to the other side, a deck is silent.
    const auto [xfA, xfB] = AudioEngine::crossfaderGains (e.getMaster().crossfader);
    return (deckIndex == 0 ? xfA : xfB) > 0.01f;
}

int AlbumWallController::takeOverTarget() const
{
    if (manual || ! isRunning())
        return -1;

    const auto& state = player->snapshot();
    if (state.transition || state.drop)
        return -1;

    const auto current = player->currentDeck();
    if (current < 0)
        return -1;

    // The deck AlbumWall plays on goes on as it is; the DJ gets the silent one.
    const auto other = 1 - current;
    return sounds (other) ? -1 : other;
}

bool AlbumWallController::takeOver()
{
    const auto target = takeOverTarget();
    if (target < 0)
        return false;

    const auto& state = player->snapshot();
    manual = Manual { state.sessionSec, juce::Time::getMillisecondCounterHiRes(), state.index };
    heardByHand.clear();
    playedByHand.clear();
    fadingOut.reset();

    // Nothing is touched: what plays goes on playing, with the controls where they are.
    // Only Normalizar's compressor leaves the master, so the deck playing is turned down on
    // its Gain knob by what the compressor was taking away, and the level does not move.
    const auto playing = player->currentDeck();
    player->detach();
    auto& automation = engine.getAlbumWall();
    normalizeDb = automation.isNormalizing() ? automation.getDynamicsGainDb() : 0.0;
    if (playing >= 0)
    {
        auto& strip = engine.getChannel (playing);
        strip.gainDb = (float) juce::jlimit ((double) ChannelStrip::gainMinDb, (double) ChannelStrip::gainMaxDb,
                                             strip.gainDb.load() + normalizeDb);
    }
    automation.setDriving (false);

    for (int d = 0; d < AudioEngine::numDecks; ++d)
        engine.getDeck (d).sendChangeMessage();

    startTimer (100);
    sendChangeMessage();
    return true;
}

bool AlbumWallController::allowDeckAction (int deckIndex)
{
    juce::ignoreUnused (deckIndex);

    // AlbumWall is not on the decks: the DJ's actions are theirs.
    if (manual || ! isRunning())
        return true;

    // A Take Over first; in the middle of a transition AlbumWall keeps mixing.
    return takeOver();
}

int AlbumWallController::backSource() const
{
    if (isSearching() || isPlaying())
        return -1;

    // Paused, AlbumWall still has the decks: Play goes on with them.
    if (! manual && player->snapshot().status == PlayerState::Status::paused)
        return -1;

    const auto [xfA, xfB] = AudioEngine::crossfaderGains (engine.getMaster().crossfader);
    auto& e = const_cast<AudioEngine&> (engine);
    const auto heard = [&] (int d, float xf)
    {
        return e.getDeck (d).hasTrack() ? ChannelStrip::faderToGain (e.getChannel (d).volume) * xf : 0.0f;
    };

    return backSourceDeck (e.getDeck (0).isPlaying() && e.getDeck (0).hasTrack(),
                           e.getDeck (1).isPlaying() && e.getDeck (1).hasTrack(),
                           e.getMaster().crossfader.load(), heard (0, xfA), heard (1, xfB));
}

bool AlbumWallController::backToAlbumWall()
{
    const auto source = backSource();
    if (source < 0)
        return false;

    const auto ended = player->snapshot().status == PlayerState::Status::ended;
    if (! hasSession() || (ended && ! manual))
    {
        // No session to go back to: one from the form's values, then back.
        pendingBack = true;
        generate (formSpec, formSources, false);
        return true;
    }

    return resumeFrom (source);
}

bool AlbumWallController::resumeFrom (int deckIndex)
{
    auto& deck = engine.getDeck (deckIndex);
    const auto track = deck.getTrack();
    if (track == nullptr || ! deck.isPlaying())
        return false;

    // The deck's track as one of AlbumWall's.
    const auto& info = track->info;
    const auto path = track->file.getFullPathName();
    auto candidate = std::make_shared<CandidateTrack>();
    candidate->id = "local:" + path;
    candidate->provider = info.isStreamed() ? info.source : juce::String ("library");
    candidate->location = path;
    candidate->title = info.getTitleOrFileName();
    if (info.artist.isNotEmpty())
        candidate->artists.add (info.artist);
    candidate->durationSec = track->getLengthSeconds();
    candidate->styles = stylesOfGenre (info.genre);

    const auto tempo = deck.getTempo();
    if (deck.getBpm() > 0.0)
    {
        BpmInfo bpm;
        bpm.bpm = deck.getBpm();
        bpm.key = info.key;
        bpm.source = "deck";
        bpm.confidence = 0.85;
        candidate->bpm = bpm;
    }

    Heard heard;
    heard.bpm = deck.getBpm() > 0.0 ? deck.getBpm() * (1.0 + tempo) : 0.0;
    heard.key = deck.getEffectiveKey();
    heard.styles = candidate->styles;

    // The session's clock kept running while the DJ mixed by hand.
    const auto position = deck.getPositionSeconds();
    const auto& state = player->snapshot();
    double clock = position;
    int keep = -1;

    if (manual)
    {
        countPlaysByHand (0.0);
        clock = manual->sessionSec + (juce::Time::getMillisecondCounterHiRes() - manual->sinceMs) / 1000.0;
        keep = manual->keep;
    }
    else if (state.status == PlayerState::Status::paused)
    {
        clock = state.sessionSec;
        keep = state.index;
    }

    const auto index = session.resume (candidate, position, clock, heard, keep, playedByHand);
    if (index < 0)
        return false;

    cache.add (candidate->location, track);

    // AlbumWall mixes with the crossfader in the middle: the deck's Gain knob makes up
    // for what the crossfader takes away, so the level does not move.
    auto& master = engine.getMaster();
    auto& strip = engine.getChannel (deckIndex);
    if (std::abs (master.crossfader.load()) > 0.001f)
    {
        const auto [xfA, xfB] = AudioEngine::crossfaderGains (master.crossfader);
        const auto have = deckIndex == 0 ? xfA : xfB;
        const auto centre = AudioEngine::crossfaderGains (0.0f).first;
        const auto gainDb = strip.gainDb.load() + toDb (have / centre);
        strip.gainDb = (float) juce::jlimit ((double) ChannelStrip::gainMinDb, (double) ChannelStrip::gainMaxDb, gainDb);
        master.crossfader = 0.0f;
    }

    // Normalizar's compressor comes back on the master and takes away about what it took
    // at the Take Over: the deck gets that back on its Gain knob.
    if (normalize && manual && normalizeDb < 0.0)
        strip.gainDb = (float) juce::jlimit ((double) ChannelStrip::gainMinDb, (double) ChannelStrip::gainMaxDb,
                                             strip.gainDb.load() - normalizeDb);

    manual.reset();
    pendingBack = false;
    player->setNormalize (normalize);
    player->load (session.getPlan());
    beginDriving();

    // The deck goes on as it is, at its own level (its Gain knob), until the next track.
    player->resumeAt (index, position, 1.0 + tempo, fromDb (strip.gainDb.load()), deckIndex);

    // The other deck, if it plays too, fades out: AlbumWall needs it for the next track.
    const auto other = 1 - deckIndex;
    if (engine.getDeck (other).isPlaying())
    {
        engine.getAlbumWall().fade (other, false, otherFadeSec);
        fadingOut = FadingOut { other };
    }

    startTimer (100);
    sendChangeMessage();
    return true;
}

void AlbumWallController::countPlaysByHand (double seconds)
{
    // A track counts as played once it has sounded for half a minute, like the history.
    constexpr double playedAfterSec = 30.0;

    for (int d = 0; d < AudioEngine::numDecks; ++d)
    {
        auto& deck = engine.getDeck (d);
        const auto track = deck.getTrack();
        if (track == nullptr || ! deck.isPlaying() || ! engine.isAudibleOnMaster (d))
            continue;

        const auto id = "local:" + track->file.getFullPathName();
        if ((heardByHand[id] += seconds) >= playedAfterSec)
            playedByHand.addIfNotAlreadyThere (id);
    }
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
    if (fadingOut && engine.getAlbumWall().getGain (fadingOut->deck) < 1.0e-4)
    {
        // Faded out: it stops, unless AlbumWall has already put the next track on it.
        if (! manual && player->currentDeck() != fadingOut->deck)
            engine.getDeck (fadingOut->deck).setPlaying (false);
        fadingOut.reset();
    }

    if (manual)
    {
        countPlaysByHand (0.1);
        return;
    }

    player->tick();

    const auto& state = player->snapshot();
    if (state.status == PlayerState::Status::playing && session.extendIfNeeded (state.sessionSec))
    {
        player->update (session.getPlan());
        sendChangeMessage();
    }

    // Internet tracks are downloaded ahead of their turn.
    const auto& entries = session.getPlan().entries;
    for (auto i = state.index + 1; i <= state.index + 2 && i < (int) entries.size(); ++i)
        if (i >= 0)
            downloads.prefetch (entries[(size_t) i].track->location);
}

void AlbumWallController::changed (const PlayerState& state)
{
    if ((state.status == PlayerState::Status::ended || state.status == PlayerState::Status::idle) && ! manual)
    {
        stopTimer();
        engine.getAlbumWall().setDriving (false);
    }

    if (state.index != lastIndex)
    {
        lastIndex = state.index;
        tidyDownloads();
    }

    if (onChange)
        onChange (state);

    sendChangeMessage();
}

} // namespace bati
