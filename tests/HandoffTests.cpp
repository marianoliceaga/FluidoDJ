#include <juce_core/juce_core.h>

#include "app/Settings.h"
#include "audio/AudioEngine.h"
#include "autodj/AlbumWallController.h"
#include "autodj/AutoDjSession.h"
#include "autodj/Handoff.h"
#include "library/Database.h"
#include "library/Library.h"

/** Take Over and Back to AlbumWall: which deck, which track follows, the plan after coming
    back, and a handover that cannot be heard. */
namespace bati
{

namespace
{
    constexpr double rate = 44100.0;
    constexpr int block = 512;

    struct FakeDevice : juce::AudioIODevice
    {
        FakeDevice() : juce::AudioIODevice ("Fake", "Fake") {}
        juce::StringArray getOutputChannelNames() override { return { "1", "2" }; }
        juce::StringArray getInputChannelNames() override { return {}; }
        juce::Array<double> getAvailableSampleRates() override { return { rate }; }
        juce::Array<int> getAvailableBufferSizes() override { return { block }; }
        int getDefaultBufferSize() override { return block; }
        juce::String open (const juce::BigInteger&, const juce::BigInteger&, double, int) override { return {}; }
        void close() override {}
        bool isOpen() override { return true; }
        void start (juce::AudioIODeviceCallback*) override {}
        void stop() override {}
        bool isPlaying() override { return true; }
        juce::String getLastError() override { return {}; }
        int getCurrentBufferSizeSamples() override { return block; }
        double getCurrentSampleRate() override { return rate; }
        int getCurrentBitDepth() override { return 32; }
        juce::BigInteger getActiveOutputChannels() const override { return 3; }
        juce::BigInteger getActiveInputChannels() const override { return 0; }
        int getOutputLatencyInSamples() override { return 0; }
        int getInputLatencyInSamples() override { return 0; }
    };

    /** Music-like test audio: a chord with a slow tremolo and a little noise. */
    LoadedTrack::Ptr musicTrack (double seconds)
    {
        LoadedTrack::Ptr track = new LoadedTrack();
        const auto n = (int) (seconds * rate);
        track->sampleRate = rate;
        track->length = n;
        track->audio.setSize (2, n + LoadedTrack::padding);
        track->audio.clear();
        juce::Random random (7);

        for (int i = 0; i < n; ++i)
        {
            const auto t = i / rate;
            const auto twoPi = juce::MathConstants<double>::twoPi;
            const auto v = 0.15 * (std::sin (twoPi * 220.0 * t) + std::sin (twoPi * 277.2 * t) + std::sin (twoPi * 329.6 * t))
                             * (0.8 + 0.2 * std::sin (twoPi * 0.5 * t))
                         + 0.03 * (random.nextFloat() * 2.0f - 1.0f);
            track->audio.setSample (0, i, (float) v);
            track->audio.setSample (1, i, (float) v);
        }

        track->buildWaveform();
        return track;
    }

    juce::File writeKickWav (const juce::File& file, double bpm, double seconds)
    {
        const auto n = (int) (seconds * rate);
        juce::AudioBuffer<float> audio (2, n);
        audio.clear();

        for (auto at = 0.1; at < seconds; at += 60.0 / bpm)
        {
            double phase = 0.0;
            for (int i = 0; i < (int) (0.15 * rate) && (int) (at * rate) + i < n; ++i)
            {
                const auto t = i / rate;
                phase += juce::MathConstants<double>::twoPi * (50.0 + 70.0 * std::exp (-t * 30.0)) / rate;
                const auto v = (float) (0.7 * std::sin (phase) * std::exp (-t * 15.0));
                audio.addSample (0, (int) (at * rate) + i, v);
                audio.addSample (1, (int) (at * rate) + i, v);
            }
        }

        for (int i = 0; i < n; ++i)
        {
            const auto pad = (float) (0.05 * std::sin (juce::MathConstants<double>::twoPi * 220.0 * i / rate));
            audio.addSample (0, i, pad);
            audio.addSample (1, i, pad);
        }

        file.deleteFile();
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream (file.createOutputStream().release());
        if (auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (16)))
            writer->writeFromAudioSampleBuffer (audio, 0, n);
        return file;
    }

