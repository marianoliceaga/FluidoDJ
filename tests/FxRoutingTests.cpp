// The mixer's two shared FX units through the real AudioEngine: a channel goes through
// the units it is assigned to (FX 1, FX 2, or FX 1 then FX 2), and nothing else.

#include <juce_audio_devices/juce_audio_devices.h>

#include "app/Settings.h"
#include "audio/AudioEngine.h"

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

    /** A steady 440 Hz tone at 120 BPM, so a Gater shows as gaps in the level. */
    LoadedTrack::Ptr toneTrack (double seconds)
    {
        LoadedTrack::Ptr track = new LoadedTrack();
        track->sampleRate = rate;
        track->length = (juce::int64) (rate * seconds);
        track->audio.setSize (2, (int) track->length + LoadedTrack::padding);
        track->audio.clear();

        for (int i = 0; i < (int) track->length; ++i)
        {
            const auto v = 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * 440.0 * i / rate);
            track->audio.setSample (0, i, v);
            track->audio.setSample (1, i, v);
        }

        track->info.bpm = 120.0;
        track->info.firstBeat = 0.0;
        track->buildWaveform();
        return track;
    }
}

class FxRoutingTests : public juce::UnitTest
{
public:
    FxRoutingTests() : juce::UnitTest ("Shared FX units", "FluidoDJ") {}

