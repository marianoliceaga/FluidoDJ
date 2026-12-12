#include <juce_events/juce_events.h>

#include "audio/Deck.h"
#include "library/Library.h"

namespace bati
{

namespace
{
    constexpr double rate = 44100.0;
    constexpr int block = 512;

    LoadedTrack::Ptr noiseTrack (double seconds, double bpm, double firstBeat)
    {
        LoadedTrack::Ptr track = new LoadedTrack();
        track->sampleRate = rate;
        track->length = (juce::int64) (rate * seconds);
        track->audio.setSize (2, (int) track->length + LoadedTrack::padding);
        juce::Random random (3);
        for (int i = 0; i < (int) track->length; ++i)
        {
            const auto v = random.nextFloat() * 0.2f - 0.1f;
            track->audio.setSample (0, i, v);
            track->audio.setSample (1, i, v);
        }
        track->info.bpm = bpm;
        track->info.firstBeat = firstBeat;
        return track;
    }

    void play (Deck& deck, double seconds)
    {
        std::vector<float> l (block), r (block);
        for (int b = 0; b < (int) (seconds * rate / block); ++b)
            deck.render (l.data(), r.data(), block);
    }

    /** Where the position is within its beat, in seconds from the nearest beat. */
    double offsetFromBeat (const Deck& deck)
    {
        const auto now = deck.getPositionSeconds();
        return now - deck.nearestBeat (now);
    }
}

class CueLoopTests : public juce::UnitTest
{
public:
    CueLoopTests() : juce::UnitTest ("Cues and loops", "FluidoDJ") {}