    double db (double g) { return 20.0 * std::log10 (std::max (g, 1e-9)); }

    autodj::TrackPtr candidate (const juce::String& id, double bpm, const char* key, const char* style, double seconds = 300.0)
    {
        auto t = std::make_shared<autodj::CandidateTrack>();
        t->id = id;
        t->provider = "library";
        t->location = id;
        t->title = id;
        t->artists = { "Artist " + id };
        t->durationSec = seconds;
        if (style != nullptr)
            t->styles = autodj::stylesOfGenre (style);
        autodj::BpmInfo b;
        b.bpm = bpm;
        b.key = MusicalKey::parse (key);
        b.confidence = 0.9;
        t->bpm = b;
        return t;
    }
}

class HandoffTests final : public juce::UnitTest
{
public:
    HandoffTests() : juce::UnitTest ("Take Over and Back to AlbumWall", "FluidoDJ") {}

    void runTest() override
    {
        decks();
        follower();
        resume();
        wholeRound();

        for (const auto tempo : { 0.0, 0.03 })
        {
            engineHandover (AudioEngine::Handover::toDeck, tempo);
            engineHandover (AudioEngine::Handover::toAlbumWall, tempo);
        }
    }

    void decks()
    {
        beginTest ("which deck gets the track, and which one AlbumWall takes back");
        using autodj::takeOverDeck;
        expectEquals (takeOverDeck (false, false, 1), 1, "both free: the focused one");
        expectEquals (takeOverDeck (true, false, 0), 1, "the one not playing");
        expectEquals (takeOverDeck (false, true, 1), 0);
        expectEquals (takeOverDeck (true, true, 0), -1, "both playing: none");

        using autodj::backSourceDeck;
        expectEquals (backSourceDeck (false, false, 0, 1.0f, 1.0f), -1);
        expectEquals (backSourceDeck (false, true, 0, 1.0f, 1.0f), 1, "the only one playing");
        expectEquals (backSourceDeck (true, true, 1, 1.0f, 0.2f), 1, "both: the sync master");
        expectEquals (backSourceDeck (true, true, -1, 0.3f, 0.9f), 1, "no master: the one heard louder");
    }

    void follower()
    {
        beginTest ("the follower suits what is heard: tempo, key and family of styles");
        autodj::TrackPool pool { candidate ("far", 128, "8A", "Techno"),
                                 candidate ("close-clash", 101, "3B", "Deep House"),
                                 candidate ("close-fits", 101, "8A", "Deep House"),
                                 candidate ("close-other-style", 100, "8A", "Reggaeton"),
                                 candidate ("played", 100, "8A", "Deep House") };

        autodj::Heard heard;
        heard.bpm = 100.0;
        heard.key = MusicalKey::parse ("8A");
        heard.styles = autodj::stylesOfGenre ("Tech House");
        const autodj::TargetPoint curve { 124.0, 120.0, 128.0 };

        auto best = autodj::chooseFollower (pool, heard, curve, { "played" });
        expect (best != nullptr && best->id == "close-fits", best != nullptr ? best->id : juce::String ("none"));

        // Half or double time counts as close.
        heard.bpm = 64.0;
        heard.styles = autodj::stylesOfGenre ("Techno");
        best = autodj::chooseFollower (pool, heard, curve, {});
        expect (best != nullptr && best->id == "far", "128 over a 64 BPM track");

        // Nothing heard: the curve decides.
        best = autodj::chooseFollower (pool, autodj::Heard {}, curve, {});
        expect (best != nullptr && best->id == "far");

        expect (autodj::chooseFollower (pool, heard, curve, { "far", "close-clash", "close-fits", "close-other-style", "played" }) == nullptr);
        expectEquals (autodj::styleDistance (autodj::stylesOfGenre ("Deep House"), autodj::stylesOfGenre ("Tech House")), 0.0);
    }

