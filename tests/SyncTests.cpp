#include <juce_events/juce_events.h>

#include "audio/Deck.h"
#include "audio/Sync.h"

namespace bati
{

namespace
{
    constexpr double rate = 44100.0;
    constexpr int block = 512;

    LoadedTrack::Ptr sineTrack (double frequency, double seconds)
    {
        LoadedTrack::Ptr track = new LoadedTrack();
        track->sampleRate = rate;
        track->length = (juce::int64) (rate * seconds);
        track->audio.setSize (2, (int) track->length + LoadedTrack::padding);
        track->audio.clear();

        for (int i = 0; i < (int) track->length; ++i)
        {
            const auto v = 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * frequency * i / rate);
            track->audio.setSample (0, i, v);
            track->audio.setSample (1, i, v);
        }

        return track;
    }

    /** Plays the deck for `seconds` and returns the frequency heard in the last second
        (counted from rising zero crossings). */
    double playAndMeasure (Deck& deck, double seconds)
    {
        std::vector<float> left (block), right (block), last;
        const auto blocks = (int) (seconds * rate / block);

        for (int b = 0; b < blocks; ++b)
        {
            deck.render (left.data(), right.data(), block);
            if (b >= blocks - (int) (rate / block))
                last.insert (last.end(), left.begin(), left.end());
        }

        int crossings = 0;
        for (size_t i = 1; i < last.size(); ++i)
            if (last[i - 1] < 0.0f && last[i] >= 0.0f)
                ++crossings;

        return crossings * rate / (double) last.size();
    }
}

class KeyLockTests : public juce::UnitTest
{
public:
    KeyLockTests() : juce::UnitTest ("Key Lock", "FluidoDJ") {}

    void runTest() override
    {
        beginTest ("Transposing keys");
        expect (MusicalKey { 8, false }.transposed (1) == MusicalKey { 3, false }, "Am +1 = Bbm (3A)");
        expect (MusicalKey { 8, true }.transposed (-1) == MusicalKey { 1, true }, "C -1 = B (1B)");
        expect (MusicalKey { 8, false }.transposed (12) == MusicalKey { 8, false }, "an octave is the same key");
        expect (MusicalKey { 8, false }.transposed (7) == MusicalKey { 9, false }, "a fifth up is one step on the wheel");

        beginTest ("Key Lock keeps the pitch when the tempo changes");
        {
            Deck deck;
            deck.prepare (rate, block);
            deck.setTrack (sineTrack (440.0, 10.0));
            deck.setKeyLock (true);
            deck.setTempo (0.08);
            deck.setPlaying (true);
            const auto hz = playAndMeasure (deck, 3.0);
            expectWithinAbsoluteError (hz, 440.0, 440.0 * 0.015, "heard " + juce::String (hz, 1) + " Hz");
            expectWithinAbsoluteError (deck.getPositionSeconds(), 3.0 * 1.08, 0.05, "but plays 8 % faster");
        }

        beginTest ("Without Key Lock the tempo changes the pitch");
        {
            Deck deck;
            deck.prepare (rate, block);
            deck.setTrack (sineTrack (440.0, 10.0));
            deck.setKeyLock (false);
            deck.setTempo (0.08);
            deck.setPlaying (true);
            const auto hz = playAndMeasure (deck, 3.0);
            expectWithinAbsoluteError (hz, 440.0 * 1.08, 440.0 * 0.015, "heard " + juce::String (hz, 1) + " Hz");
        }

        beginTest ("Key Shift transposes");
        {
            Deck deck;
            deck.prepare (rate, block);
            deck.setTrack (sineTrack (440.0, 10.0));
            deck.setKeyShift (12);
            deck.setPlaying (true);
            const auto hz = playAndMeasure (deck, 3.0);
            expectWithinAbsoluteError (hz, 880.0, 880.0 * 0.015, "heard " + juce::String (hz, 1) + " Hz");
            expectWithinAbsoluteError (deck.getPositionSeconds(), 3.0, 0.05, "at normal speed");
        }

        beginTest ("Effective key follows Key Shift and, without Key Lock, the tempo");
        {
            Deck deck;
            auto track = sineTrack (440.0, 1.0);
            track->info.key = MusicalKey { 8, false };
            deck.setTrack (track);
            deck.setKeyShift (2);
            expect (deck.getEffectiveKey() == MusicalKey { 8, false }.transposed (2));
            deck.setKeyShift (0);
            deck.setKeyLock (false);
            deck.setTempoRange (0.16);
            deck.setTempo (0.06); // about one semitone
            expect (deck.getEffectiveKey() == MusicalKey { 8, false }.transposed (1));
        }
    }
};

