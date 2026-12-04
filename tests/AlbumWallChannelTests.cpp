#include <juce_core/juce_core.h>

#include "audio/AlbumWallChannel.h"
#include "autodj/AlbumWallController.h"
#include "autodj/Planner.h"
#include "genre/StyleCatalog.h"
#include "app/Settings.h"
#include "library/Database.h"
#include "library/Library.h"

/** AlbumWall's mixer channel: the transitions' moves land on the audio clock and sound as
    they should, and the library becomes AlbumWall's tracks. */
namespace bati
{

namespace
{
    constexpr double rate = 44100.0;
    constexpr int block = 512;

    LoadedTrack::Ptr sineTrack (double hz, double amplitude, double seconds)
    {
        LoadedTrack::Ptr track = new LoadedTrack();
        const auto n = (int) (seconds * rate);
        track->sampleRate = rate;
        track->length = n;
        track->audio.setSize (2, n + LoadedTrack::padding);
        track->audio.clear();

        for (int i = 0; i < n; ++i)
        {
            const auto v = (float) (amplitude * std::sin (2.0 * juce::MathConstants<double>::pi * hz * i / rate));
            track->audio.setSample (0, i, v);
            track->audio.setSample (1, i, v);
        }

        return track;
    }

    /** Renders `seconds` and returns the RMS level of each block. */
    std::vector<double> renderLevels (AlbumWallChannel& channel, double seconds)
    {
        std::vector<double> levels;
        juce::AudioBuffer<float> buffer (2, block);

        for (int done = 0; done < (int) (seconds * rate); done += block)
        {
            channel.render (buffer.getWritePointer (0), buffer.getWritePointer (1), block);
            levels.push_back (buffer.getRMSLevel (0, 0, block));
        }

        return levels;
    }

    /** RMS level around `atSec` of what renderLevels returned. */
    double levelAt (const std::vector<double>& levels, double atSec)
    {
        // Over about a fifth of a second before it, so that low tones count whole periods.
        const auto last = juce::jlimit (0, (int) levels.size() - 1, (int) (atSec * rate / block));
        double sum = 0.0;
        int n = 0;
        for (auto i = std::max (0, last - 16); i <= last; ++i, ++n)
            sum += levels[(size_t) i] * levels[(size_t) i];
        return std::sqrt (sum / n);
    }

    double db (double gain) { return 20.0 * std::log10 (std::max (gain, 1e-9)); }

    void start (AlbumWallChannel& channel, int voice, LoadedTrack::Ptr track)
    {
        auto& deck = channel.getDeck (voice);
        deck.setTrack (track);
        deck.setPlaying (true);
    }
}

class AlbumWallChannelTests final : public juce::UnitTest
{
public:
    AlbumWallChannelTests() : juce::UnitTest ("AlbumWall channel", "FluidoDJ") {}