    void resume()
    {
        beginTest ("back to AlbumWall: the deck's track joins the plan on the session's clock, a suitable track follows");
        autodj::TrackPool pool;
        for (int i = 0; i < 30; ++i)
            pool.push_back (candidate ("t" + juce::String (i), 120.0 + (i % 9), "8A", "Tech House", 240.0 + 10 * (i % 5)));
        pool.push_back (candidate ("slow", 98.0, "8A", "Deep House"));

        autodj::SessionSpec spec;
        spec.shape = autodj::CurveShape::flat;
        spec.durationSec = 3600.0;
        spec.bpmRange = autodj::BpmBand { 118, 130 };
        spec.crossfadeSec = 8.0;
        spec.seed = 5;

        autodj::AutoDjSession session;
        session.start (spec, pool);
        expectGreaterThan ((int) session.getPlan().entries.size(), 5);
        const auto played0 = session.getPlan().entries[0].track->id;
        const auto played1 = session.getPlan().entries[1].track->id;

        // Mixed by hand from entry 1 on; 20 minutes into the session a deck plays a 100 BPM
        // track 90 s in; "t3" was played by hand too.
        auto deckTrack = candidate ("local:/music/deck.mp3", 100.0, "8A", "Deep House", 360.0);
        autodj::Heard heard;
        heard.bpm = 100.0;
        heard.key = MusicalKey::parse ("8A");
        heard.styles = deckTrack->styles;

        const auto index = session.resume (deckTrack, 90.0, 1200.0, heard, 1, { "t3" });
        expectEquals (index, 2);

        const auto& plan = session.getPlan();
        expectEquals (plan.entries[0].track->id, played0, "what played stays");
        expectEquals (plan.entries[1].track->id, played1);
        const auto& back = plan.entries[2];
        expectEquals (back.track->id, deckTrack->id);
        expect (back.resumed);
        expectWithinAbsoluteError (back.startSec, 1110.0, 1e-6);
        expectGreaterThan ((int) plan.entries.size(), 4, "the rest is planned again");
        expectEquals (plan.entries[3].track->id, juce::String ("slow"), "the follower suits the deck's track");
        expect (! plan.entries[3].pinned, "and is not a pin of the user's");

        for (const auto& e : plan.entries)
            expect (e.track->id != "t3", "tracks played by hand do not come back");

        expect (session.getPlayedByHand().contains ("t3"));
        expect (session.getPlayedByHand().contains (deckTrack->id));

        // The player's clock: the resumed entry starts where the session's clock says.
        const auto timeline = autodj::playbackTimeline (plan);
        expectWithinAbsoluteError (timeline[2].startSec, 1110.0, 1e-6);
        expectEquals (timeline[2].fadeInSec, 0.0);
        expectWithinAbsoluteError (timeline[3].startSec, 1110.0 + 360.0 - timeline[2].fadeOutSec, 1e-6);

        // Later edits keep them out too.
        session.restoreRemoved (2);
        for (const auto& e : session.getPlan().entries)
            expect (e.track->id != "t3");

        beginTest ("back to AlbumWall far from the curve: the plan walks back to it in DJ steps");
        {
            autodj::TrackPool more = pool;
            for (int i = 0; i < 4; ++i)
                for (const auto bpm : { 103.0, 108.0, 113.0 })
                    more.push_back (candidate ("step" + juce::String (bpm) + "-" + juce::String (i), bpm, "8A", "Tech House", 240.0));

            auto open = spec;
            open.bpmRange.reset();
            open.styles = { "tech house" };
            autodj::AutoDjSession walk;
            walk.start (open, more);
            const auto at = walk.resume (deckTrack, 60.0, 600.0, heard, 0);
            const auto& entries = walk.getPlan().entries;
            expectGreaterThan ((int) entries.size(), at + 5);

            juce::String path;
            auto reached = false;
            for (auto i = (size_t) at; i < entries.size(); ++i)
            {
                path << juce::String (entries[i].effectiveBpm, 0) << " ";
                if (i > (size_t) at && ! reached)
                {
                    const auto step = std::abs (entries[i].effectiveBpm - entries[i - 1].effectiveBpm) / entries[i - 1].effectiveBpm * 100.0;
                    expectLessOrEqual (step, 8.0, "steps of a pitch fader on the way back");
                }
                reached = reached || entries[i].effectiveBpm >= 118.0;
            }
            logMessage ("tempos after coming back: " + path);
            expect (reached, "it gets back to the curve");
        }
    }

