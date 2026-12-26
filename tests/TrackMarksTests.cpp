#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_events/juce_events.h>

#include "analysis/PhraseAnalyzer.h"
#include "analysis/VocalDetector.h"
#include "library/Library.h"
#include "library/TagReader.h"

#include <cmath>

namespace bati
{

class TrackMarksTests : public juce::UnitTest
{
public:
    TrackMarksTests() : juce::UnitTest ("Phrases and vocals", "FluidoDJ") {}

    using Kind = PhraseKind;

    void runTest() override
    {
        testMaps();
        testStorage();
        testPhrases();
        testVocalDecision();
    }

private:
    void testMaps()
    {
        beginTest ("Phrases as text");
        const PhraseMap map ({ { 30.72, Kind::drop }, { 0.0, Kind::intro }, { 61.44, Kind::outro } });
        expectEquals (map.toString(), juce::String ("1;0.000:intro;30.720:drop;61.440:outro"));
        expect (PhraseMap::fromString (map.toString()) == map);
        expect (! PhraseMap().isKnown() && PhraseMap().toString().isEmpty());
        expect (PhraseMap (std::vector<PhraseMap::Phrase> {}).isKnown());
        expectEquals (PhraseMap (std::vector<PhraseMap::Phrase> {}).toString(), juce::String ("1"));
        expect (! PhraseMap::fromString ("7;0:intro").isKnown(), "a later format");
        expectEquals (PhraseMap::fromString ("1;x:intro;5.0:nothing;nan:drop;-3:drop;8.5:break").toString(), juce::String ("1;8.500:break"));

        beginTest ("The phrase at a time");
        expectEquals (map.indexAt (0.0), 0);
        expectEquals (map.indexAt (30.71), 0);
        expectEquals (map.indexAt (30.72), 1);
        expectEquals (map.indexAt (500.0), 2);
        expectEquals (PhraseMap ({ { 2.0, Kind::intro } }).indexAt (1.0), -1);

        beginTest ("Correcting phrases by hand");
        expect (! map.isEdited());
        const auto renamed = map.withKind (1, Kind::groove);
        expect (renamed.isEdited() && renamed.getPhrases()[1].kind == Kind::groove);
        expect (PhraseMap::fromString (renamed.toString()) == renamed, "still edited after a round trip");
        expectWithinAbsoluteError (map.withStart (1, 28.0).getPhrases()[1].start, 28.0, 1.0e-9);
        expect (map.withStart (1, 61.4) == map && map.withStart (1, 0.0) == map, "not past its neighbours");
        const auto fewer = map.without (1);
        expect (fewer.getPhrases().size() == 2 && fewer.indexAt (40.0) == 0);
        expectWithinAbsoluteError (map.without (0).getPhrases()[0].start, 0.0, 1.0e-9);
        expect (map.without (9) == map && map.withKind (-1, Kind::drop) == map);

        beginTest ("Vocals as text");
        const VocalMap vocals ({ { 40.0, 52.5 }, { 10.0, 12.0 }, { 11.0, 20.25 } });
        expectEquals (vocals.toString(), juce::String ("1;10.00-20.25;40.00-52.50"));
        expect (VocalMap::fromString (vocals.toString()) == vocals);
        expect (vocals.isVocalAt (10.0) && vocals.isVocalAt (20.0) && ! vocals.isVocalAt (20.25) && ! vocals.isVocalAt (0.0));
        expect (VocalMap::fromString ("1").isKnown() && ! VocalMap::fromString ({}).isKnown());
        expectEquals (VocalMap::fromString ("1;5-3;a-b;7-9").toString(), juce::String ("1;7.00-9.00"));

        beginTest ("An analysis never replaces phrases corrected by hand");
        TrackInfo info;
        info.takeMarks (renamed, vocals);
        info.takeMarks (map, {});
        expect (info.phrases == renamed && info.vocals == vocals);
        info.takeMarks (fewer, VocalMap (std::vector<VocalMap::Stretch> {}));
        expect (info.phrases == fewer && info.vocals.getStretches().empty());
    }