    void runTest() override
    {
        Settings settings;
        AudioEngine engine (settings);
        FakeDevice device;
        engine.setRouting (0, AudioEngine::noOutput);
        engine.audioDeviceAboutToStart (&device);
        engine.getMaster().masterVolume = 1.0f;
        engine.getChannel (1).volume = 0.0f;

        auto& deck = engine.getDeck (0);
        deck.setTrack (toneTrack (60.0));
        deck.setPlaying (true);

        auto& fx1 = engine.getFxUnit (0);
        auto& fx2 = engine.getFxUnit (1);

        const auto gater = [] (DeckFx::Params& p, bool on)
        {
            p.type = DeckFx::gater;
            p.amount = 0.67f; // 1/4 beat
            p.dryWet = 1.0f;
            p.on = on;
        };

        // Lowest and highest level over 10 ms windows for a second of audio.
        const auto levels = [&]
        {
            juce::AudioBuffer<float> out (2, block);
            std::vector<float> audio;
            for (int b = 0; b < (int) (rate / block); ++b)
            {
                out.clear();
                engine.audioDeviceIOCallbackWithContext (nullptr, 0, out.getArrayOfWritePointers(), 2, block, {});
                audio.insert (audio.end(), out.getReadPointer (0), out.getReadPointer (0) + block);
            }

            float low = 1e9f, high = 0.0f;
            const auto window = (size_t) (0.01 * rate);
            for (size_t start = window * 5; start + window < audio.size(); start += window)
            {
                float sum = 0.0f;
                for (size_t i = start; i < start + window; ++i)
                    sum += audio[i] * audio[i];
                const auto rms = std::sqrt (sum / (float) window);
                low = juce::jmin (low, rms);
                high = juce::jmax (high, rms);
            }
            return std::pair { low, high };
        };

        const auto gated = [&]
        {
            levels(); // let the switch settle
            const auto [low, high] = levels();
            return high > 0.1f && low < high * 0.1f;
        };

        beginTest ("Deck A starts in FX 1 and deck B in FX 2; AlbumWall in neither");
        {
            expect (engine.isFxAssigned (AudioEngine::fxDeckA, 0) && ! engine.isFxAssigned (AudioEngine::fxDeckA, 1));
            expect (engine.isFxAssigned (AudioEngine::fxDeckB, 1) && ! engine.isFxAssigned (AudioEngine::fxDeckB, 0));
            expect (! engine.isFxAssigned (AudioEngine::fxAlbumWall, 0) && ! engine.isFxAssigned (AudioEngine::fxAlbumWall, 1));
        }

        beginTest ("A channel goes through the unit it is assigned to, and only that one");
        {
            gater (fx1, true);
            expect (gated(), "deck A in FX 1: gated");

            engine.setFxAssigned (AudioEngine::fxDeckA, 0, false);
            expect (! gated(), "out of FX 1: dry");

            engine.setFxAssigned (AudioEngine::fxDeckA, 1, true);
            expect (! gated(), "in FX 2 (off), FX 1 on: dry");

            gater (fx2, true);
            expect (gated(), "in FX 2 (on): gated");
        }

        beginTest ("A channel in both units goes through FX 1, then FX 2");
        {
            engine.setFxAssigned (AudioEngine::fxDeckA, 0, true);
            gater (fx1, true);
            gater (fx2, false);
            expect (gated(), "FX 1 acts");

            gater (fx1, false);
            gater (fx2, true);
            expect (gated(), "FX 2 acts");

            gater (fx2, false);
            expect (! gated(), "both off: dry");
        }

        beginTest ("The unit follows the tempo of the channel that plays in it");
        {
            levels();
            expectEquals (engine.getFxTempoChannel (0), (int) AudioEngine::fxDeckA);
        }

        beginTest ("An echo keeps ringing after the channel leaves the unit");
        {
            for (auto c : { AudioEngine::fxDeckA, AudioEngine::fxDeckB })
                for (int u = 0; u < AudioEngine::numFxUnits; ++u)
                    engine.setFxAssigned (c, u, false);
            engine.setFxAssigned (AudioEngine::fxDeckA, 0, true);

            fx1.type = DeckFx::echo;
            fx1.amount = 0.6f;
            fx1.dryWet = 1.0f;
            fx1.on = true;
            levels();

            engine.setFxAssigned (AudioEngine::fxDeckA, 0, false);
            deck.setPlaying (false);
            const auto [low, high] = levels();
            juce::ignoreUnused (low);
            expectGreaterThan (high, 0.01f, "the tail is still heard");
        }

        // finishFx() is what the main window calls 30 times a second.
        const auto play = [&] (double seconds)
        {
            float last = 0.0f;
            juce::AudioBuffer<float> out (2, block);
            for (int b = 0; b < (int) (seconds * rate / block); ++b)
            {
                out.clear();
                engine.audioDeviceIOCallbackWithContext (nullptr, 0, out.getArrayOfWritePointers(), 2, block, {});
                last = out.getMagnitude (0, block);
                if (b % 3 == 0)
                    engine.finishFx();
            }
            return last;
        };

        beginTest ("Choosing a transition effect switches the unit off");
        {
            fx1.on = true;
            engine.setFxType (0, DeckFx::brake);
            expect (! fx1.on.load());
            expectEquals (fx1.type.load(), (int) DeckFx::brake);
            fx1.on = true;
            engine.setFxType (0, DeckFx::gater);
            expect (fx1.on.load(), "the others keep it as it was");
            fx1.on = false;
        }

        int albumWallPauses = 0;
        engine.onPauseAlbumWall = [&] { ++albumWallPauses; };

        beginTest ("When the Brake ends, the deck in the unit is paused and the unit goes off");
        {
            engine.setFxAssigned (AudioEngine::fxDeckA, 0, true);
            deck.setPlaying (true);
            auto& other = engine.getDeck (1);
            other.setTrack (toneTrack (60.0));
            other.setPlaying (true);

            engine.setFxType (0, DeckFx::brake);
            fx1.amount = 0.0f; // 1/2 beat
            play (0.5);
            fx1.on = true;
            play (0.15);
            expect (deck.isPlaying(), "not before the end");
            play (0.5);
            expect (! deck.isPlaying(), "paused");
            expect (! fx1.on.load(), "unit off");
            expect (other.isPlaying(), "a deck outside the unit plays on");
            expectEquals (albumWallPauses, 0);

            deck.setPlaying (true);
            expectGreaterThan (play (0.5), 0.1f, "Play brings it back");
            other.setPlaying (false);
        }

        beginTest ("AlbumWall in the unit is paused too");
        {
            engine.setFxAssigned (AudioEngine::fxAlbumWall, 0, true);
            fx1.on = true;
            play (1.0);
            expectEquals (albumWallPauses, 1);
            engine.setFxAssigned (AudioEngine::fxAlbumWall, 0, false);
        }

        beginTest ("The Riser switches itself off and the track plays on");
        {
            deck.setPlaying (true);
            engine.setFxType (0, DeckFx::riser);
            fx1.amount = 0.0f; // 4 beats
            fx1.on = true;
            play (1.0);
            expect (fx1.on.load());
            play (2.0);
            expect (! fx1.on.load());
            expect (deck.isPlaying());
        }

        engine.audioDeviceStopped();
    }
};

static FxRoutingTests fxRoutingTests;

} // namespace bati