    /** The controller: AlbumWall plays, Take Over gives the track to deck A, the DJ plays a
        while, and Back to AlbumWall takes it back, with the sound never stopping. */
    void wholeRound()
    {
        beginTest ("Take Over and Back to AlbumWall on a running session");

        const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("fluidodj-handoff");
        dir.deleteRecursively();
        dir.createDirectory();

        autodj::TrackPool pool;
        const double bpms[] { 126, 125, 127, 126, 125, 127 };
        for (int i = 0; i < 6; ++i)
        {
            const auto file = writeKickWav (dir.getChildFile ("kick" + juce::String (i) + ".wav"), bpms[i], 70);
            auto t = std::make_shared<autodj::CandidateTrack>();
            t->id = "local:" + file.getFullPathName();
            t->provider = "library";
            t->location = file.getFullPathName();
            t->title = "Kick " + juce::String (i);
            t->artists = { "Artista " + juce::String (i) };
            t->durationSec = 70;
            autodj::BpmInfo bpm;
            bpm.bpm = bpms[i];
            bpm.confidence = 0.85;
            t->bpm = bpm;
            pool.push_back (t);
        }

        Settings settings;
        AudioEngine engine (settings);
        FakeDevice device;
        engine.setRouting (0, AudioEngine::noOutput);
        engine.audioDeviceAboutToStart (&device);
        engine.getMaster().masterVolume = 1.0f;
        Database database (dir.getChildFile ("library.db").getFullPathName());
        Library library (database);
        AlbumWallController controller (engine, library);
        controller.focusedDeck = [] { return 0; };

        auto spec = AlbumWallController::fixedSpec (pool);
        spec.bpmRange = autodj::BpmBand { 120, 132 };
        expect (controller.startSession (spec, pool), controller.getLastError());

        const auto pump = [] (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); };
        auto silentBlocks = 0;
        std::vector<double> levels; // per 0.1 s
        const auto play = [&] (double seconds, std::function<bool()> until = nullptr)
        {
            juce::AudioBuffer<float> out (2, block);
            for (int tick = 0; tick < (int) (seconds * 10); ++tick)
            {
                double sum = 0.0;
                for (int b = 0; b < (int) (0.1 * rate / block); ++b)
                {
                    out.clear();
                    engine.audioDeviceIOCallbackWithContext (nullptr, 0, out.getArrayOfWritePointers(), 2, block, {});
                    const auto rms = out.getRMSLevel (0, 0, block);
                    sum += rms * rms;
                    if (rms < 1e-3f)
                        ++silentBlocks;
                }
                levels.push_back (std::sqrt (sum / (int) (0.1 * rate / block)));
                controller.tick();
                pump (1);
                if (until != nullptr && until())
                    return;
            }
        };

        // Started and analysed, then wait for a moment without a transition.
        for (int i = 0; i < 100 && ! engine.getAlbumWall().getDeck (0).isPlaying(); ++i)
            pump (50);
        pump (4000);
        play (3.0);
        play (60.0, [&] { return controller.canTakeOver(); });
        expect (controller.canTakeOver(), "Take Over is possible while a track plays alone");
        expectEquals (controller.takeOverTarget(), 0);
        expect (! controller.canGoBack(), "no going back while AlbumWall plays");