    void runTest() override
    {
        beginTest ("a scheduled ramp lands on the audio clock");
        {
            AlbumWallChannel channel;
            channel.prepare (rate, block);
            channel.setNormalize (false);
            start (channel, 0, sineTrack (440, 0.25, 10));
            channel.ramp (0, 0.0, 0.5, 1.0, autodj::GainCurve::linear);
            const auto levels = renderLevels (channel, 3);
            expectGreaterThan (levelAt (levels, 0.8), 0.15);
            expectLessThan (levelAt (levels, 1.25), levelAt (levels, 0.8) * 0.75);
            expectLessThan (levelAt (levels, 2.0), 0.001);
        }

        beginTest ("an equal-power fade out reaches silence and a fade in comes back");
        {
            AlbumWallChannel channel;
            channel.prepare (rate, block);
            channel.setNormalize (false);
            start (channel, 0, sineTrack (440, 0.25, 10));
            renderLevels (channel, 0.5);
            channel.fade (0, false, 1.0);
            auto levels = renderLevels (channel, 1.5);
            expectLessThan (levelAt (levels, 1.3), 0.001);
            // Halfway through an equal-power fade the level is down about 3 dB.
            expectWithinAbsoluteError (db (levelAt (levels, 0.6) / 0.1768), -3.0, 1.0);
            channel.fade (0, true, 0.5);
            levels = renderLevels (channel, 1.0);
            expectGreaterThan (levelAt (levels, 0.9), 0.15);
        }

        beginTest ("the low cut takes the bass out and leaves the highs");
        {
            for (const auto hz : { 60.0, 3000.0 })
            {
                AlbumWallChannel channel;
                channel.prepare (rate, block);
                channel.setNormalize (false);
                start (channel, 0, sineTrack (hz, 0.25, 10));
                const auto before = levelAt (renderLevels (channel, 0.5), 0.45);
                channel.setLowCut (0, true, 0.0);
                const auto after = levelAt (renderLevels (channel, 0.5), 0.45);
                if (hz < 100.0)
                    expectLessThan (db (after / before), -20.0);
                else
                    expectGreaterThan (db (after / before), -1.0);
                channel.setLowCut (0, false, 0.0);
                const auto back = levelAt (renderLevels (channel, 0.5), 0.45);
                expectWithinAbsoluteError (db (back / before), 0.0, 0.5);
            }
        }

        beginTest ("the build-up's high-pass sweeps the bass away and opens again");
        {
            AlbumWallChannel channel;
            channel.prepare (rate, block);
            channel.setNormalize (false);
            start (channel, 0, sineTrack (100, 0.25, 10));
            const auto before = levelAt (renderLevels (channel, 0.5), 0.45);
            channel.sweepHighPass (0, 1200, 1.0, 0.0);
            const auto swept = levelAt (renderLevels (channel, 1.5), 1.4);
            expectLessThan (db (swept / before), -30.0);
            channel.sweepHighPass (0, autodj::filterOpenHz, 0, 0);
            const auto open = levelAt (renderLevels (channel, 0.5), 0.45);
            expectWithinAbsoluteError (db (open / before), 0.0, 0.5);
        }

        beginTest ("the levelling trim moves to its gain");
        {
            AlbumWallChannel channel;
            channel.prepare (rate, block);
            channel.setNormalize (false);
            start (channel, 0, sineTrack (440, 0.25, 10));
            const auto before = levelAt (renderLevels (channel, 0.5), 0.45);
            channel.setLevel (0, 0.5, 0.0);
            const auto after = levelAt (renderLevels (channel, 0.5), 0.45);
            expectWithinAbsoluteError (db (after / before), -6.02, 0.2);
        }

        beginTest ("the riser swells, then stops dead at its end");
        {
            AlbumWallChannel channel;
            channel.prepare (rate, block);
            channel.setNormalize (false);
            channel.riser (2.0, 0.5);
            const auto levels = renderLevels (channel, 3.0);
            expectLessThan (levelAt (levels, 0.3), 1e-6);
            expectGreaterThan (levelAt (levels, 2.4), levelAt (levels, 1.0) * 4.0);
            expectLessThan (levelAt (levels, 2.7), 1e-6);
        }

        beginTest ("a cancelled riser goes quiet at once");
        {
            AlbumWallChannel channel;
            channel.prepare (rate, block);
            channel.setNormalize (false);
            channel.riser (4.0, 0.0);
            renderLevels (channel, 3.0);
            channel.cancelRiser();
            const auto levels = renderLevels (channel, 0.5);
            expectLessThan (levelAt (levels, 0.45), 1e-6);
        }

        beginTest ("Normalizar holds a loud track under -3 dBFS, and only when on");
        {
            for (const auto on : { true, false })
            {
                AlbumWallChannel channel;
                channel.prepare (rate, block);
                channel.setNormalize (on);
                start (channel, 0, sineTrack (440, 0.7, 4));
                start (channel, 1, sineTrack (440, 0.7, 4));
                juce::AudioBuffer<float> buffer (2, block);
                float peak = 0.0f;
                for (int done = 0; done < (int) (2 * rate); done += block)
                {
                    channel.render (buffer.getWritePointer (0), buffer.getWritePointer (1), block);
                    if (done > (int) rate)
                        peak = std::max (peak, buffer.getMagnitude (0, block));
                }
                if (on)
                    expectLessOrEqual ((double) peak, std::pow (10.0, -3.0 / 20.0) + 1e-4);
                else
                    expectGreaterThan ((double) peak, 1.2); // both voices, in phase
            }
        }

        beginTest ("the library becomes AlbumWall's tracks");
        {
            std::vector<TrackInfo> library;
            const auto add = [&library] (const juce::String& trackName, double bpm, const juce::String& genre, double seconds = 300)
            {
                TrackInfo info;
                info.file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile (trackName + ".mp3");
                info.title = trackName;
                info.artist = "Artista " + trackName;
                info.bpm = bpm;
                info.genre = genre;
                info.duration = seconds;
                library.push_back (info);
            };
            add ("uno", 124, "Tech House");
            add ("dos", 0, "House");          // no BPM: left out
            add ("tres", 128, "");
            add ("cuatro", 126, "House", 20); // too short: left out
            const auto pool = AlbumWallController::poolFrom (library);
            expectEquals ((int) pool.size(), 2);
            expect (pool[0]->id.startsWith ("local:"));
            expect (pool[0]->styles.contains (styles::normalise ("Tech House")));
            expect (pool[0]->styles.contains (styles::normalise ("House")));
            expect (pool[1]->styles.isEmpty());
            expectEquals (pool[0]->artists[0], juce::String ("Artista uno"));
            expect (juce::exactlyEqual (pool[1]->bpm->bpm, 128.0));
        }

        beginTest ("the fixed session plays the middle of the library's tempos, endlessly");
        {
            autodj::TrackPool pool;
            juce::Random random (5);
            for (int i = 0; i < 120; ++i)
            {
                auto t = std::make_shared<autodj::CandidateTrack>();
                t->id = "local:" + juce::String (i);
                t->title = "Tema " + juce::String (i);
                t->artists = { "Artista " + juce::String (i % 30) };
                t->durationSec = 240 + random.nextInt (180);
                autodj::BpmInfo bpm;
                bpm.bpm = 100 + random.nextInt (40);
                bpm.confidence = 0.85;
                t->bpm = bpm;
                pool.push_back (t);
            }
            const auto spec = AlbumWallController::fixedSpec (pool);
            expect (spec.infinite);
            expect (spec.bpmRange.has_value());
            expect (spec.bpmRange->min > 100 && spec.bpmRange->max < 140);
            expectEquals (spec.crossfadeSec, 8.0);
            expect (autodj::validateSpec (spec).errors.empty());
            const auto plan = autodj::planMix (spec, pool);
            expect (plan.infinite);
            expectGreaterThan ((int) plan.entries.size(), 8);
        }
    }
};

static AlbumWallChannelTests albumWallChannelTests;

} // namespace bati