    void testStorage()
    {
        const auto dir = juce::File::createTempFile ("marks");
        dir.createDirectory();
        const auto file = dir.getChildFile ("track.wav");
        {
            juce::AudioBuffer<float> silence (1, 44100);
            silence.clear();
            juce::WavAudioFormat wav;
            std::unique_ptr<juce::OutputStream> output (file.createOutputStream().release());
            auto writer = wav.createWriterFor (output, juce::AudioFormatWriterOptions().withSampleRate (44100.0).withNumChannels (1).withBitsPerSample (16));
            expect (writer != nullptr && writer->writeFromAudioSampleBuffer (silence, 0, silence.getNumSamples()));
        }

        const PhraseMap phrases ({ { 0.0, Kind::intro }, { 0.5, Kind::drop } });
        const VocalMap vocals ({ { 0.2, 0.8 } });

        beginTest ("In the file's tags, next to the grid");
        expect (TagReader::writeTags (file, 124.0, {}, "House", 124.0, 0.25));
        expect (TagReader::writeMarks (file, phrases, {}));
        expect (TagReader::writeMarks (file, {}, vocals), "only what is known is written");
        auto info = TagReader::read (file);
        expect (info.phrases == phrases && info.vocals == vocals);
        expect (info.hasGrid() && info.genre == "House");

        beginTest ("In the library, also after reopening and scanning again");
        const auto database = dir.getChildFile ("library.db");
        const auto edited = phrases.withKind (1, Kind::groove);
        const auto scan = [] (Library& library)
        {
            const auto deadline = juce::Time::getMillisecondCounter() + 20000;
            while (library.isScanning() && juce::Time::getMillisecondCounter() < deadline)
                juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
        };
        {
            Database db (database.getFullPathName());
            Library library (db);
            library.addFolder (dir);
            scan (library);
            const auto* track = library.findTrack (file);
            expect (track != nullptr && track->phrases == phrases && track->vocals == vocals, "read from the tags");
            library.applyMarks (file, edited, {});
            library.applyMarks (file, phrases, {});
            expect (library.findTrack (file)->phrases == edited, "an analysis does not undo a correction");
        }
        {
            Database db (database.getFullPathName());
            Library library (db);
            expect (library.findTrack (file)->phrases == edited && library.findTrack (file)->vocals == vocals);

            // The file changes, and its tags still hold the phrases from before the correction.
            expect (TagReader::writeTags (file, 0.0, {}, "Techno"));
            file.setLastModificationTime (juce::Time::getCurrentTime() + juce::RelativeTime::seconds (5));
            library.rescan();
            scan (library);
            expectEquals (library.findTrack (file)->genre, juce::String ("Techno"));
            expect (library.findTrack (file)->phrases == edited && library.findTrack (file)->vocals == vocals);
        }
        dir.deleteRecursively();
    }

    //== A track with a known arrangement ===========================================
    struct Part { int bars; bool kick, bass; float chords, hats; bool rising; };

    static std::vector<float> render (const std::vector<Part>& parts, double bpm, double offset)
    {
        constexpr double rate = 44100.0;
        const auto barSamples = (int) std::lround (rate * 240.0 / bpm);
        int bars = 0;
        for (const auto& p : parts)
            bars += p.bars;
        std::vector<float> out ((size_t) (offset * rate) + (size_t) bars * (size_t) barSamples, 0.0f);
        juce::Random random (7);
        auto pos = (size_t) (offset * rate);

        for (const auto& p : parts)
            for (int bar = 0; bar < p.bars; ++bar)
                for (int i = 0; i < barSamples; ++i, ++pos)
                {
                    const auto t = i / rate, beat = std::fmod (t, 60.0 / bpm), half = std::fmod (t + 30.0 / bpm, 60.0 / bpm);
                    const auto lift = p.rising ? (float) (bar + 1) / (float) p.bars : 1.0f;
                    auto v = 0.0;
                    if (p.kick) v += 0.6 * std::exp (-beat * 14.0) * std::sin (2.0 * juce::MathConstants<double>::pi * (50.0 * beat + 4.0 * (1.0 - std::exp (-beat * 40.0))));
                    if (p.bass) v += 0.22 * std::sin (2.0 * juce::MathConstants<double>::pi * 65.4 * t);
                    for (auto hz : { 261.6, 329.6, 392.0, 1046.5 })
                        v += p.chords * lift * 0.06 * std::sin (2.0 * juce::MathConstants<double>::pi * hz * t);
                    v += p.hats * lift * 0.12 * std::exp (-half * 45.0) * (random.nextDouble() * 2.0 - 1.0);
                    out[pos] = (float) v;
                }
        return out;
    }

