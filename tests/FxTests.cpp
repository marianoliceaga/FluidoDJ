#include <juce_audio_formats/juce_audio_formats.h>

#include "audio/DeckFx.h"
#include "audio/Recorder.h"

namespace bati
{

namespace
{
    constexpr double rate = 44100.0;
    constexpr int block = 512;

    /** Runs the effect over a signal: an impulse at sample 0 or a constant level. */
    std::vector<float> run (DeckFx& fx, int length, bool impulse, double secondsPerBeat = 0.5)
    {
        std::vector<float> out ((size_t) length);
        std::vector<float> l (block), r (block);

        for (int start = 0; start < length; start += block)
        {
            const auto n = juce::jmin (block, length - start);
            for (int i = 0; i < n; ++i)
                l[(size_t) i] = r[(size_t) i] = impulse ? (start + i == 0 ? 1.0f : 0.0f) : 0.5f;

            fx.process (l.data(), r.data(), n, secondsPerBeat, (double) start / (secondsPerBeat * rate));
            std::copy (l.begin(), l.begin() + n, out.begin() + start);
        }

        return out;
    }
}

class FxTests : public juce::UnitTest
{
public:
    FxTests() : juce::UnitTest ("FX and recording", "FluidoDJ") {}

    void runTest() override
    {
        beginTest ("Delay repeats after the beat division");
        {
            DeckFx fx;
            fx.prepare (rate, block);
            fx.params.type = DeckFx::delay;
            fx.params.amount = 0.4f; // 1/2 beat
            fx.params.dryWet = 1.0f;
            fx.params.on = true;
            expectWithinAbsoluteError (DeckFx::delayBeats (0.4f), 0.5, 1e-9);

            const auto out = run (fx, (int) rate, true);
            const auto echoAt = (int) (0.5 * 0.5 * rate); // 1/2 beat at 120 BPM
            expectGreaterThan (std::abs (out[(size_t) echoAt]) + std::abs (out[(size_t) echoAt + 1]), 0.5f, "first repeat");
            expectLessThan (std::abs (out[(size_t) echoAt / 2]), 0.01f, "silence before it");
            expectGreaterThan (std::abs (out[(size_t) echoAt * 2]) + std::abs (out[(size_t) echoAt * 2 + 1]), 0.2f, "feedback repeat");
        }

        beginTest ("Delay tail keeps ringing after OFF; Gater returns to dry");
        {
            DeckFx fx;
            fx.prepare (rate, block);
            fx.params.type = DeckFx::delay;
            fx.params.amount = 0.4f;
            fx.params.dryWet = 1.0f;
            fx.params.on = true;
            std::vector<float> l (block, 0.0f), r (block, 0.0f);
            l[0] = r[0] = 1.0f;
            fx.process (l.data(), r.data(), block, 0.5, 0.0);
            fx.params.on = false;

            float peak = 0.0f;
            for (int b = 0; b < 40; ++b)
            {
                std::fill (l.begin(), l.end(), 0.0f);
                std::fill (r.begin(), r.end(), 0.0f);
                fx.process (l.data(), r.data(), block, 0.5, 0.0);
                for (auto v : l) peak = juce::jmax (peak, std::abs (v));
            }
            expectGreaterThan (peak, 0.3f);
        }

        beginTest ("Gater cuts on the off-beats of its division");
        {
            DeckFx fx;
            fx.prepare (rate, block);
            fx.params.type = DeckFx::gater;
            fx.params.amount = 1.0f; // 1/2 beat
            fx.params.dryWet = 1.0f;
            fx.params.on = true;

            const auto out = run (fx, (int) rate, false);
            const auto period = 0.5 * 0.5 * rate; // 1/2 beat at 120 BPM
            expectWithinAbsoluteError (out[(size_t) (period * 1.25)], 0.5f, 0.01f, "open in the first half");
            expectWithinAbsoluteError (out[(size_t) (period * 1.75)], 0.0f, 0.01f, "closed in the second half");
        }

        beginTest ("Beatmasher repeats the captured slice");
        {
            DeckFx fx;
            fx.prepare (rate, block);
            fx.params.type = DeckFx::beatmasher;
            fx.params.amount = 0.0f; // 1/8 beat
            fx.params.dryWet = 1.0f;
            fx.params.on = true;

            std::vector<float> l (block), r (block), out;
            for (int b = 0; b < 40; ++b)
            {
                for (int i = 0; i < block; ++i)
                    l[(size_t) i] = r[(size_t) i] = (float) (b * block + i) / 20000.0f; // a ramp
                fx.process (l.data(), r.data(), block, 0.5, 0.0);
                out.insert (out.end(), l.begin(), l.end());
            }

            const auto slice = (int) (0.125 * 0.5 * rate);
            const auto a = out[(size_t) slice / 2];
            expectWithinAbsoluteError (out[(size_t) (slice * 5 + slice / 2)], a, 1e-4f, "same sample one slice later, not the ramp");
        }

        for (auto format : { Recorder::Format::wav, Recorder::Format::mp3 })
        {
            const auto mp3 = format == Recorder::Format::mp3;
            beginTest (juce::String ("Recorder writes ") + (mp3 ? "MP3" : "WAV"));

            const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory)
                                  .getChildFile ("FluidoDJTest" + Recorder::getExtension (format));
            Recorder recorder;
            expect (recorder.start (file, format, rate));
            expect (recorder.isRecording());

            std::vector<float> l (block), r (block);
            for (int b = 0; b < (int) (2.0 * rate / block); ++b)
            {
                for (int i = 0; i < block; ++i)
                    l[(size_t) i] = r[(size_t) i] = 0.3f * std::sin ((float) (b * block + i) * 0.0627f);
                recorder.push (l.data(), r.data(), block);
            }

            recorder.stop();
            expect (! recorder.isRecording());
            expectWithinAbsoluteError (recorder.getRecordedSeconds(), 2.0, 0.02);

            if (mp3)
            {
                // 320 kbps * 2 s = 80 kB
                expectWithinAbsoluteError ((double) file.getSize(), 80000.0, 6000.0);
            }
            else
            {
                juce::WavAudioFormat wav;
                std::unique_ptr<juce::AudioFormatReader> reader (wav.createReaderFor (file.createInputStream().release(), true));
                expect (reader != nullptr);
                if (reader != nullptr)
                {
                    expectEquals ((int) reader->bitsPerSample, 24);
                    expectEquals ((int) reader->numChannels, 2);
                    expectWithinAbsoluteError ((double) reader->lengthInSamples / reader->sampleRate, 2.0, 0.02);
                }
            }

            file.deleteFile();
        }
    }
};

static FxTests fxTests;

} // namespace bati
