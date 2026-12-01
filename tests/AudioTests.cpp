// Automated checks for the audio engine. Run: FluidoDJTests.exe (exit code 0 = all passed).

#include <juce_core/juce_core.h>
#include <juce_events/juce_events.h>

#include "audio/ChannelStrip.h"
#include "audio/Deck.h"

namespace bati
{

namespace
{
    constexpr double sampleRate = 48000.0;
    constexpr int blockSize = 512;

    /** RMS in dB of a sine through the strip, measured after the filters settle. */
    float measureSineDb (ChannelStrip& strip, float frequency)
    {
        strip.prepare (sampleRate, blockSize);

        const int settle = (int) sampleRate / 2, measure = (int) sampleRate / 2;
        std::vector<float> left (blockSize), right (blockSize);
        double sumSquares = 0.0;
        int measured = 0;
        double phase = 0.0;
        const double increment = juce::MathConstants<double>::twoPi * frequency / sampleRate;

        for (int done = 0; done < settle + measure; done += blockSize)
        {
            for (int i = 0; i < blockSize; ++i, phase += increment)
                left[(size_t) i] = right[(size_t) i] = (float) std::sin (phase);

            strip.process (left.data(), right.data(), blockSize);

            if (done >= settle)
            {
                for (auto s : left)
                    sumSquares += s * s;
                measured += blockSize;
            }
        }

        const auto rms = std::sqrt (sumSquares / measured);
        return juce::Decibels::gainToDecibels ((float) (rms * juce::MathConstants<double>::sqrt2), -200.0f);
    }

    LoadedTrack::Ptr makeTrack (double rate, int length)
    {
        LoadedTrack::Ptr track = new LoadedTrack();
        track->sampleRate = rate;
        track->length = length;
        track->audio.setSize (2, length + LoadedTrack::padding);
        track->audio.clear();

        for (int i = 0; i < length; ++i)
            track->audio.setSample (0, i, 0.5f), track->audio.setSample (1, i, 0.5f);

        return track;
    }
}

class ChannelStripTests : public juce::UnitTest
{
public:
    ChannelStripTests() : juce::UnitTest ("ChannelStrip", "FluidoDJ") {}

    void runTest() override
    {
        beginTest ("EQ at 0 dB is flat");
        for (auto frequency : { 50.0f, 200.0f, 1000.0f, 2500.0f, 8000.0f })
        {
            ChannelStrip strip;
            const auto db = measureSineDb (strip, frequency);
            expectWithinAbsoluteError (db, 0.0f, 0.5f, "at " + juce::String (frequency) + " Hz");
        }

        beginTest ("Kills remove their band");
        {
            ChannelStrip strip;
            strip.params.killLow = true;
            expectLessThan (measureSineDb (strip, 50.0f), -30.0f, "low kill at 50 Hz");
            expectWithinAbsoluteError (measureSineDb (strip, 1000.0f), 0.0f, 1.0f, "low kill leaves 1 kHz");
        }
        {
            ChannelStrip strip;
            strip.params.killMid = true;
            expectLessThan (measureSineDb (strip, 800.0f), -20.0f, "mid kill at 800 Hz");
        }
        {
            ChannelStrip strip;
            strip.params.killHigh = true;
            expectLessThan (measureSineDb (strip, 10000.0f), -30.0f, "high kill at 10 kHz");
        }

        beginTest ("EQ knob range");
        {
            ChannelStrip strip;
            strip.params.lowDb = ChannelStrip::eqMinDb;
            expectWithinAbsoluteError (measureSineDb (strip, 40.0f), ChannelStrip::eqMinDb, 2.0f);
        }
        {
            ChannelStrip strip;
            strip.params.highDb = ChannelStrip::eqMaxDb;
            expectWithinAbsoluteError (measureSineDb (strip, 12000.0f), ChannelStrip::eqMaxDb, 1.0f);
        }

        beginTest ("Gain trim");
        {
            ChannelStrip strip;
            strip.params.gainDb = 6.0f;
            expectWithinAbsoluteError (measureSineDb (strip, 1000.0f), 6.0f, 0.5f);
        }

        beginTest ("Filter");
        {
            ChannelStrip strip;
            strip.params.filter = -1.0f; // full low-pass
            expectLessThan (measureSineDb (strip, 5000.0f), -40.0f, "LP removes 5 kHz");
        }
        {
            ChannelStrip strip;
            strip.params.filter = 1.0f; // full high-pass
            expectLessThan (measureSineDb (strip, 100.0f), -40.0f, "HP removes 100 Hz");
        }
    }
};

class DeckTests : public juce::UnitTest
{
public:
    DeckTests() : juce::UnitTest ("Deck", "FluidoDJ") {}