    void testPhrases()
    {
        beginTest ("The phrases of a dance track, on its bars");
        const std::vector<Part> parts { { 16, true,  false, 0.0f, 0.3f, false },   // intro: kick and hats
                                        { 32, true,  true,  0.7f, 0.8f, false },   // groove
                                        { 16, false, false, 0.5f, 0.0f, false },   // breakdown
                                        { 8,  false, false, 1.0f, 1.0f, true },    // build-up
                                        { 32, true,  true,  1.0f, 1.0f, false },   // drop
                                        { 16, true,  false, 0.0f, 0.3f, false } }; // outro
        const Kind kinds[] { Kind::intro, Kind::groove, Kind::breakdown, Kind::build, Kind::drop, Kind::outro };
        constexpr double bpm = 126.0, offset = 0.37;
        const auto audio = render (parts, bpm, offset);
        const auto grid = TempoMap::fixed (bpm, offset);
        const auto map = PhraseAnalyzer::analyse (audio.data(), (int) audio.size(), 44100.0, grid);

        expectEquals ((int) map.getPhrases().size(), 6, map.toString());
        auto start = offset;
        for (size_t i = 0; i < juce::jmin (map.getPhrases().size(), parts.size()); ++i)
        {
            const auto& p = map.getPhrases()[i];
            expect (p.kind == kinds[i], "phrase " + juce::String ((int) i) + ": " + map.toString());
            expectWithinAbsoluteError (p.start, i == 0 ? 0.0 : start, 0.01);
            start += parts[i].bars * 240.0 / bpm;
        }

        beginTest ("On a grid whose tempo varies");
        const auto change = offset + 48 * 240.0 / bpm;
        TempoMap varying ({ { offset, bpm, 0, 0 }, { change, bpm * 1.0001, 0, 0 } });
        expect (varying.isVariable());
        expectEquals ((int) PhraseAnalyzer::analyse (audio.data(), (int) audio.size(), 44100.0, varying).getPhrases().size(), 6);

        beginTest ("Nothing to divide");
        const auto steady = render ({ { 64, true, true, 0.7f, 0.8f, false } }, bpm, 0.0);
        const auto one = PhraseAnalyzer::analyse (steady.data(), (int) steady.size(), 44100.0, TempoMap::fixed (bpm, 0.0));
        expect (one.getPhrases().size() == 1 && one.getPhrases()[0].kind == Kind::groove, one.toString());
        const std::vector<float> silence (44100 * 60, 0.0f);
        const auto none = PhraseAnalyzer::analyse (silence.data(), (int) silence.size(), 44100.0, {});
        expect (none.isKnown() && none.isEmpty());
        expect (PhraseAnalyzer::analyse (audio.data(), 44100 * 5, 44100.0, grid).isKnown(), "too short");

        beginTest ("Interrupted");
        const std::atomic<bool> stop { true };
        expect (! PhraseAnalyzer::analyse (audio.data(), (int) audio.size(), 44100.0, grid, &stop).isKnown());
    }

    void testVocalDecision()
    {
        beginTest ("Where the voice is a fair part of the sound");
        const auto fps = VocalDetector::framesPerSecond;
        std::vector<VocalDetector::Frame> frames ((size_t) (60.0 * fps), { 0.001, 1.0 });
        const auto sing = [&] (double from, double to, double share)
        {
            for (auto i = (size_t) (from * fps); i < (size_t) (to * fps); ++i)
                frames[i].voice = share;
        };
        sing (10.0, 20.0, 0.4);
        sing (20.3, 25.0, 0.4); // a breath in between
        sing (40.0, 40.2, 0.4); // a blip
        const auto found = VocalDetector::decide (frames);
        expectEquals ((int) found.size(), 1);
        if (found.size() == 1)
        {
            expectWithinAbsoluteError (found[0].start, 10.0, 0.3);
            expectWithinAbsoluteError (found[0].end, 25.0, 0.3);
        }
        expect (VocalDetector::decide ({}).empty());
        expect (VocalDetector::decide (std::vector<VocalDetector::Frame> (5000)).empty(), "silence");
    }
};

static TrackMarksTests trackMarksTests;

} // namespace bati
