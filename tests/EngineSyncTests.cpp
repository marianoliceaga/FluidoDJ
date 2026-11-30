// Sync through the real AudioEngine: deck A plays, Sync is turned on for deck B,
// B starts playing; then a minute of audio is rendered. Deck A goes to the master
// output and deck B (fader down, headphone cue on) to the cue output, so the kicks of
// each deck can be found in the audio and compared.

#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_events/juce_events.h>

#include "analysis/TrackAnalyzer.h"
#include "app/Settings.h"
#include "audio/AudioEngine.h"

#include <juce_dsp/juce_dsp.h>

namespace bati
{

namespace
{
    constexpr double rate = 44100.0;
    constexpr int block = 512;

    /** Just enough of a device for audioDeviceAboutToStart(). */
    struct FakeDevice : juce::AudioIODevice
    {
        FakeDevice() : juce::AudioIODevice ("Fake", "Fake") {}
        juce::StringArray getOutputChannelNames() override { return { "1", "2", "3", "4" }; }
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
        juce::BigInteger getActiveOutputChannels() const override { return 15; }
        juce::BigInteger getActiveInputChannels() const override { return 0; }
        int getOutputLatencyInSamples() override { return 0; }
        int getInputLatencyInSamples() override { return 0; }
    };

    /** Kick drums (decaying 55 Hz bursts) on every beat. */
    LoadedTrack::Ptr kickTrack (double bpm, double firstBeat, double seconds)
    {
        LoadedTrack::Ptr track = new LoadedTrack();
        track->sampleRate = rate;
        track->length = (juce::int64) (rate * seconds);
        track->audio.setSize (2, (int) track->length + LoadedTrack::padding);
        track->audio.clear();

        for (double t = firstBeat * rate; t < (double) track->length - 4000; t += rate * 60.0 / bpm)
            for (int i = 0; i < 3000; ++i)
            {
                const auto v = 0.9f * std::exp (-i / 600.0f) * (float) std::sin (juce::MathConstants<double>::twoPi * 55.0 * i / rate);
                track->audio.setSample (0, (int) t + i, v);
                track->audio.setSample (1, (int) t + i, v);
            }

        track->info.bpm = bpm;
        track->info.firstBeat = firstBeat;
        track->buildWaveform();
        return track;
    }

    /** Onset times (seconds) of loud attacks in a signal. */
    std::vector<double> onsets (const std::vector<float>& audio, float threshold)
    {
        // An onset is a loud sample at least 0.15 s after the previous loud sample.
        std::vector<double> times;
        double lastLoud = -1.0;
        for (size_t i = 0; i < audio.size(); ++i)
        {
            if (std::abs (audio[i]) <= threshold)
                continue;
            const auto t = (double) i / rate;
            if (lastLoud < 0.0 || t - lastLoud > 0.15)
                times.push_back (t);
            lastLoud = t;
        }
        return times;
    }

    /** Zero-phase low-pass at 120 Hz: keeps the kicks, drops hats and synths. */
    std::vector<float> bassOnly (std::vector<float> audio)
    {
        auto c = juce::dsp::IIR::Coefficients<float>::makeLowPass (rate, 120.0f);
        for (int pass = 0; pass < 2; ++pass)
        {
            juce::dsp::IIR::Filter<float> f1, f2;
            f1.coefficients = c;
            f2.coefficients = c;
            for (auto& x : audio) x = f2.processSample (f1.processSample (x));
            std::reverse (audio.begin(), audio.end());
        }
        return audio;
    }

    /** Offset (ms) between the kicks of two signals in [from, to) seconds: the lag that
        best overlaps their low-end energy, within half a beat. Positive = b is late. */
    double kickOffsetMs (const std::vector<float>& a, const std::vector<float>& b, double from, double to, double bpm)
    {
        constexpr int hop = 44; // 1 ms
        // Attack strength of the low end, 1 ms frames: what the ear hears as "together"
        // is the start of the kicks, not their (differently shaped) bodies.
        const auto energy = [&] (const std::vector<float>& x)
        {
            std::vector<float> level;
            for (auto i = (size_t) (from * rate); i + hop < (size_t) (to * rate) && i + hop < x.size(); i += hop)
            {
                float sum = 0.0f;
                for (int k = 0; k < hop; ++k) sum += x[i + (size_t) k] * x[i + (size_t) k];
                level.push_back (std::log (1.0e-9f + sum));
            }

            std::vector<float> attack (level.size(), 0.0f);
            for (size_t i = 3; i < level.size(); ++i)
                attack[i] = juce::jmax (0.0f, level[i] - level[i - 3]);
            return attack;
        };

        const auto ea = energy (a), eb = energy (b);
        const auto maxLag = (int) (30000.0 / bpm); // half a beat in ms
        double bestScore = -1.0;
        int bestLag = 0;

        for (int lag = -maxLag; lag <= maxLag; ++lag)
        {
            double score = 0.0;
            for (int i = maxLag; i + maxLag < (int) juce::jmin (ea.size(), eb.size()); ++i)
                score += ea[(size_t) i] * eb[(size_t) (i + lag)];
            if (score > bestScore) { bestScore = score; bestLag = lag; }
        }

        return bestLag;
    }