    void runTest() override
    {
        std::vector<float> left (blockSize), right (blockSize);

        beginTest ("Silent until played");
        Deck deck;
        deck.prepare (44100.0);
        deck.setKeyLock (false); // plain resampling
        deck.setTrack (makeTrack (44100.0, 44100 * 2));
        deck.render (left.data(), right.data(), blockSize);
        expectEquals (left[100], 0.0f);

        beginTest ("Plays and advances");
        deck.setPlaying (true);
        deck.render (left.data(), right.data(), blockSize);
        expectWithinAbsoluteError (left[100], 0.5f, 0.001f);
        expectWithinAbsoluteError (deck.getPositionSeconds(), blockSize / 44100.0, 0.001);

        beginTest ("Resamples to the device rate");
        {
            Deck resampled;
            resampled.prepare (48000.0);
            resampled.setTrack (makeTrack (44100.0, 44100));
            resampled.setPlaying (true);
            for (int i = 0; i < 100; ++i)
                resampled.render (left.data(), right.data(), blockSize);
            // 100 blocks at 48 kHz = 1.0667 s of real time = same duration of 44.1 kHz audio.
            expectWithinAbsoluteError (resampled.getPositionSeconds(), 1.0, 0.001, "stopped at track end");
            expect (! resampled.isPlaying());
        }

        beginTest ("Cue: when playing, returns to cue point and stops");
        deck.setPlaying (false);
        deck.seekToSeconds (0.0);
        deck.render (left.data(), right.data(), blockSize);
        deck.cuePressed();   // paused at 0: sets cue point at 0 and previews
        expect (deck.isPlaying(), "previewing while held");
        deck.render (left.data(), right.data(), blockSize);
        deck.cueReleased();
        expect (! deck.isPlaying(), "stops on release");
        deck.render (left.data(), right.data(), blockSize);
        expectWithinAbsoluteError (deck.getPositionSeconds(), 0.0, 0.0001, "back at cue point");

        deck.seekToSeconds (1.0);
        deck.render (left.data(), right.data(), blockSize);
        deck.setPlaying (true);
        deck.render (left.data(), right.data(), blockSize);
        deck.cuePressed();   // playing: jump back to cue (0) and stop
        expect (! deck.isPlaying());
        expectWithinAbsoluteError (deck.getPositionSeconds(), 0.0, 0.0001);

        beginTest ("Scratch follows the target, backwards too");
        {
            Deck scratchDeck;
            scratchDeck.prepare (44100.0);
            scratchDeck.setKeyLock (false); // plain resampling
            scratchDeck.setTrack (makeTrack (44100.0, 44100 * 4));
            scratchDeck.render (left.data(), right.data(), blockSize);

            scratchDeck.startScratch();
            scratchDeck.setScratchTarget (1.0);
            for (int i = 0; i < 40; ++i)
                scratchDeck.render (left.data(), right.data(), blockSize);
            expectWithinAbsoluteError (scratchDeck.getPositionSeconds(), 1.0, 0.01, "forward");

            scratchDeck.setScratchTarget (0.5);
            for (int i = 0; i < 40; ++i)
                scratchDeck.render (left.data(), right.data(), blockSize);
            expectWithinAbsoluteError (scratchDeck.getPositionSeconds(), 0.5, 0.01, "backward");

            scratchDeck.endScratch();
            const auto stoppedAt = scratchDeck.getPositionSeconds();
            scratchDeck.render (left.data(), right.data(), blockSize);
            expectWithinAbsoluteError (scratchDeck.getPositionSeconds(), stoppedAt, 0.0001, "stays when released");
        }

        beginTest ("Nudge speeds up playback");
        {
            Deck nudgeDeck;
            nudgeDeck.prepare (44100.0);
            nudgeDeck.setKeyLock (false); // plain resampling
            nudgeDeck.setTrack (makeTrack (44100.0, 44100 * 4));
            nudgeDeck.setNudge (0.05);
            nudgeDeck.setPlaying (true);
            for (int i = 0; i < 10; ++i)
                nudgeDeck.render (left.data(), right.data(), blockSize);
            expectWithinAbsoluteError (nudgeDeck.getPositionSeconds(), 10 * blockSize * 1.05 / 44100.0, 0.001);
        }

        beginTest ("Waveform summary");
        {
            auto track = makeTrack (44100.0, 44100);
            track->buildWaveform();
            expectEquals (track->getNumBins(), (44100 + LoadedTrack::samplesPerBin - 1) / LoadedTrack::samplesPerBin);
            expectEquals ((int) track->peak[10], 128); // 0.5 * 255 rounded
        }

        beginTest ("Cue: paused elsewhere sets a new cue point");
        deck.seekToSeconds (1.5);
        deck.render (left.data(), right.data(), blockSize);
        deck.cuePressed();
        deck.cueReleased();
        expectWithinAbsoluteError (deck.getPositionSeconds(), 1.5, 0.0001);
    }
};

static ChannelStripTests channelStripTests;
static DeckTests deckTests;

} // namespace bati

// FluidoDJTests [name...] runs only the tests whose name contains one of the words.
int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI juceInit; // Deck uses the message thread for change messages

    // JUCE logs to the debugger by default; print to the console instead.
    struct ConsoleLogger : juce::Logger
    {
        void logMessage (const juce::String& message) override { std::cout << message << std::endl; }
    } logger;
    juce::Logger::setCurrentLogger (&logger);
    const juce::ScopeGuard resetLogger { [] { juce::Logger::setCurrentLogger (nullptr); } };

    juce::UnitTestRunner runner;
    runner.setAssertOnFailure (false);
    const juce::StringArray only (argv + 1, argc - 1);

    if (only.isEmpty())
    {
        runner.runTestsInCategory ("FluidoDJ");
    }
    else
    {
        juce::Array<juce::UnitTest*> selected;
        for (auto* test : juce::UnitTest::getTestsInCategory ("FluidoDJ"))
            for (const auto& word : only)
                if (test->getName().containsIgnoreCase (word)) { selected.add (test); break; }
        runner.runTests (selected);
    }

    int failures = 0;
    for (int i = 0; i < runner.getNumResults(); ++i)
        failures += runner.getResult (i)->failures;

    std::cout << (failures == 0 ? "ALL TESTS PASSED" : "TESTS FAILED: " + std::to_string (failures)) << std::endl;
    return failures == 0 ? 0 : 1;
}
