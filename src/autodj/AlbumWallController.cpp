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
    /** One of the channel's two players, on a FluidoDJ Deck of AlbumWall's channel. Tracks
        are decoded in the background unless the analysis left them ready; a play asked for
        while loading starts as soon as the track is in. */
    class ChannelDeck final : public MixDeck
    {
    public:
        ChannelDeck (AlbumWallChannel& c, int v, AlbumWallTrackCache& cache_, juce::AudioFormatManager& f, juce::ThreadPool& p,
                     AlbumWallDownloads& d)
            : channel (c), voice (v), cache (cache_), formats (f), pool (p), downloads (d)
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
            pool.addJob ([this, gen, where, token = alive, &f = formats, &d = downloads]
            {
                auto decoded = decodeFile (f, d, where);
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
        AlbumWallDownloads& downloads;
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

    pool.addJob ([this, key, location, cueIn, cueOut, catalogBpm, map = track.tempoMap, token = alive]
    {
        if (! *token)
            return;

        auto decoded = decodeFile (formats, downloads, location);
        std::optional<TrackPrep> prep;

        if (decoded != nullptr)
        {
            AudioView view { { decoded->audio.getReadPointer (0), decoded->audio.getReadPointer (1) },
                             (int) decoded->length, decoded->sampleRate };
            prep = prepareTrack (view, cueIn, cueOut, catalogBpm, map);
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
    effects = std::make_unique<ChannelEffects> (engine.getAlbumWall());

    auto voice = std::make_shared<int> (0);
    player = std::make_unique<MixPlayer> (
        [this, voice]() -> std::unique_ptr<MixDeck>
        {
            return std::make_unique<ChannelDeck> (engine.getAlbumWall(), (*voice)++ % AlbumWallChannel::numVoices,
                                                  cache, engine.getFormatManager(), loader, downloads);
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
}

AlbumWallController::~AlbumWallController()
{
    *alive = false;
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
        track->tempoMap = info.tempoMap;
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

        // A track without a genre is never left out by the styles.
        const auto fits = wanted.empty() || info.genre.isEmpty()
            || wanted.count (styles::normalise (info.genre)) > 0
            || wanted.count (styles::normalise (styles::genreFamily (info.genre))) > 0;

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

SessionSpec AlbumWallController::forPlaylist (SessionSpec spec)
{
    spec.playlist = true;
    return spec;
}

TrackPool AlbumWallController::playlistPool (const std::vector<TrackInfo>& tracks, const std::set<juce::String>& ids)
{
    auto pool = poolFrom (tracks);
    for (auto& t : pool)
    {
        if (ids.count (t->id) == 0)
        {
            auto copy = std::make_shared<CandidateTrack> (*t);
            copy->fallback = true;
            t = copy;
        }
    }
    return pool;
}

std::set<juce::String> AlbumWallController::playlistTrackIds (const Playlists& playlists, const std::vector<juce::int64>& nodes)
{
    std::set<juce::String> ids;
    for (const auto node : nodes)
        for (const auto& f : playlists.exportTree (node).getAllTracks())
            ids.insert ("local:" + f.getFullPathName());
    return ids;
}

void AlbumWallController::readPlaylists (const AlbumWallSources& sources)
{
    playlistOutside = 0;

    if (! sources.playlist)
    {
        playlistIds.reset();
        return;
    }

    playlistIds = playlistTrackIds (library.getPlaylists(), sources.playlists);

    for (const auto& id : *playlistIds)
    {
        const juce::File file (id.fromFirstOccurrenceOf ("local:", false, false));
        const auto* info = library.findTrack (file);
        if (info == nullptr || library.isRemoved (file))
            ++playlistOutside;
    }
}

void AlbumWallController::addPlaylistNotes()
{
    if (! playlistIds)
        return;

    juce::StringArray notes;
    notes.add (TRANS ("Playlist: {n} tracks").replace ("{n}", juce::String ((int) playlistIds->size())));

    if (playlistOutside > 0)
        notes.add (TRANS ("{n} playlist tracks are not in the Collection and are left out.")
                       .replace ("{n}", juce::String (playlistOutside)));

    // Playlist tracks the plan could not use while it already plays stand-ins.
    if (session.hasPlan())
    {
        std::set<juce::String> planned;
        bool standIns = false;
        for (const auto& e : session.getPlan().entries)
        {
            planned.insert (e.track->id);
            standIns = standIns || e.track->fallback;
        }

        int unused = 0;
        for (const auto& t : session.getPool())
            if (! t->fallback && planned.count (t->id) == 0 && ! session.getRemoved().contains (t->id)
                && ! session.getPlayedByHand().contains (t->id))
                ++unused;

        if (standIns && unused > 0)
            notes.add (TRANS ("{n} playlist tracks do not fit the BPM curve, so Collection tracks fill in. Leave BPM empty to follow the playlist's own tempo.")
                           .replace ("{n}", juce::String (unused)));
        else if (standIns)
            notes.add (TRANS ("The whole playlist is planned; Collection tracks that suit it follow."));
    }

    for (int i = notes.size(); --i >= 0;)
        sourceNotes.insert (0, notes[i]);
}

//== Sessions ====================================================================
void AlbumWallController::generate (const SessionSpec& requested, AlbumWallSources sources, bool play)
{
    auto spec = sources.playlist ? forPlaylist (requested) : requested;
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
    readPlaylists (sources);

    if (playlistIds && playlistIds->empty())
    {
        search.reset();
        pendingBack = false;
        lastError = TRANS ("The chosen playlists are empty, or no playlist is chosen.");
        sendChangeMessage();
        return;
    }

    if (playlistIds)
    {
        // Playlist only: the playlists' tracks, with the whole collection standing in.
        for (const auto& t : playlistPool (library.getTracks(), *playlistIds))
        {
            search->found[t->id] = t;
            knownLibraryIds.insert (t->id);
        }

        analysePlaylist();
        return searchSources (spec, {});
    }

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

void AlbumWallController::apply (const SessionSpec& requested, AlbumWallSources sources)
{
    if (! hasSession())
        return generate (requested, sources, false);

    const auto spec = sources.playlist ? forPlaylist (requested) : requested;
    lastError = {};
    search = Search { spec, false, false, {} };

    const auto wasPlaylist = playlistIds.has_value();
    readPlaylists (sources);

    if (playlistIds || wasPlaylist)
    {
        // Into, out of or between playlists: every track already in the session is (or stops
        // being) a stand-in, and the collection comes in again with the right flags.
        session.markFallback (playlistIds ? &*playlistIds : nullptr);

        if (playlistIds)
        {
            awaitingLibrary.clear();
            for (const auto& t : playlistPool (library.getTracks(), *playlistIds))
            {
                knownLibraryIds.insert (t->id);
                search->found[t->id] = t;
            }

            analysePlaylist();
            return searchSources (spec, {});
        }
    }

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

    addPlaylistNotes();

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
    player->play();
    startTimer (100);
    sendChangeMessage();
    return true;
}

//== Background analysis =========================================================
void AlbumWallController::analysePlaylist()
{
    if (analysis == nullptr || ! playlistIds)
        return;

    juce::Array<juce::File> files;
    for (const auto& id : *playlistIds)
    {
        const juce::File file (id.fromFirstOccurrenceOf ("local:", false, false));
        const auto* info = library.findTrack (file);
        if (info != nullptr && info->bpm <= 0.0 && ! info->isStreamed() && ! library.isRemoved (file)
            && ! (info->duration > 0.0 && info->duration < 30.0))
        {
            files.add (file);
            awaitingLibrary.insert (id);
        }
    }

    if (! files.isEmpty())
        analysis->add (files, AnalysisQueue::Mode::fillMissing);
}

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
    const auto tracks = playlistIds ? playlistPool (library.getTracks(), *playlistIds) : poolFrom (library.getTracks());
    for (const auto& t : tracks)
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
    if (handing)
        return;

    if (manual)
    {
        // Play while mixing by hand is Back to AlbumWall; with no deck playing, AlbumWall
        // simply goes on with its plan after the track it handed over.
        if (! backToAlbumWall())
        {
            const auto next = manual->keep + 1;
            manual.reset();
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
    else if (! PlaybackGate::request())
    {
        return;
    }
    else if (status == PlayerState::Status::paused)
    {
        player->play();
        startTimer (100);
    }
    else if (hasSession() && ! isSearching())
    {
        if (status == PlayerState::Status::ended)
            player->load (session.getPlan());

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

    // Jumping inside a session that plays is not a start; starting one is gated.
    if (player->snapshot().status != PlayerState::Status::playing && ! PlaybackGate::request())
        return;

    if (player->snapshot().status == PlayerState::Status::ended)
        player->load (session.getPlan());

    player->play (index);
    startTimer (100);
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
    player->stop();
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
namespace
{
    /** The smallest tempo fader range that holds `tempo`. */
    double rangeFor (double tempo)
    {
        for (const auto r : Deck::tempoRanges)
            if (std::abs (tempo) <= r)
                return r;
        return Deck::tempoRanges[std::size (Deck::tempoRanges) - 1];
    }

    double toDb (double gain) { return 20.0 * std::log10 (std::max (gain, 1e-6)); }

    /** EQ, kills and filter of one mixer channel onto another. */
    void copySound (const ChannelStrip::Params& from, ChannelStrip::Params& to)
    {
        to.highDb = from.highDb.load();
        to.midDb = from.midDb.load();
        to.lowDb = from.lowDb.load();
        to.killHigh = from.killHigh.load();
        to.killMid = from.killMid.load();
        to.killLow = from.killLow.load();
        to.filter = from.filter.load();
    }
}

int AlbumWallController::playingVoice() const
{
    auto& channel = engine.getAlbumWall();
    int found = -1;

    for (int v = 0; v < AlbumWallChannel::numVoices; ++v)
    {
        auto& deck = channel.getDeck (v);
        if (deck.hasTrack() && deck.isPlaying())
        {
            if (found >= 0)
                return -1; // both: a transition
            found = v;
        }
    }

    return found;
}

int AlbumWallController::takeOverTarget() const
{
    if (handing || manual || ! isPlaying())
        return -1;

    const auto& state = player->snapshot();
    if (state.transition || state.drop || playingVoice() < 0)
        return -1;

    return takeOverDeck (engine.getDeck (0).isPlaying(), engine.getDeck (1).isPlaying(),
                         focusedDeck != nullptr ? focusedDeck() : 0);
}

bool AlbumWallController::takeOver()
{
    const auto target = takeOverTarget();
    const auto voice = playingVoice();
    if (target < 0 || voice < 0)
        return false;

    auto& channel = engine.getAlbumWall();
    auto& from = channel.getDeck (voice);
    auto track = from.getTrack();
    if (track == nullptr)
        return false;

    // What the deck shows: the session's details and the beat grid AlbumWall measured.
    const auto& state = player->snapshot();
    const auto& entries = session.getPlan().entries;
    if (juce::isPositiveAndBelow (state.index, (int) entries.size()))
    {
        const auto& candidate = *entries[(size_t) state.index].track;
        auto& info = track->info;
        if (info.title.isEmpty())  info.title = candidate.title;
        if (info.artist.isEmpty()) info.artist = candidate.artists.joinIntoString (", ");
        if (candidate.bpm)
        {
            if (info.bpm <= 0.0)          info.bpm = candidate.bpm->bpm;
            if (! info.key.isValid())     info.key = candidate.bpm->key;
        }

        if (candidate.tempoMap.isVariable())
            info.setGrid (candidate.tempoMap, track->getLengthSeconds());

        const auto items = mixItems (session.getPlan());
        if (! candidate.tempoMap.isVariable() && juce::isPositiveAndBelow (state.index, (int) items.size()))
            for (const auto out : { false, true })
                if (const auto grid = beats.grid (items[(size_t) state.index], out); grid && grid->bpm > 0.0)
                {
                    info.bpm = grid->bpm;
                    info.firstBeat = grid->beatSec;
                    break;
                }
    }

    const auto tempo = from.getTempo();
    auto& deck = engine.getDeck (target);
    deck.setTrack (track);
    deck.setSync (false);
    deck.setKeyLock (true);
    deck.setKeyShift (0);
    if (deck.getTempoRange() < std::abs (tempo))
        deck.setTempoRange (rangeFor (tempo));
    deck.setTempo (tempo);

    // The FX assignment moves with the track: the deck goes into AlbumWall's FX units
    // (AlbumWall leaves them when the crossfade is over).
    for (int u = 0; u < AudioEngine::numFxUnits; ++u)
        engine.setFxAssigned (target, u, engine.isFxAssigned (AudioEngine::fxAlbumWall, u));

    // The deck's channel sounds like AlbumWall's: same EQ, filter and fader, and the gain
    // makes up for the levelling, Normalizar and the crossfader.
    auto& master = engine.getMaster();
    const auto& strip = engine.getAlbumWallStrip();
    auto& channelStrip = engine.getChannel (target);
    const auto [xfA, xfB] = AudioEngine::crossfaderGains (master.crossfader);
    const auto assign = engine.getAlbumWallAssign();
    const auto side = assign == AudioEngine::Assign::a ? xfA : assign == AudioEngine::Assign::b ? xfB : 1.0f;

    auto have = target == 0 ? xfA : xfB;
    if (have < 0.5f)
    {
        // The crossfader hides this deck: to its side, or the middle if the other one plays.
        master.crossfader = engine.getDeck (1 - target).isPlaying() ? 0.0f : (target == 0 ? -1.0f : 1.0f);
        const auto [a, b] = AudioEngine::crossfaderGains (master.crossfader);
        have = target == 0 ? a : b;
    }

    copySound (strip, channelStrip);
    channelStrip.volume = strip.volume.load();
    normalizeDb = channel.getDynamicsGainDb();
    const auto gainDb = strip.gainDb.load() + toDb (channel.getLevel (voice)) + normalizeDb
                      + toDb (side / std::max (have, 1e-3f));
    channelStrip.gainDb = (float) juce::jlimit ((double) ChannelStrip::gainMinDb, (double) ChannelStrip::gainMaxDb, gainDb);

    if (engine.onTrackLoaded != nullptr)
        engine.onTrackLoaded (target);

    manual = Manual { state.sessionSec, juce::Time::getMillisecondCounterHiRes(), state.index };
    heardByHand.clear();
    playedByHand.clear();

    engine.setDeckHandoverGain (target, 0.0f);
    engine.startHandover (AudioEngine::Handover::toDeck, target, voice);
    handing = Handing { AudioEngine::Handover::toDeck, target, voice };

    startTimer (100);
    sendChangeMessage();
    return true;
}

int AlbumWallController::backSource() const
{
    if (handing || isSearching() || isPlaying())
        return -1;

    const auto [xfA, xfB] = AudioEngine::crossfaderGains (engine.getMaster().crossfader);
    auto& e = const_cast<AudioEngine&> (engine);
    const auto heard = [&] (int d, float xf)
    {
        return e.getDeck (d).hasTrack() ? ChannelStrip::faderToGain (e.getChannel (d).volume) * xf : 0.0f;
    };

    return backSourceDeck (e.getDeck (0).isPlaying() && e.getDeck (0).hasTrack(),
                           e.getDeck (1).isPlaying() && e.getDeck (1).hasTrack(),
                           e.getMasterDeck(), heard (0, xfA), heard (1, xfB));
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
    if (track == nullptr)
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
        candidate->tempoMap = info.tempoMap;
    }

    Heard heard;
    heard.bpm = deck.getBpm() > 0.0 ? deck.getCurrentBpm() * (1.0 + tempo) : 0.0;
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

    // The deck's level on AlbumWall's channel: its gain, fader and crossfader against
    // AlbumWall's own, so that the handover cannot be heard. Its EQ and filter come along.
    auto& channel = engine.getAlbumWall();
    auto& strip = engine.getAlbumWallStrip();
    const auto& deckStrip = engine.getChannel (deckIndex);
    const auto [xfA, xfB] = AudioEngine::crossfaderGains (engine.getMaster().crossfader);
    const auto assign = engine.getAlbumWallAssign();
    const auto side = assign == AudioEngine::Assign::a ? xfA : assign == AudioEngine::Assign::b ? xfB : 1.0f;

    if (strip.volume.load() < 0.1f)
        strip.volume = deckStrip.volume.load();

    copySound (deckStrip, strip);

    // The FX assignment moves with the track (the deck leaves its units after the crossfade).
    for (int u = 0; u < AudioEngine::numFxUnits; ++u)
        engine.setFxAssigned (AudioEngine::fxAlbumWall, u, engine.isFxAssigned (deckIndex, u));

    const auto deckGain = ChannelStrip::faderToGain (deckStrip.volume) * (deckIndex == 0 ? xfA : xfB)
                        * std::pow (10.0, deckStrip.gainDb.load() / 20.0);
    const auto ownGain = ChannelStrip::faderToGain (strip.volume) * side * std::pow (10.0, strip.gainDb.load() / 20.0);
    // Normalizar will turn it down about as much as it did before the Take Over.
    const auto makeUp = normalize ? std::pow (10.0, -normalizeDb / 20.0) : 1.0;
    const auto level = juce::jlimit (0.05, 4.0, deckGain / std::max (ownGain, 1e-3) * makeUp);

    for (int v = 0; v < AlbumWallChannel::numVoices; ++v)
        channel.setHandoverGain (v, 0.0);

    manual.reset();
    pendingBack = false;
    player->setNormalize (normalize);
    channel.setNormalize (normalize);
    player->load (session.getPlan());
    player->resumeAt (index, position, 1.0 + tempo, level);

    int voice = -1;
    for (int v = 0; v < AlbumWallChannel::numVoices; ++v)
        if (channel.getDeck (v).getTrack() == track)
            voice = v;

    if (voice >= 0)
    {
        engine.startHandover (AudioEngine::Handover::toAlbumWall, deckIndex, voice);
        handing = Handing { AudioEngine::Handover::toAlbumWall, deckIndex, voice };
    }
    else
    {
        // Not ready at once (it should be): no seamless handover, AlbumWall just takes over.
        for (int v = 0; v < AlbumWallChannel::numVoices; ++v)
            channel.setHandoverGain (v, 1.0);
        deck.setPlaying (false);
        for (int u = 0; u < AudioEngine::numFxUnits; ++u)
            engine.setFxAssigned (deckIndex, u, false);
    }

    startTimer (100);
    sendChangeMessage();
    return true;
}

void AlbumWallController::finishHandover()
{
    const auto h = *handing;
    handing.reset();
    auto& channel = engine.getAlbumWall();
    auto& deck = engine.getDeck (h.deck);

    if (h.direction == AudioEngine::Handover::toDeck)
    {
        // AlbumWall lets go of the track (the deck has it) and keeps its plan.
        player->stop();
        for (int u = 0; u < AudioEngine::numFxUnits; ++u)
            engine.setFxAssigned (AudioEngine::fxAlbumWall, u, false);
        deck.sendChangeMessage();
    }
    else
    {
        // The deck is free again.
        deck.setPlaying (false);
        for (int u = 0; u < AudioEngine::numFxUnits; ++u)
            engine.setFxAssigned (h.deck, u, false);
        deck.setTrack (nullptr);
        engine.setDeckHandoverGain (h.deck, 1.0f);
    }

    for (int v = 0; v < AlbumWallChannel::numVoices; ++v)
        channel.setHandoverGain (v, 1.0);

    sendChangeMessage();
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
    if (handing)
    {
        // The player waits until the sound has moved.
        if (engine.isHandingOver())
            return;

        finishHandover();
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
    if ((state.status == PlayerState::Status::ended || state.status == PlayerState::Status::idle) && ! manual && ! handing)
        stopTimer();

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