//==============================================================================
namespace bati
{

namespace
{
    /** A stereo WAV of kicks on every beat over a quiet pad, `seconds` long. */
    juce::File writeKickWav (const juce::File& file, double bpm, double seconds)
    {
        const auto n = (int) (seconds * rate);
        juce::AudioBuffer<float> audio (2, n);
        audio.clear();
        const auto kickLength = (int) (0.15 * rate);

        for (auto at = 0.1; at < seconds; at += 60.0 / bpm)
        {
            double phase = 0.0;
            for (int i = 0; i < kickLength; ++i)
            {
                const auto j = (int) (at * rate) + i;
                if (j >= n)
                    break;
                const auto t = i / rate;
                phase += 2.0 * juce::MathConstants<double>::pi * (50.0 + 70.0 * std::exp (-t * 30.0)) / rate;
                const auto v = (float) (0.7 * std::sin (phase) * std::exp (-t * 15.0));
                audio.addSample (0, j, v);
                audio.addSample (1, j, v);
            }
        }

        for (int i = 0; i < n; ++i)
        {
            const auto pad = (float) (0.05 * std::sin (2.0 * juce::MathConstants<double>::pi * 220.0 * i / rate));
            audio.addSample (0, i, pad);
            audio.addSample (1, i, pad);
        }

        file.deleteFile();
        std::unique_ptr<juce::OutputStream> stream (new juce::FileOutputStream (file));
        juce::WavAudioFormat wav;
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (rate)
                                                                                   .withNumChannels (2)
                                                                                   .withBitsPerSample (16));
        writer->writeFromAudioSampleBuffer (audio, 0, n);
        return file;
    }
}