        silentBlocks = 0;
        levels.clear();
        play (1.0);
        const auto before = levels;
        const auto playingTrack = engine.getAlbumWall().getDeck (0).isPlaying() ? engine.getAlbumWall().getDeck (0).getTrack()
                                                                                 : engine.getAlbumWall().getDeck (1).getTrack();
        const auto keep = controller.getState().index;

        // AlbumWall's channel in FX 2: after Take Over the deck is, and AlbumWall isn't.
        engine.setFxAssigned (AudioEngine::fxAlbumWall, 1, true);

        levels.clear();
        expect (controller.takeOver());
        expect (controller.isTakenOver());
        play (3.0);
        expect (! controller.isHandingOver());
        expect (engine.getDeck (0).isPlaying(), "deck A plays the track");
        expect (engine.getDeck (0).getTrack() == playingTrack, "the very same track");
        expect (! controller.isPlaying(), "AlbumWall stopped");
        expect (! engine.getAlbumWall().getDeck (0).isPlaying() && ! engine.getAlbumWall().getDeck (1).isPlaying());
        expectEquals (controller.keepIndex(), keep, "the plan stays");
        expect (engine.isFxAssigned (0, 1) && ! engine.isFxAssigned (0, 0), "the deck took AlbumWall's FX units");
        expect (! engine.isFxAssigned (AudioEngine::fxAlbumWall, 1), "AlbumWall left them");
        expectEquals (silentBlocks, 0);

        const auto average = [] (const std::vector<double>& l, size_t from, size_t to)
        {
            double sum = 0.0;
            for (auto i = from; i < to; ++i)
                sum += l[i] * l[i];
            return std::sqrt (sum / (double) (to - from));
        };
        const auto change = db (average (levels, 0, levels.size()) / average (before, 0, before.size()));
        logMessage ("level after Take Over: " + juce::String (change, 2) + " dB");
        expectLessThan (std::abs (change), 1.5);

        // The DJ mixes by hand a while: the deck plays on.
        play (2.0);
        expect (controller.canGoBack());
        expect (! controller.canTakeOver());

        const auto beforeBack = levels;
        levels.clear();
        expect (controller.backToAlbumWall());
        play (3.0);
        expect (! controller.isTakenOver());
        expect (! controller.isHandingOver());
        expect (controller.isPlaying(), "AlbumWall plays again");
        expect (! engine.getDeck (0).hasTrack(), "the deck is free again");
        expect (engine.isFxAssigned (AudioEngine::fxAlbumWall, 1), "AlbumWall took the deck's FX unit back");
        expect (! engine.isFxAssigned (0, 1), "the deck left it");
        expectEquals (silentBlocks, 0);

        const auto& plan = controller.getSession().getPlan();
        const auto& state = controller.getState();
        expectEquals (state.index, keep + 1);
        expect (plan.entries[(size_t) state.index].resumed);
        expectEquals (plan.entries[(size_t) state.index].track->id, "local:" + playingTrack->file.getFullPathName());
        expectGreaterThan ((int) plan.entries.size(), state.index + 1, "something follows");

        const auto backChange = db (average (levels, 0, levels.size()) / average (beforeBack, beforeBack.size() - 10, beforeBack.size()));
        logMessage ("level after Back to AlbumWall: " + juce::String (backChange, 2) + " dB");
        expectLessThan (std::abs (backChange), 1.5);

