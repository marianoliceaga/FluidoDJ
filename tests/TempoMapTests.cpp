#include <juce_audio_formats/juce_audio_formats.h>

#include "analysis/TrackAnalyzer.h"
#include "audio/Deck.h"
#include "audio/Sync.h"
#include "autodj/MixAnalysis.h"
#include "library/Library.h"
#include "library/TagReader.h"
#include "SyntheticMusic.h"

namespace bati
{

namespace
{
    constexpr double rate = 44100.0;
    constexpr int block = 512;

    /** 32 beats at 120 from 1 s (to 17 s), 32 at 100 (to 36.2 s), then 110. */
    TempoMap threeTempos()
    {
        return TempoMap ({ { 1.0, 120.0, 0, 0 }, { 17.0, 100.0, 0, 0 }, { 36.2, 110.0, 0, 0 } });
    }

    LoadedTrack::Ptr trackWith (const TempoMap& map, double seconds)
    {
        LoadedTrack::Ptr track = new LoadedTrack();
        track->sampleRate = rate;
        track->length = (juce::int64) (rate * seconds);
        track->audio.setSize (2, (int) track->length + LoadedTrack::padding);
        for (int i = 0; i < (int) track->length; ++i)
            for (int c = 0; c < 2; ++c)
                track->audio.setSample (c, i, 0.3f * (float) std::sin (i * 0.03));
        track->info.setGrid (map, seconds);
        return track;
    }

    void render (Deck& deck)
    {
        std::vector<float> l (block), r (block);
        deck.render (l.data(), r.data(), block);
    }
}

class TempoMapTests : public juce::UnitTest
{
public:
    TempoMapTests() : juce::UnitTest ("Variable tempo", "FluidoDJ") {}

    void runTest() override
    {
        const auto map = threeTempos();

        beginTest ("Beats and times");
        expect (map.isVariable());
        expectWithinAbsoluteError (map.beatAt (1.0), 0.0, 1e-9);
        expectWithinAbsoluteError (map.beatAt (0.0), -2.0, 1e-9, "the first tempo runs back before its marker");
        expectWithinAbsoluteError (map.beatAt (17.0), 32.0, 1e-9);
        expectWithinAbsoluteError (map.beatAt (17.6), 33.0, 1e-9);
        for (double t = -1.0; t < 60.0; t += 0.37)
            expectWithinAbsoluteError (map.timeOfBeat (map.beatAt (t)), t, 1e-9);
        expectWithinAbsoluteError (map.bpmAt (20.0), 100.0, 1e-9);
        expectWithinAbsoluteError (map.averageBpm (36.2), (64.0 + 2.0) * 60.0 / 36.2, 1e-9);
        expectWithinAbsoluteError (map.firstDownbeat(), 1.0, 1e-9);
        expectWithinAbsoluteError (map.tempoSpread (0.0, 20.0), 0.2, 1e-9);
        expectWithinAbsoluteError (map.tempoSpread (18.0, 30.0), 0.0, 1e-9);

        beginTest ("Markers are fitted to whole beats and bad ones are left out");
        {
            const TempoMap rough ({ { 0.0, 121.0, 0, 0 }, { 16.0, 100.0, 0, 0 }, { 16.1, 100.0, 0, 0 }, { 20.0, 0.0, 0, 0 } });
            expectEquals ((int) rough.getMarkers().size(), 2);
            expectWithinAbsoluteError (rough.bpmAt (5.0), 120.0, 1e-9);
            expect (! TempoMap::fixed (120.0, -1.0).isVariable() && TempoMap::fixed (120.0, -1.0).isEmpty());
        }

        beginTest ("Text and back");
        expect (TempoMap::fromString (map.toString()) == map);
        expect (TempoMap::fixed (120.0, 0.5).toString().isEmpty());
        expect (TempoMap::fromString ("nonsense;1:2").isEmpty());

        beginTest ("Editing changes only the stretch it touches");
        {
            const auto moved = map.withBeatAt (25.05);
            expectWithinAbsoluteError (moved.timeOfBeat (std::round (moved.beatAt (25.05))), 25.05, 1e-6);
            expectWithinAbsoluteError (moved.timeOfBeat (0.0), 1.0, 1e-9);

            const auto bar = map.withDownbeatAt (map.timeOfBeat (34.0));
            expectEquals (bar.beatInBar (34), 0);
            expectEquals (bar.beatInBar (4), 0, "the stretch before keeps its bars");
            expectEquals (bar.beatInBar (64), 0, "and the one after");

            const auto fixed = TempoMap::fixed (120.0, 0.0);
            const auto added = fixed.withMarkerAt (10.1);
            expectEquals ((int) added.getMarkers().size(), 2);
            expectWithinAbsoluteError (added.timeOfBeat (20.0), 10.1, 1e-9);
            expectWithinAbsoluteError (added.bpmAt (30.0), 120.0, 1e-9);
            expect (! added.withoutMarkerNear (10.0).isVariable());

            expectEquals ((int) map.withoutMarkerNear (18.0).getMarkers().size(), 2);
            expectWithinAbsoluteError (map.withoutMarkerNear (18.0).timeOfBeat (64.0), 36.2, 1e-9);
        }

        beginTest ("Double and half");
        expectWithinAbsoluteError (map.scaled (2.0).bpmAt (20.0), 200.0, 1e-9);
        expectWithinAbsoluteError (map.scaled (0.5).beatAt (17.0), 16.0, 1e-9);

        deckTests (map);
        syncTest();
        storageTests (map);
        detectionTests();
        albumWallTest (map);
    }