class AlbumWallSessionTests final : public juce::UnitTest
{
public:
    AlbumWallSessionTests() : juce::UnitTest ("AlbumWall session", "FluidoDJ") {}

    void runTest() override
    {
        beginTest ("an endless session over real files plays, beatmixes into the next track and keeps the peaks down");

        // Not "fluidodj-albumwall": on a case-insensitive file system that is the controller's
        // downloads folder (FluidoDJ-albumwall), which it empties on start, taking the tracks with it.
        const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("fluidodj-albumwall-session");
        dir.deleteRecursively();
        dir.createDirectory();

        autodj::TrackPool pool;
        const double bpms[] { 128, 126, 127, 125 };
        for (int i = 0; i < 4; ++i)
        {
            const auto file = writeKickWav (dir.getChildFile ("kick" + juce::String (i) + ".wav"), bpms[i], 75);
            auto t = std::make_shared<autodj::CandidateTrack>();
            t->id = "local:" + file.getFullPathName();
            t->provider = "library";
            t->location = file.getFullPathName();
            t->title = "Kick " + juce::String (i);
            t->artists = { "Artista " + juce::String (i) };
            t->durationSec = 75;
            autodj::BpmInfo bpm;
            bpm.bpm = bpms[i];
            bpm.confidence = 0.85;
            t->bpm = bpm;
            pool.push_back (t);
        }

        Settings settings;
        AudioEngine engine (settings);
        const auto dbFile = dir.getChildFile ("library.db");
        Database db (dbFile.getFullPathName());
        Library library (db);
        AlbumWallController controller (engine, library);

        std::vector<autodj::PlayerState> states;
        controller.onChange = [&states] (const autodj::PlayerState& s) { states.push_back (s); };

        auto spec = AlbumWallController::fixedSpec (pool);
        spec.bpmRange = autodj::BpmBand { 120, 132 };
        expect (controller.startSession (spec, pool), controller.getLastError());

        auto& channel = engine.getAlbumWall();
        channel.prepare (rate, block);
        const auto pump = [] (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); };

        // Let the first track load and the first two get analysed.
        for (int i = 0; i < 100 && ! channel.getDeck (0).isPlaying() && ! channel.getDeck (1).isPlaying(); ++i)
            pump (50);
        pump (6000);

        juce::AudioBuffer<float> buffer (2, block);
        float peak = 0.0f;
        int silentBlocks = 0, bothPlaying = 0;
        const auto blocksPerTick = (int) (0.1 * rate / block);

        for (int tick = 0; tick < 10 * 100; ++tick)
        {
            for (int b = 0; b < blocksPerTick; ++b)
            {
                channel.render (buffer.getWritePointer (0), buffer.getWritePointer (1), block);
                peak = std::max (peak, buffer.getMagnitude (0, block));
                if (tick > 10 && buffer.getMagnitude (0, block) < 1e-4f)
                    ++silentBlocks;
            }

            if (channel.getDeck (0).isPlaying() && channel.getDeck (1).isPlaying())
                ++bothPlaying;

            controller.tick();
            pump (1);
        }

        const auto& last = controller.getState();
        logMessage ("index " + juce::String (last.index) + ", both playing " + juce::String (bothPlaying * 0.1) + " s, silent blocks "
                    + juce::String (silentBlocks) + ", peak " + juce::String (20.0 * std::log10 (peak), 2) + " dB");

        expect (last.status == autodj::PlayerState::Status::playing);
        expectGreaterOrEqual (last.index, 1);
        expectGreaterThan (bothPlaying, 50);
        expectEquals (silentBlocks, 0);
        expectLessOrEqual ((double) peak, std::pow (10.0, -3.0 / 20.0) + 1e-3);
        expect (std::any_of (states.begin(), states.end(), [] (const autodj::PlayerState& s) { return s.beatMatched; }),
                "a beatmix");
        expect (std::none_of (states.begin(), states.end(), [] (const autodj::PlayerState& s) { return s.notice.isNotEmpty(); }),
                "no notices");

        controller.stop();
        dir.deleteRecursively();