class SyncTests : public juce::UnitTest
{
public:
    SyncTests() : juce::UnitTest ("Sync", "FluidoDJ") {}

    void runTest() override
    {
        beginTest ("Phase helpers");
        expectWithinAbsoluteError (Sync::beatPhase (0.25, 120.0, 0.0), 0.5, 1e-9);
        expectWithinAbsoluteError (Sync::phaseError (0.1, 0.9), 0.2, 1e-9, "wraps around the beat");
        expectWithinAbsoluteError (Sync::matchingTempo (128.0, 0.0, 125.0), 128.0 / 125.0 - 1.0, 1e-9);

        for (auto keyLock : { true, false })
        {
            beginTest (juce::String ("Follower locks tempo and beats to the master, Key Lock ") + (keyLock ? "on" : "off"));

            Deck lead, follower;
            lead.prepare (rate, block);
            follower.prepare (rate, block);
            lead.setTrack (sineTrack (220.0, 60.0));
            follower.setTrack (sineTrack (330.0, 60.0));
            lead.setBeatInfo (128.0, 0.05);
            follower.setBeatInfo (125.0, 0.20);
            lead.setKeyLock (keyLock);
            follower.setKeyLock (keyLock);

            follower.seekToSeconds (3.3);
            lead.setPlaying (true);
            follower.setPlaying (true);

            std::vector<float> l (block), r (block);
            double error = 1.0;
            bool snapped = false;

            // The same steps as AudioEngine::updateSync, every audio block for 8 seconds.
            for (int b = 0; b < (int) (8.0 * rate / block); ++b)
            {
                follower.setSyncTempo (Sync::matchingTempo (lead.getBpm(), lead.getTempo(), follower.getBpm()));

                error = Sync::phaseError (Sync::beatPhase (lead.getAudiblePositionSeconds(), lead.getBpm(), lead.getFirstBeat()),
                                          Sync::beatPhase (follower.getAudiblePositionSeconds(), follower.getBpm(), follower.getFirstBeat()));

                if (! snapped || std::abs (error) > Sync::snapThresholdBeats)
                {
                    follower.requestSeekSeconds (follower.getAudiblePositionSeconds() + error * 60.0 / follower.getBpm());
                    follower.setSyncCorrection (1.0);
                    snapped = true;
                }
                else
                {
                    follower.setSyncCorrection (Sync::correctionFactor (error, follower.getBpm()));
                }

                lead.render (l.data(), r.data(), block);
                follower.render (l.data(), r.data(), block);
            }

            const auto errorMs = error * 60000.0 / 128.0;
            expectLessThan (std::abs (errorMs), 2.0, "beats aligned within 2 ms (got " + juce::String (errorMs, 2) + " ms)");
            expectWithinAbsoluteError (follower.getTempo(), 128.0 / 125.0 - 1.0, 1e-9, "follower runs at 128 BPM");
        }
    }
};

/** Checks that what a deck reports as its position matches the audio it outputs:
    a click track is played for a long time and the clicks heard are compared with
    the times the reported position says they should be heard. */
class AudiblePositionTests : public juce::UnitTest
{
public:
    AudiblePositionTests() : juce::UnitTest ("Audible position", "FluidoDJ") {}