    void deckTests (const TempoMap& map)
    {
        beginTest ("Deck: loops, jumps and quantize follow the tempo");
        Deck deck;
        deck.prepare (rate, block);
        deck.setTrack (trackWith (map, 60.0));
        expect (deck.hasVariableTempo() && deck.hasBeatGrid());

        deck.seekToSeconds (16.0);
        render (deck);
        deck.toggleAutoLoop (true); // 4 beats: 2 at 120 and 2 at 100
        expectWithinAbsoluteError (deck.getLoopInSeconds(), 16.0, 1e-6);
        expectWithinAbsoluteError (deck.getLoopOutSeconds(), 18.2, 1e-6);
        deck.beatJump (1);
        expectWithinAbsoluteError (deck.getLoopInSeconds(), 18.2, 1e-6);
        expectWithinAbsoluteError (deck.getPositionSeconds(), 18.2, 1e-4);
        deck.toggleAutoLoop (true);
        expectWithinAbsoluteError (deck.nearestBeat (17.55), 17.6, 1e-6);
        expectWithinAbsoluteError (deck.getCurrentBpm(), 100.0, 1e-6);

        beginTest ("Deck: editing the markers");
        int saved = 0;
        deck.onGridChanged = [&] { ++saved; };
        deck.removeGridMarker(); // the one at 17 s
        expectEquals ((int) deck.getGrid().getMarkers().size(), 2);
        deck.seekToSeconds (20.0);
        deck.addGridMarker();
        expectWithinAbsoluteError (deck.nearestBeat (20.0), 20.0, 1e-6);
        deck.setBarHere();
        expectEquals (deck.getGrid().beatInBar ((juce::int64) std::llround (deck.getBeatAt (20.0))), 0);
        deck.setFixedGrid();
        expect (! deck.hasVariableTempo());
        expectWithinAbsoluteError (deck.nearestBeat (20.0), 20.0, 1e-6, "lined up where the track is");
        expect (! deck.getTrack()->info.tempoMap.isVariable());
        expectWithinAbsoluteError (deck.getTrack()->info.bpm, deck.getBpm(), 1e-9);
        expectEquals (saved, 4);
    }