        panelActions();
    }

    /** What the AlbumWall tab does: a session from the library, then Fijar, Quitar,
        Recuperar, Otra, a BPM by hand, Play and Pause. */
    void panelActions()
    {
        beginTest ("the panel's actions on a session made from the library");

        const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("fluidodj-albumwall-panel");
        dir.deleteRecursively();
        dir.createDirectory();
        const auto music = dir.getChildFile ("music");
        music.createDirectory();

        const double bpms[] { 124, 125, 126, 127, 128, 129, 126, 127 };
        for (int i = 0; i < 8; ++i)
            writeKickWav (music.getChildFile ("kick" + juce::String (i) + ".wav"), bpms[i], 70);

        Settings settings;
        AudioEngine engine (settings);
        Database db (dir.getChildFile ("library.db").getFullPathName());
        Library library (db);
        const auto pump = [] (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); };

        library.addFolder (music);
        for (int i = 0; i < 400 && (library.isScanning() || library.getTracks().size() < 8); ++i)
            pump (25);
        expectEquals ((int) library.getTracks().size(), 8);

        for (size_t i = 0; i < library.getTracks().size(); ++i)
            library.applyAnalysis (library.getTracks()[i].file, bpms[i], MusicalKey::parse ("8A"));

        AlbumWallController controller (engine, library);
        engine.getAlbumWall().prepare (rate, block);

        autodj::SessionSpec spec;
        spec.shape = autodj::CurveShape::flat;
        spec.durationSec = 6 * 60.0;
        spec.bpmRange = autodj::BpmBand { 120, 132 };
        spec.crossfadeSec = 8;
        spec.seed = 3;

        controller.generate (spec, { true, false, false }, false);
        expect (controller.getLastError().isEmpty(), controller.getLastError());
        expect (controller.hasSession());
        expect (! controller.isRunning(), "generating does not play");
        const auto& session = controller.getSession();
        const auto count = (int) session.getPlan().entries.size();
        expectGreaterOrEqual (count, 4);

        controller.togglePin (1);
        expect (session.getPlan().entries[1].pinned, "Fijar");
        const auto pinnedId = session.getPlan().entries[1].track->id;

        controller.remove (2);
        expectEquals (session.getRemoved().size(), 1);
        expectEquals (session.getPlan().entries[1].track->id, pinnedId, "a pinned track stays");

        controller.restoreRemoved();
        expect (session.getRemoved().isEmpty(), "Recuperar");

        controller.swap (3);
        expectEquals (session.getPlan().entries[1].track->id, pinnedId);

        const auto firstId = session.getPlan().entries[0].track->id;
        controller.setOverride (firstId, 131.0, MusicalKey::parse ("9A"));
        const auto corrected = std::find_if (session.getPool().begin(), session.getPool().end(),
                                             [&] (const autodj::TrackPtr& t) { return t->id == firstId; });
        expect (corrected != session.getPool().end() && (*corrected)->bpm && juce::exactlyEqual ((*corrected)->bpm->bpm, 131.0),
                "the BPM by hand reaches the pool");
        const auto inLibrary = std::find_if (library.getTracks().begin(), library.getTracks().end(),
                                             [&] (const TrackInfo& t) { return "local:" + t.file.getFullPathName() == firstId; });
        expect (inLibrary != library.getTracks().end() && juce::exactlyEqual (inLibrary->bpm, 131.0), "and the library keeps it");

        controller.playPause();
        expect (controller.isPlaying(), "Play starts the loaded session");
        for (int i = 0; i < 20; ++i)
        {
            controller.tick();
            pump (20);
        }
        expectEquals (controller.keepIndex(), 0);
        controller.togglePin (0); // has started: ignored
        expect (! session.getPlan().entries[0].pinned);

        controller.playPause();
        expect (controller.getState().status == autodj::PlayerState::Status::paused, "Pause");
        controller.stop();

        // Play on the strip with no session: the form's last values.
        controller.setFormValues (spec, { false, false, false });
        controller.generate (spec, { false, false, false }, false);
        expect (controller.getLastError().isNotEmpty(), "no sources, no tracks");

        controller.stop();
        dir.deleteRecursively();
    }
};

static AlbumWallSessionTests albumWallSessionTests;

} // namespace bati