    void runTest() override
    {
        for (auto keyLock : { false, true })
        {
            beginTest (juce::String ("Auto loop holds the playback, Key Lock ") + (keyLock ? "on" : "off"));

            Deck deck;
            deck.prepare (rate, block);
            deck.setTrack (noiseTrack (60.0, 120.0, 0.25));
            deck.setKeyLock (keyLock);
            deck.setPlaying (true);
            play (deck, 3.1);

            deck.toggleAutoLoop (true); // 4 beats at 120 BPM = 2 s, from the beat just played
            expect (deck.isLooping());
            expectWithinAbsoluteError (deck.getLoopInSeconds(), 2.75, 1e-6, "starts on the previous beat");
            expectWithinAbsoluteError (deck.getLoopOutSeconds(), 4.75, 1e-6);

            double lowest = 1e9, highest = -1e9;
            std::vector<float> l (block), r (block);
            for (int b = 0; b < (int) (10.0 * rate / block); ++b)
            {
                deck.render (l.data(), r.data(), block);
                if (b > (int) (2.0 * rate / block)) // after the stretcher settles
                {
                    lowest = juce::jmin (lowest, deck.getPositionSeconds());
                    highest = juce::jmax (highest, deck.getPositionSeconds());
                }
            }

            expectGreaterOrEqual (lowest, 2.75 - 0.02, "never before the loop");
            expectLessThan (highest, 4.75 + 0.02, "never after the loop");
            expectGreaterThan (highest - lowest, 1.8, "covers the whole loop");

            deck.halveLoop();
            expectWithinAbsoluteError (deck.getLoopOutSeconds(), 3.75, 1e-6, "halving keeps the start");
            play (deck, 2.0);
            expectLessThan (deck.getPositionSeconds(), 3.75 + 0.02);

            deck.toggleAutoLoop (true);
            expect (! deck.isLooping());
            play (deck, 3.0);
            expectGreaterThan (deck.getPositionSeconds(), 4.5, "plays on after the loop is released");
        }

        beginTest ("Loop size limits");
        {
            Deck deck;
            for (int i = 0; i < 20; ++i) deck.halveLoop();
            expectWithinAbsoluteError (deck.getLoopBeats(), 1.0 / 32.0, 1e-12);
            for (int i = 0; i < 20; ++i) deck.doubleLoop();
            expectWithinAbsoluteError (deck.getLoopBeats(), 32.0, 1e-12);
        }

        beginTest ("Hotcues: stored on the beat, jumps keep the phase");
        {
            Deck deck;
            deck.prepare (rate, block);
            deck.setTrack (noiseTrack (60.0, 120.0, 0.1));
            deck.setKeyLock (false);
            int saves = 0;
            deck.onHotcuesChanged = [&] { ++saves; };

            deck.seekToSeconds (5.37);
            play (deck, 0.05);
            deck.triggerHotcue (0, true);
            expectWithinAbsoluteError (deck.getHotcues()[0], 5.6, 1e-9, "snapped to the nearest beat (5.37 -> 5.6)");
            expectEquals (saves, 1);

            deck.setPlaying (true);
            deck.seekToSeconds (20.23);
            play (deck, 1.0);
            const auto before = offsetFromBeat (deck);
            const auto positionBefore = deck.getPositionSeconds();
            deck.triggerHotcue (0, true);
            const auto pending = deck.getPositionSeconds();
            std::vector<float> l (block), r (block);
            deck.render (l.data(), r.data(), block);
            logMessage ("before " + juce::String (positionBefore, 4) + " (offset " + juce::String (before, 4) + "), seek to "
                        + juce::String (pending, 4) + ", after one block " + juce::String (deck.getPositionSeconds(), 4));
            expectWithinAbsoluteError (offsetFromBeat (deck), before + block / rate, 0.001, "same place within the beat after the jump");
            expectLessThan (std::abs (deck.getPositionSeconds() - 5.6), 0.3, "near the hotcue");

            deck.deleteHotcue (0);
            expect (deck.getHotcues()[0] < 0.0);
            expectEquals (saves, 2);
        }

        beginTest ("Beatjump and manual loop");
        {
            Deck deck;
            deck.prepare (rate, block);
            deck.setTrack (noiseTrack (60.0, 128.0, 0.0));
            deck.setKeyLock (false);
            deck.seekToSeconds (10.0);
            play (deck, 0.02);
            deck.beatJump (1);
            play (deck, 0.02);
            expectWithinAbsoluteError (deck.getPositionSeconds(), 10.0 + 4 * 60.0 / 128.0, 0.001, "jumps 4 beats");
            deck.beatJump (-1);
            play (deck, 0.02);
            expectWithinAbsoluteError (deck.getPositionSeconds(), 10.0, 0.001);

            deck.setLoopIn (true);
            deck.seekToSeconds (12.0);
            play (deck, 0.02);
            deck.setLoopOut (true);
            expect (deck.isLooping());
            expectWithinAbsoluteError (deck.getLoopOutSeconds() - deck.getLoopInSeconds(), 2.0 * 128.0 / 60.0 * 60.0 / 128.0 * 2.0 / 2.0, 0.6);
        }

        beginTest ("Grid: beat here");
        {
            Deck deck;
            deck.prepare (rate, block);
            deck.setTrack (noiseTrack (30.0, 120.0, 0.0));
            bool saved = false;
            deck.onGridChanged = [&] { saved = true; };
            deck.seekToSeconds (7.13);
            play (deck, 0.02);
            deck.setBeatHere();
            expect (saved);
            expectWithinAbsoluteError (deck.nearestBeat (7.13), 7.13, 1e-6, "7.13 s is now a beat");
            expectWithinAbsoluteError (deck.getBpm(), 120.0, 1e-9, "BPM unchanged");

            // Bars (2 s at 120 BPM) started at 0, 2, 4...: the nearest one, 6, moves to 6.13.
            const auto here = deck.getPositionSeconds();
            expectWithinAbsoluteError (deck.getFirstBeat(), std::fmod (here - 7.0, 2.0), 1e-6, "beat 1 moved by less than a beat");
        }

        beginTest ("Grid: bar here");
        {
            Deck deck;
            deck.prepare (rate, block);
            deck.setTrack (noiseTrack (30.0, 120.0, 0.0));
            int saved = 0;
            deck.onGridChanged = [&] { ++saved; };
            deck.seekToSeconds (7.13);
            play (deck, 0.02);
            const auto here = deck.getPositionSeconds();
            deck.setBarHere();
            expectEquals (saved, 1);
            expectWithinAbsoluteError (deck.getFirstBeat(), std::fmod (here, 2.0), 1e-6,
                                       "the position is beat 1, kept as the first downbeat (within one bar)");
            expectWithinAbsoluteError (deck.nearestBeat (here), here, 1e-6);
        }

        beginTest ("Hotcues are kept per file in the library");
        {
            Database db (":memory:");
            Library library (db);
            const juce::File file ("C:\\music\\track.mp3");
            Deck::Hotcues cues { 1.5, -1, 33.25, -1, -1, -1, -1, 200.0 };
            library.setHotcues (file, cues);
            expect (library.getHotcues (file) == cues);
            cues[2] = -1.0;
            library.setHotcues (file, cues);
            expect (library.getHotcues (file) == cues, "deleting works");
            expect (library.getHotcues (juce::File ("C:\\music\\other.mp3"))[0] < 0.0, "other files have none");
        }
    }
};

static CueLoopTests cueLoopTests;

} // namespace bati