    void syncTest()
    {
        // The steps of AudioEngine::updateSync, with each side varying in turn.
        for (const auto masterVaries : { true, false })
        {
            beginTest (masterVaries ? "Sync follows a master whose tempo varies" : "Sync holds a varying track on a steady master");
            const TempoMap wavy ({ { 0.3, 118.0, 0, 0 }, { 0.3 + 8 * 60.0 / 118.0, 122.0, 0, 0 },
                                   { 0.3 + 8 * 60.0 / 118.0 + 8 * 60.0 / 122.0, 104.0, 0, 0 } });
            Deck lead, follower;
            for (auto* d : { &lead, &follower })
            {
                d->prepare (rate, block);
                d->setTrack (trackWith ((d == &lead) == masterVaries ? wavy : TempoMap::fixed (115.0, 0.1), 40.0));
                d->seekToSeconds (2.0);
                d->setPlaying (true);
            }

            auto worst = 0.0;
            auto snapped = false;
            for (int b = 0; b < (int) (16.0 * rate / block); ++b)
            {
                const auto bpm = follower.getCurrentBpm();
                follower.setSyncTempo (Sync::matchingTempo (lead.getCurrentBpm(), lead.getTempo(), bpm));
                const auto error = Sync::phaseError (lead.getBeatAt (lead.getAudiblePositionSeconds()),
                                                     follower.getBeatAt (follower.getAudiblePositionSeconds()));
                if (! snapped)
                {
                    follower.requestSeekSeconds (follower.getAudiblePositionSeconds() + error * 60.0 / bpm);
                    snapped = true;
                }
                else
                {
                    follower.setSyncCorrection (Sync::correctionFactor (error, bpm));
                    if (b > 100)
                        worst = juce::jmax (worst, std::abs (error) * 60.0 / bpm);
                }
                render (lead);
                render (follower);
            }
            expectLessThan (worst, 0.015, "beats within 15 ms all along, also through the change to 104");
        }
    }

    void storageTests (const TempoMap& map)
    {
        beginTest ("Kept in the file's tags and in the library");
        const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("FluidoDJTempoMap");
        dir.deleteRecursively();
        dir.createDirectory();
        const auto file = dir.getChildFile ("live.wav");
        {
            juce::WavAudioFormat wav;
            std::unique_ptr<juce::OutputStream> stream (file.createOutputStream().release());
            std::unique_ptr<juce::AudioFormatWriter> writer (wav.createWriterFor (stream, juce::AudioFormatWriterOptions {}.withSampleRate (rate).withNumChannels (1).withBitsPerSample (16)));
            juce::AudioBuffer<float> silence (1, (int) rate);
            silence.clear();
            writer->writeFromAudioSampleBuffer (silence, 0, silence.getNumSamples());
        }

        TrackInfo grid;
        grid.setGrid (map, 60.0);
        expect (grid.getDisplayBpm().startsWith ("~"));
        expect (TagReader::writeTags (file, 108.0, {}, {}, grid.bpm, grid.firstBeat, grid.tempoMap));
        auto read = TagReader::read (file);
        expect (read.tempoMap == map, read.tempoMap.toString());
        expectWithinAbsoluteError (read.bpm, grid.bpm, 0.001);

        // A fixed grid written later (also by an older version, which leaves the markers).
        expect (TagReader::writeTags (file, 110.0, {}, {}, 110.0, 0.2));
        read = TagReader::read (file);
        expect (! read.tempoMap.isVariable() && read.hasGrid());

        const auto path = dir.getChildFile ("library.db").getFullPathName();
        {
            Database db (path);
            Library library (db);
            auto t = TagReader::read (file);
            library.importTracksNow ({ [&] { CollectionImporter::Track i; i.file = file; return i; }() });
            library.applyAnalysis (file, grid.bpm, {}, grid.firstBeat, grid.tempoMap);
        }
        Database db (path);
        Library library (db);
        const auto* known = library.findTrack (file);
        expect (known != nullptr && known->tempoMap == map);
        library.applyAnalysis (file, 110.0, {}, 0.2);
        expect (! library.findTrack (file)->tempoMap.isVariable(), "a fixed grid takes the markers away");
    }