        controller.stop();
        dir.deleteRecursively();
    }

    /** Two engines play the same; one hands the track over, the other does not. The
        handover cannot be heard when the two outputs match. */
    void engineHandover (AudioEngine::Handover direction, double tempo)
    {
        const auto toDeck = direction == AudioEngine::Handover::toDeck;
        beginTest (juce::String (toDeck ? "a track moves from AlbumWall to a deck without being heard"
                                        : "a track moves from a deck to AlbumWall without being heard")
                   + (juce::exactlyEqual (tempo, 0.0) ? ", at its own speed" : ", time-stretched"));

        const auto track = musicTrack (12.0);
        Settings settings;
        FakeDevice device;
        std::array<std::unique_ptr<AudioEngine>, 2> engines;

        for (auto& engine : engines)
        {
            engine = std::make_unique<AudioEngine> (settings);
            engine->setRouting (0, AudioEngine::noOutput);
            engine->audioDeviceAboutToStart (&device);
            engine->getMaster().crossfader = -1.0f;   // deck A full, as AlbumWall's channel
            engine->getMaster().masterVolume = 1.0f;
            engine->getAlbumWall().setNormalize (false);

            auto& voice = engine->getAlbumWall().getDeck (0);
            auto& deck = engine->getDeck (0);
            voice.setTrack (track);
            voice.setSyncTempo (tempo);
            deck.setTrack (track);
            deck.setTempo (tempo);

            if (toDeck)
            {
                voice.setPlaying (true);
            }
            else
            {
                engine->getAlbumWall().setHandoverGain (0, 0.0);
                deck.setPlaying (true);
            }
        }

        const auto render = [&engines] (int which, double seconds)
        {
            std::vector<float> samples;
            juce::AudioBuffer<float> out (2, block);
            for (int done = 0; done < (int) (seconds * rate); done += block)
            {
                out.clear();
                engines[(size_t) which]->audioDeviceIOCallbackWithContext (nullptr, 0, out.getArrayOfWritePointers(), 2, block, {});
                samples.insert (samples.end(), out.getReadPointer (0), out.getReadPointer (0) + block);
            }
            return samples;
        };

        for (int e = 0; e < 2; ++e)
            render (e, 2.0);

        auto& handing = *engines[0];
        if (toDeck)
        {
            handing.setDeckHandoverGain (0, 0.0f);
        }
        else
        {
            // AlbumWall's player starts the voice anywhere, silent; the handover lines it up.
            handing.getAlbumWall().getDeck (0).setPlaying (true);
            handing.getAlbumWall().getDeck (0).seekToSeconds (5.0);
        }

        handing.startHandover (direction, 0, 0);
        const auto got = render (0, 1.0);
        const auto want = render (1, 1.0);
        expect (! handing.isHandingOver());

        // Over windows of 1024: the level, and what differs from the untouched engine.
        double worstLevel = 0.0, worstDiff = -200.0;
        for (size_t from = 0; from + 1024 <= got.size(); from += 1024)
        {
            double a = 0.0, b = 0.0, d = 0.0;
            for (auto i = from; i < from + 1024; ++i)
            {
                a += got[i] * got[i];
                b += want[i] * want[i];
                d += (got[i] - want[i]) * (got[i] - want[i]);
            }

            worstLevel = std::max (worstLevel, std::abs (db (std::sqrt (a / b))));
            worstDiff = std::max (worstDiff, db (std::sqrt (d / b)));
        }

        logMessage ("level off by up to " + juce::String (worstLevel, 2) + " dB; difference at most "
                    + juce::String (worstDiff, 1) + " dB under the music");
        if (juce::exactlyEqual (tempo, 0.0))
        {
            // The same audio: it lines up to the sample.
            expectLessThan (worstLevel, 0.5);
            expectLessThan (worstDiff, -20.0);
        }
        else
        {
            // Two time-stretchers give the same music with other phases: the level holds.
            expectLessThan (worstLevel, 2.0);
        }

        // The giving side is silent afterwards, the receiving side is the one heard.
        expectEquals ((double) handing.getDeckHandoverGain (0), toDeck ? 1.0 : 0.0);
        expect (handing.getDeck (0).isPlaying(), "the deck plays (and is muted after going back)");
    }
};

static HandoffTests handoffTests;

} // namespace bati