    void runTest() override
    {
        for (auto keyLock : { true, false })
            for (auto tempo : { 0.0, 0.035, -0.06 })
            {
                beginTest (juce::String ("Key Lock ") + (keyLock ? "on" : "off") + ", tempo " + juce::String (tempo * 100.0, 1) + " %");

                // A click every 0.5 s of track time.
                LoadedTrack::Ptr track = new LoadedTrack();
                track->sampleRate = rate;
                track->length = (juce::int64) (rate * 200.0);
                track->audio.setSize (2, (int) track->length + LoadedTrack::padding);
                track->audio.clear();
                for (int c = 0; c * 0.5 * rate < track->length - 200; ++c)
                    for (int i = 0; i < 40; ++i)
                        for (int ch = 0; ch < 2; ++ch)
                            track->audio.setSample (ch, (int) (c * 0.5 * rate) + i, 0.9f);

                Deck deck;
                deck.prepare (rate, block);
                deck.setTrack (track);
                deck.setKeyLock (keyLock);
                deck.setTempoRange (0.08);
                deck.setTempo (tempo);
                deck.setPlaying (true);

                std::vector<float> l (block), r (block);
                double worstMs = 0.0;
                bool armed = true;

                for (int b = 0; b < (int) (150.0 * rate / block); ++b)
                {
                    const auto startPos = deck.getAudiblePositionSeconds();
                    deck.render (l.data(), r.data(), block);
                    const auto endPos = deck.getAudiblePositionSeconds();

                    // Rising edge of a click in the output: where does the reported
                    // position say we are at that sample?
                    for (int i = 0; i < block; ++i)
                    {
                        const auto loud = std::abs (l[(size_t) i]) > 0.3f;
                        if (loud && armed && b > 20)
                        {
                            const auto reported = startPos + (endPos - startPos) * i / block;
                            const auto nearestClick = std::round (reported / 0.5) * 0.5;
                            worstMs = juce::jmax (worstMs, std::abs (reported - nearestClick) * 1000.0);
                        }
                        armed = ! loud;
                    }
                }

                logMessage ("worst mismatch between reported position and audio: " + juce::String (worstMs, 2) + " ms");
                expectLessThan (worstMs, 5.0);
            }
    }
};

static AudiblePositionTests audiblePositionTests;

class NudgeWhileSyncedTests : public juce::UnitTest
{
public:
    NudgeWhileSyncedTests() : juce::UnitTest ("Nudge while synced", "FluidoDJ") {}

    void runTest() override
    {
        beginTest ("A nudge moves the beats and sync keeps the new offset");

        Deck lead, follower;
        lead.prepare (rate, block);
        follower.prepare (rate, block);
        lead.setTrack (sineTrack (220.0, 60.0));
        follower.setTrack (sineTrack (330.0, 60.0));
        lead.setBeatInfo (128.0, 0.0);
        follower.setBeatInfo (128.0, 0.0);
        lead.setPlaying (true);
        follower.setPlaying (true);
        follower.setSync (true);

        std::vector<float> l (block), r (block);

        // Same steps as AudioEngine::updateSync.
        const auto step = [&]
        {
            const auto raw = Sync::phaseError (Sync::beatPhase (lead.getAudiblePositionSeconds(), 128.0, 0.0),
                                               Sync::beatPhase (follower.getAudiblePositionSeconds(), 128.0, 0.0));
            if (follower.isBeingMovedByHand())
            {
                follower.setPhaseOffset (raw);
                follower.setSyncCorrection (1.0);
            }
            else
            {
                auto error = raw - follower.getPhaseOffset();
                error -= std::floor (error + 0.5);
                follower.setSyncCorrection (Sync::correctionFactor (error, 128.0));
            }
            lead.render (l.data(), r.data(), block);
            follower.render (l.data(), r.data(), block);
            return raw;
        };

        for (int b = 0; b < 200; ++b) step();

        follower.setNudge (0.04); // hold "nudge forward" for half a second
        for (int b = 0; b < (int) (0.5 * rate / block); ++b) step();
        follower.setNudge (0.0);

        const auto afterNudge = step();
        for (int b = 0; b < (int) (5.0 * rate / block); ++b) step();
        const auto later = step();

        expect (std::abs (afterNudge) > 0.02, "the nudge moved the beats");
        expectWithinAbsoluteError (later, afterNudge, 0.004, "the new offset is kept, not pulled back");
    }
};

static NudgeWhileSyncedTests nudgeWhileSyncedTests;
static KeyLockTests keyLockTests;
static SyncTests syncTests;

} // namespace bati