    struct Outcome
    {
        double followerTempo = 0.0;
        double worstLateMs = 0.0;       // kicks of B vs nearest kick of A, last 40 s
        int jumps = 0;                  // position jumps of B (snaps) after the first second
        int kicksA = 0, kicksB = 0;
        double offsetStart = 0, offsetMiddle = 0, offsetEnd = 0; // kick offsets over time (ms)
        std::vector<double> errorsMs;
    };

    Outcome runEngine (AudioEngine& engine, double seconds)
    {
        FakeDevice device;
        engine.audioDeviceAboutToStart (&device);

        auto& a = engine.getDeck (0);
        auto& b = engine.getDeck (1);

        // Deck A on the master, deck B only on the headphone cue.
        engine.getChannel (0).volume = 1.0f;
        engine.getChannel (1).volume = 0.0f;
        engine.getChannel (1).cue = true;
        engine.getMaster().cueMix = 0.0f;
        engine.getMaster().crossfader = 0.0f;
        engine.setRouting (0, 1);

        a.setPlaying (true);
        engine.setSync (1, true);

        std::vector<float> o0 (block), o1 (block), o2 (block), o3 (block);
        float* outs[] { o0.data(), o1.data(), o2.data(), o3.data() };
        std::vector<float> masterOut, cueOut;
        Outcome result;

        double lastPos = -1.0;
        const auto blocks = (int) (seconds * rate / block);

        for (int n = 0; n < blocks; ++n)
        {
            if (n == (int) (2.0 * rate / block))
                b.setPlaying (true);

            engine.audioDeviceIOCallbackWithContext (nullptr, 0, outs, 4, block, {});
            masterOut.insert (masterOut.end(), o0.begin(), o0.end());
            cueOut.insert (cueOut.end(), o2.begin(), o2.end());

            const auto pos = b.getAudiblePositionSeconds();
            if (b.isPlaying() && lastPos >= 0.0 && std::abs (pos - lastPos - block / rate * (1.0 + b.getTempo())) > 0.004
                && n > (int) (3.0 * rate / block))
                ++result.jumps;
            lastPos = pos;
        }

        engine.audioDeviceStopped();
        result.followerTempo = b.getTempo();

        // Threshold relative to each output's loudest sample.
        const auto peakOf = [] (const std::vector<float>& v) { float p = 0; for (auto x : v) p = juce::jmax (p, std::abs (x)); return p; };
        const auto lowA = bassOnly (masterOut), lowB = bassOnly (cueOut);
        const auto kicksA = onsets (lowA, 0.5f * peakOf (lowA));
        const auto kicksB = onsets (lowB, 0.5f * peakOf (lowB));
        const auto leadBpm = a.getBpm() * (1.0 + a.getTempo());
        result.offsetStart  = kickOffsetMs (lowA, lowB, 5.0, 20.0, leadBpm);
        result.offsetMiddle = kickOffsetMs (lowA, lowB, seconds / 2 - 7.5, seconds / 2 + 7.5, leadBpm);
        result.offsetEnd    = kickOffsetMs (lowA, lowB, seconds - 15.0, seconds, leadBpm);
        result.kicksA = (int) kicksA.size();
        result.kicksB = (int) kicksB.size();

        for (auto t : kicksB)
        {
            if (t < seconds - 40.0)
                continue;
            double nearest = 1e9;
            for (auto ta : kicksA)
                if (std::abs (ta - t) < std::abs (nearest))
                    nearest = t - ta;
            result.errorsMs.push_back (nearest * 1000.0);
            result.worstLateMs = juce::jmax (result.worstLateMs, std::abs (nearest * 1000.0));
        }

        return result;
    }
}

class EngineSyncTests : public juce::UnitTest
{
public:
    EngineSyncTests() : juce::UnitTest ("Engine sync", "FluidoDJ") {}