    void detectionTests()
    {
        const auto corpus = bench::makeCorpus (108);
        const auto disco = std::find_if (corpus.begin(), corpus.end(), [] (const bench::TrackSpec& t) { return t.style == bench::Style::disco; });
        expect (disco != corpus.end());

        beginTest ("A live drummer on a steady tempo keeps a fixed grid");
        auto spec = *disco;
        spec.jitterSeconds = 0.012;
        auto audio = bench::render (spec, rate);
        expect (! TrackAnalyzer::detectGrids (audio.data(), (int) audio.size(), rate).map.isVariable());

        beginTest ("A tempo that drifts gets markers on its beats");
        std::vector<double> times { 0.0 };
        for (int b = 0; b < 200; ++b)
            times.push_back (times.back() + 60.0 / (spec.bpm * (1.0 + 0.03 * std::sin (b / 30.0))));
        spec.timeOfBeat = [&times] (double beat)
        {
            const auto k = juce::jlimit (0, (int) times.size() - 2, (int) beat);
            return times[(size_t) k] + (beat - k) * (times[(size_t) k + 1] - times[(size_t) k]);
        };
        audio = bench::render (spec, rate);
        const auto grids = TrackAnalyzer::detectGrids (audio.data(), (int) audio.size(), rate);
        expect (grids.map.isVariable());

        int close = 0;
        for (int b = 0; b < 160; ++b)
            close += std::abs (grids.map.timeOfBeat (std::round (grids.map.beatAt (times[(size_t) b]))) - times[(size_t) b]) < 0.025;
        expectGreaterThan (close, 144, "nine beats in ten within 25 ms");
    }

    void albumWallTest (const TempoMap& map)
    {
        beginTest ("AlbumWall: beats from the markers, no grid where the tempo jumps");
        std::vector<float> noise ((size_t) (100 * rate));
        juce::Random random (3);
        for (auto& x : noise) x = random.nextFloat() - 0.5f;
        const autodj::AudioView view { { noise.data() }, (int) noise.size(), rate };
        const auto prep = autodj::prepareTrack (view, 0.0, 100.0, map.averageBpm (100.0), map);
        expect (! prep.in.has_value(), "120 to 100 inside the first 40 s");
        expect (prep.out.has_value());
        if (prep.out)
        {
            expectWithinAbsoluteError (prep.out->bpm, 110.0, 1e-6);
            expectWithinAbsoluteError (prep.out->timeOf (std::round (prep.out->beatAt (80.0))),
                                       map.timeOfBeat (std::round (map.beatAt (80.0))), 1e-9);
        }

        beginTest ("AlbumWall: a beatmix lands on beats that drift");
        std::vector<TempoMap::Marker> markers;
        for (double t = 0.2, i = 0; t < 200.0; i += 1.0)
        {
            const auto bpm = 120.0 * (1.0 + 0.015 * std::sin (i * 0.8));
            markers.push_back ({ t, bpm, 0, 0 });
            t += 16 * 60.0 / bpm;
        }
        const TempoMap drifting (std::move (markers));

        autodj::TransitionContext ctx;
        ctx.out.end = 180.0;
        ctx.out.position = 60.0;
        autodj::BeatGrid out;
        out.bpm = 120.0;
        out.beatSec = drifting.timeOfBeat (std::round (drifting.beatAt (160.0)));
        out.fromSec = 130.0;
        out.toSec = 180.0;
        out.map = drifting;
        autodj::BeatGrid in;
        in.bpm = 122.0;
        in.beatSec = 0.4;
        in.toSec = 60.0;
        ctx.out.grid = out;
        ctx.in.grid = in;
        ctx.in.end = 200.0;
        ctx.match = autodj::matchBeats (out, 1.0, in);
        const auto script = autodj::buildScript (autodj::TransitionKind::phrase, ctx);
        expect (script.has_value() && script->follow.has_value());
        if (script && script->follow)
        {
            const auto onBeat = [] (double beat) { return std::abs (beat - std::round (beat)); };
            expectLessThan (onBeat (drifting.beatAt (script->beginAt)), 1e-6);
            expectLessThan (onBeat (drifting.beatAt (script->endAt)), 1e-6);
            expectLessThan (onBeat (script->follow->in.beatAt (script->inStart)), 1e-6);
            expectWithinAbsoluteError (drifting.beatAt (script->endAt) - drifting.beatAt (script->beginAt), 52.0, 1e-6);
        }
    }
};

static TempoMapTests tempoMapTests;

} // namespace bati
