#include <juce_audio_formats/juce_audio_formats.h>

#include "audio/DeckFx.h"
#include "audio/Recorder.h"

#include <functional>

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

        transitionTests();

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

private:
    static constexpr double beat = 0.5 * rate; // 120 BPM, in samples

    /** A 440 Hz tone through the effect, switched on `onAt` samples in; `dry` gets the input. */
    static std::vector<float> runTone (DeckFx& fx, double seconds, int onAt, std::vector<float>* dry = nullptr,
                                       const std::function<float (int)>& input = {})
    {
        std::vector<float> out, l (block), r (block);
        for (int start = 0; start < (int) (seconds * rate); start += block)
        {
            fx.params.on = start >= onAt;
            for (int i = 0; i < block; ++i)
                l[(size_t) i] = r[(size_t) i] = input ? input (start + i)
                                                      : 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * 440.0 * (start + i) / rate);
            if (dry != nullptr)
                dry->insert (dry->end(), l.begin(), l.end());
            fx.process (l.data(), r.data(), block, 0.5, start / beat);
            out.insert (out.end(), l.begin(), l.end());
        }
        return out;
    }

    /** Level over `beats` beats from beat `from`. */
    static float rms (const std::vector<float>& audio, double from, double beats)
    {
        double sum = 0.0;
        const auto a = (size_t) (from * beat), b = juce::jmin (audio.size(), (size_t) ((from + beats) * beat));
        for (auto i = a; i < b; ++i)
            sum += audio[i] * audio[i];
        return (float) std::sqrt (sum / (double) juce::jmax ((size_t) 1, b - a));
    }

    static float amountFor (double (*beatsOf) (float) noexcept, double beats)
    {
        for (float a = 0.0f; a <= 1.0f; a += 0.01f)
            if (std::abs (beatsOf (a) - beats) < 1e-9)
                return a;
        jassertfalse;
        return 0.0f;
    }

    static void setUp (DeckFx& fx, int type, float amount)
    {
        fx.prepare (rate, block);
        fx.params.type = type;
        fx.params.amount = amount;
        fx.params.dryWet = 1.0f;
    }

    void transitionTests()
    {
        const auto finite = [this] (const std::vector<float>& audio, float limit)
        {
            for (auto v : audio)
                if (! std::isfinite (v) || std::abs (v) > limit)
                {
                    expect (false, "sample out of range: " + juce::String (v));
                    return;
                }
        };

        beginTest ("Off, the transition effects leave the sound untouched");
        for (int type = DeckFx::echoOut; type < DeckFx::numTypes; ++type)
        {
            DeckFx fx;
            setUp (fx, type, 0.5f);
            std::vector<float> dry;
            expect (runTone (fx, 1.0, 1 << 30, &dry) == dry, DeckFx::getTypeName (type));
        }

        beginTest ("Echo Out cuts the track, repeats its last beat fading, and ends");
        {
            DeckFx fx;
            setUp (fx, DeckFx::echoOut, amountFor (DeckFx::echoOutBeats, 1.0));
            const auto onAt = 90 * block; // about beat 2.1
            // A different level in every beat-long stretch before the start: only the last may repeat.
            const auto out = runTone (fx, 7.0, onAt, nullptr, [&] (int i)
            {
                const auto level = i >= onAt ? 0.9f : i >= onAt - (int) beat ? 0.5f : 0.05f;
                return level * (float) std::sin (juce::MathConstants<double>::twoPi * 440.0 * i / rate);
            });
            const auto on = onAt / beat;
            expectWithinAbsoluteError (rms (out, on + 0.2, 0.6), 0.354f, 0.03f, "the beat before, at its level");
            expectLessThan (rms (out, on + 3.2, 0.6), rms (out, on + 1.2, 0.6) * 0.7f, "it fades");
            expectGreaterThan (rms (out, on + 3.2, 0.6), 0.02f, "and is still heard");
            expectLessThan (rms (out, on + 8.1, 1.0), 1e-4f, "silence at the end, though the track goes on");
            expect (fx.hasFinished());
            finite (out, 1.0f);

            fx.params.on = false;
            std::vector<float> l (block, 0.25f), r (block, 0.25f);
            for (int b = 0; b < 4; ++b)
            {
                std::fill (l.begin(), l.end(), 0.25f);
                std::fill (r.begin(), r.end(), 0.25f);
                fx.process (l.data(), r.data(), block, 0.5, 0.0);
            }
            expectEquals (l.back(), 0.25f, "switched off: the track is back");
            expect (! fx.hasFinished());
        }

        beginTest ("Wash Out takes the lows first, leaves only reverb, and ends");
        {
            const auto washed = [&] (double hz, DeckFx& fx, float dryWet)
            {
                setUp (fx, DeckFx::washOut, amountFor (DeckFx::washOutBeats, 4.0));
                fx.params.dryWet = dryWet;
                return runTone (fx, 12.0, 0, nullptr, [hz] (int i)
                {
                    return 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * hz * i / rate);
                });
            };
            DeckFx low, high, wet;
            const auto lows = washed (60.0, low, 0.0f), highs = washed (3000.0, high, 0.0f);
            expectLessThan (rms (lows, 1.8, 0.4), 0.05f, "lows gone by the middle");
            expectGreaterThan (rms (highs, 1.8, 0.4), 0.15f, "highs still there");
            expectLessThan (rms (highs, 4.1, 0.5), 0.001f, "no direct sound at the end");

            const auto out = washed (3000.0, wet, 1.0f);
            expectGreaterThan (rms (out, 4.1, 0.5), 0.02f, "the reverb rings");
            expect (wet.hasFinished());
            expectLessThan (rms (out, 21.0, 2.0), 1e-4f);
            finite (out, 1.0f);

            DeckFx loud;
            setUp (loud, DeckFx::washOut, amountFor (DeckFx::washOutBeats, 4.0));
            juce::Random random (1);
            const auto noisy = runTone (loud, 3.0, 0, nullptr, [&random] (int) { return random.nextFloat() - 0.5f; });
            for (double b = 0.0; b < 4.0; b += 0.5)
            {
                const auto level = rms (noisy, b, 0.5) / 0.289f;
                logMessage ("Wash Out level at beat " + juce::String (b) + ": " + juce::String (level, 2));
                expectLessThan (level, 1.3f, "never much louder than the track");
            }
        }

        beginTest ("Brake lowers the pitch down to a stop");
        {
            DeckFx fx;
            setUp (fx, DeckFx::brake, amountFor (DeckFx::brakeBeats, 2.0));
            const auto out = runTone (fx, 3.0, 0);
            const auto crossings = [&] (double from)
            {
                int count = 0;
                for (auto i = (size_t) (from * beat); i < (size_t) ((from + 0.2) * beat); ++i)
                    count += out[i] <= 0.0f && out[i + 1] > 0.0f ? 1 : 0;
                return count;
            };
            expectWithinAbsoluteError (crossings (0.9), 22, 2, "half speed halfway (44 cycles at full speed)");
            expectLessThan (crossings (1.5), 12);
            expectLessThan (rms (out, 2.1, 1.0), 1e-4f, "stopped");
            expect (fx.hasFinished());
            finite (out, 0.51f);
        }

        beginTest ("Roll Up starts on the beat and repeats ever shorter slices");
        {
            DeckFx fx;
            setUp (fx, DeckFx::rollUp, amountFor (DeckFx::rollUpBeats, 4.0));
            const auto ramp = [] (int i) { return (float) i / 400000.0f; };
            const auto out = runTone (fx, 5.0, (int) (0.5 * beat), nullptr, ramp);
            const auto at = [&] (double b) { return out[(size_t) (b * beat)]; };
            const auto in = [&] (double b) { return ramp ((int) (b * beat)); };
            expectWithinAbsoluteError (at (0.8), in (0.8), 1e-5f, "waits for the beat");
            expectWithinAbsoluteError (at (1.3), in (1.3), 1e-5f, "the first beat plays through");
            expectWithinAbsoluteError (at (2.3), in (1.3), 1e-4f, "then repeats");
            expectWithinAbsoluteError (at (3.8), in (1.3), 1e-4f, "1/2 beat");
            expectWithinAbsoluteError (at (4.35), in (1.1), 1e-4f, "1/4 beat");
            expectWithinAbsoluteError (at (4.7), in (1.075), 1e-4f, "1/8 beat");
            expectWithinAbsoluteError (at (8.05), in (1.05), 1e-4f, "held after the end");
            expect (! fx.hasFinished());
        }

        beginTest ("Roll Up pressed just after a beat counts from that beat");
        {
            DeckFx fx;
            setUp (fx, DeckFx::rollUp, amountFor (DeckFx::rollUpBeats, 2.0));
            const auto ramp = [] (int i) { return (float) i / 400000.0f; };
            const auto out = runTone (fx, 2.0, (int) (1.02 * beat), nullptr, ramp);
            expectWithinAbsoluteError (out[(size_t) (2.01 * beat)], ramp ((int) (1.01 * beat)), 1e-4f, "the beat's start is in the slice");
        }

        beginTest ("Riser rises over the music and cuts on its last beat");
        {
            DeckFx fx;
            setUp (fx, DeckFx::riser, amountFor (DeckFx::riserBeats, 4.0));
            const auto silence = [] (int) { return 0.0f; };
            const auto out = runTone (fx, 4.0, (int) (0.5 * beat), nullptr, silence);
            expectEquals (rms (out, 0.5, 0.45), 0.0f, "waits for the beat");
            expectGreaterThan (rms (out, 4.5, 0.4), rms (out, 1.5, 0.4) * 5.0f, "rises");
            expectGreaterThan (rms (out, 4.8, 0.15), 0.08f);
            expectLessThan (rms (out, 4.8, 0.15), 0.4f);
            expectEquals (rms (out, 5.01, 1.0), 0.0f, "ends on beat 5");
            expect (fx.hasFinished());
            finite (out, 1.2f);
            logMessage ("Riser level at the top: " + juce::String (rms (out, 4.8, 0.15), 3));

            DeckFx mute;
            setUp (mute, DeckFx::riser, 0.0f);
            mute.setPlaysRiser (false);
            expectEquals (rms (runTone (mute, 3.0, 0, nullptr, silence), 0.0, 6.0), 0.0f, "only one processor of a unit plays it");
        }

        beginTest ("Switched off halfway, every transition effect gives the track back");
        for (int type = DeckFx::echoOut; type < DeckFx::numTypes; ++type)
        {
            DeckFx fx;
            setUp (fx, type, 0.5f);
            runTone (fx, 0.6, 0);
            std::vector<float> dry;
            const auto out = runTone (fx, 0.5, 1 << 30, &dry);
            expect (std::equal (out.end() - 4096, out.end(), dry.end() - 4096), DeckFx::getTypeName (type));
        }
    }
};

static FxTests fxTests;

} // namespace bati