    void runTest() override
    {
        Settings settings;

        for (auto keyLock : { true, false })
        {
            beginTest (juce::String ("Synthetic kicks 128 vs 124 BPM, Key Lock ") + (keyLock ? "on" : "off"));

            AudioEngine engine (settings);
            engine.getDeck (0).setTrack (kickTrack (128.0, 0.10, 120.0));
            engine.getDeck (1).setTrack (kickTrack (124.0, 0.37, 120.0));
            engine.getDeck (1).seekToSeconds (7.77);
            engine.getDeck (0).setKeyLock (keyLock);
            engine.getDeck (1).setKeyLock (keyLock);

            const auto outcome = runEngine (engine, 60.0);
            logMessage ("kicks found: A " + juce::String (outcome.kicksA) + ", B " + juce::String (outcome.kicksB));
            expect (outcome.kicksB > 50, "kicks detected");
            logMessage ("follower tempo " + juce::String (outcome.followerTempo * 100.0, 3) + " %, worst kick offset "
                        + juce::String (outcome.worstLateMs, 2) + " ms, jumps " + juce::String (outcome.jumps));

            expectWithinAbsoluteError (outcome.followerTempo, 128.0 / 124.0 - 1.0, 1e-6, "B runs at 128 BPM");
            logMessage ("kick offset start/middle/end: " + juce::String (outcome.offsetStart) + " / "
                        + juce::String (outcome.offsetMiddle) + " / " + juce::String (outcome.offsetEnd) + " ms");
            expectLessThan (std::abs (outcome.offsetEnd), 3.0, "kicks together");
            expectLessThan (std::abs (outcome.offsetStart - outcome.offsetEnd), 2.0, "no drift");
            expectLessThan (outcome.jumps, 2, "no repeated jumps (galloping)");
        }

        beginTest ("SYNC on a deck always follows the other one");
        {
            AudioEngine engine (settings);
            engine.getDeck (0).setTrack (kickTrack (128.0, 0.1, 30.0));
            engine.getDeck (1).setTrack (kickTrack (124.0, 0.1, 30.0));

            // A plays alone (becomes master), then SYNC is pressed on A itself while B
            // is stopped: A must follow B, and B is the master.
            engine.getDeck (0).setPlaying (true);
            FakeDevice device;
            engine.audioDeviceAboutToStart (&device);
            std::vector<float> o0 (block), o1 (block), o2 (block), o3 (block);
            float* outs[] { o0.data(), o1.data(), o2.data(), o3.data() };
            for (int n = 0; n < 10; ++n)
                engine.audioDeviceIOCallbackWithContext (nullptr, 0, outs, 4, block, {});
            expectEquals (engine.getMasterDeck(), 0, "the deck playing alone is master");

            engine.setSync (0, true);
            for (int n = 0; n < 10; ++n)
                engine.audioDeviceIOCallbackWithContext (nullptr, 0, outs, 4, block, {});
            expectEquals (engine.getMasterDeck(), 1, "the other deck becomes master");
            expectWithinAbsoluteError (engine.getDeck (0).getTempo(), 124.0 / 128.0 - 1.0, 1e-6, "A follows B's tempo");
            engine.audioDeviceStopped();
        }

        // Optional: the user's own tracks, FLUIDODJ_SYNC_FILES="a.mp3|b.mp3|c.mp3..." (pairs in order).
        const auto files = juce::StringArray::fromTokens (juce::SystemStats::getEnvironmentVariable ("FLUIDODJ_SYNC_FILES", {}), "|", "");
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();

        for (int p = 0; p + 1 < files.size(); p += 2)
        {
            beginTest ("Real tracks: " + juce::File (files[p]).getFileName() + " + " + juce::File (files[p + 1]).getFileName());
            AudioEngine engine (settings);

            for (int d = 0; d < 2; ++d)
            {
                std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (juce::File (files[p + d])));
                LoadedTrack::Ptr track = new LoadedTrack();
                track->sampleRate = reader->sampleRate;
                track->length = reader->lengthInSamples;
                track->audio.setSize (2, (int) track->length + LoadedTrack::padding);
                track->audio.clear();
                reader->read (&track->audio, 0, (int) track->length, 0, true, true);

                std::vector<float> mono ((size_t) track->length);
                for (size_t i = 0; i < mono.size(); ++i)
                    mono[i] = 0.5f * (track->audio.getSample (0, (int) i) + track->audio.getSample (1, (int) i));
                const auto tempo = TrackAnalyzer::detectTempo (mono.data(), (int) mono.size(), track->sampleRate);
                track->info.bpm = tempo.bpm;
                track->info.firstBeat = tempo.firstBeat;
                logMessage ("deck " + juce::String (d) + ": " + juce::String (tempo.bpm, 3) + " BPM, first beat "
                            + juce::String (tempo.firstBeat, 4) + " s");
                engine.getDeck (d).setTrack (track);
            }

            engine.getDeck (0).seekToSeconds (90.0);
            engine.getDeck (1).seekToSeconds (90.0);

            const auto outcome = runEngine (engine, 60.0);
            std::vector<double> sorted;
            for (auto e : outcome.errorsMs) sorted.push_back (std::abs (e));
            std::sort (sorted.begin(), sorted.end());
            const auto median = sorted.empty() ? -1.0 : sorted[sorted.size() / 2];

            logMessage ("kick offset start/middle/end: " + juce::String (outcome.offsetStart) + " / "
                        + juce::String (outcome.offsetMiddle) + " / " + juce::String (outcome.offsetEnd) + " ms");
            logMessage ("follower tempo " + juce::String (outcome.followerTempo * 100.0, 3) + " %, jumps "
                        + juce::String (outcome.jumps) + ", kicks " + juce::String (outcome.kicksA) + "/" + juce::String (outcome.kicksB)
                        + ", median kick offset " + juce::String (median, 1) + " ms, samples: "
                        + [&] { juce::String s; for (size_t i = 0; i < outcome.errorsMs.size(); i += 10) s << juce::String (outcome.errorsMs[i], 1) << " "; return s; }());
        }
    }
};

static EngineSyncTests engineSyncTests;

} // namespace bati
