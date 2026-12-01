#include <juce_core/juce_core.h>

#include "autodj/Dynamics.h"
#include "autodj/MixAnalysis.h"
#include "SyntheticMusic.h"

/** How AlbumWall prepares tracks and its Normalizar master, tested with the cases of
    AlbumWall-DJ's mix, loudness, analyzer and dynamics tests. */
namespace bati::autodj
{

namespace
{
    constexpr double rate = 22050.0;

    /** Kicks on every beat (a sine falling from 120 Hz to 50 Hz) and, optionally, hi-hats
        half a beat later. */
    std::vector<float> drums (double bpm, double seconds, double firstBeatSec = 0.0, double noiseFloor = 0.0)
    {
        std::vector<float> out ((size_t) std::lround (seconds * rate), 0.0f);
        const auto kickLength = (int) std::lround (0.15 * rate);
        juce::Random random (7);

        for (auto at = firstBeatSec; at < seconds; at += 60.0 / bpm)
        {
            double phase = 0.0;
            for (int i = 0; i < kickLength; ++i)
            {
                const auto j = (size_t) std::lround (at * rate) + (size_t) i;
                if (j >= out.size())
                    break;
                const auto t = i / rate;
                phase += 2.0 * juce::MathConstants<double>::pi * (50.0 + 70.0 * std::exp (-t * 30.0)) / rate;
                const auto taper = i < kickLength * 0.7 ? 1.0 : 0.5 + 0.5 * std::cos (juce::MathConstants<double>::pi * (i - kickLength * 0.7) / (kickLength * 0.3));
                out[j] += (float) (0.8 * std::sin (phase) * std::exp (-t * 20.0) * taper);
            }
        }

        if (noiseFloor > 0.0)
            for (auto& v : out)
                v += (float) (noiseFloor * (random.nextDouble() * 2.0 - 1.0));

        return out;
    }

    /** Drums with `leadSec` of silence before and an outro fading out over `fadeSec`, then silence. */
    std::vector<float> track (double leadSec, double bodySec, double fadeSec, double tailSec)
    {
        const auto body = drums (128, bodySec + fadeSec);
        std::vector<float> out ((size_t) std::lround ((leadSec + bodySec + fadeSec + tailSec) * rate), 0.0f);
        const auto fadeStart = std::lround (bodySec * rate);
        const auto fadeLength = std::lround (fadeSec * rate);
        const auto lead = (size_t) std::lround (leadSec * rate);

        for (size_t i = 0; i < body.size() && lead + i < out.size(); ++i)
        {
            const auto gain = (long) i < fadeStart ? 1.0 : std::max (0.0, 1.0 - (double) ((long) i - fadeStart) / (double) fadeLength);
            out[lead + i] = (float) (body[i] * gain);
        }

        return out;
    }

    AudioView view (const std::vector<float>& mono, double sampleRate = rate)
    {
        return { { mono.data() }, (int) mono.size(), sampleRate };
    }

    AudioView view (const std::vector<float>& l, const std::vector<float>& r, double sampleRate)
    {
        return { { l.data(), r.data() }, (int) l.size(), sampleRate };
    }

    std::vector<float> sine (double amplitude, double seconds, double sampleRate, double hz = 997.0)
    {
        std::vector<float> out ((size_t) std::lround (seconds * sampleRate));
        for (size_t i = 0; i < out.size(); ++i)
            out[i] = (float) (amplitude * std::sin (2.0 * juce::MathConstants<double>::pi * hz * (double) i / sampleRate));
        return out;
    }
}

//==============================================================================
class MixAnalysisTests final : public juce::UnitTest
{
public:
    MixAnalysisTests() : juce::UnitTest ("AlbumWall track preparation", "FluidoDJ") {}

    void expectNear (double actual, double expected, double tolerance, const juce::String& what)
    {
        expect (std::abs (actual - expected) <= tolerance,
                what + ": " + juce::String (actual, 4) + " vs " + juce::String (expected, 4));
    }

    void runTest() override
    {
        points();
        loudness();
        grids();
        preparation();
        dynamics();
    }

private:
    void points()
    {
        beginTest ("mix points skip leading silence and end before a long fade-out");
        {
            const auto audio = track (3, 60, 20, 8);
            const auto p = mixPoints (view (audio));
            expect (p.has_value());
            if (p)
            {
                expectNear (p->inSec, 3, 0.5, "in");
                // A linear fade reaches -12 dB three quarters of the way through.
                expect (p->outSec > 3 + 60 + 20 * 0.6 && p->outSec < 3 + 60 + 20 * 0.85, juce::String (p->outSec));
                expectNear (p->loudSec, 3, 0.5, "loud");
                expect (p->endSec > 3 + 60 + 20 * 0.9 && p->endSec < 3 + 60 + 20 + 0.6, juce::String (p->endSec));
            }
        }

        beginTest ("mix points keep the whole track when it plays at full level to the end");
        {
            const auto audio = track (0, 60, 0, 0);
            const auto p = mixPoints (view (audio));
            expect (p.has_value());
            if (p)
            {
                expectNear (p->inSec, 0, 1e-9, "in");
                expectGreaterThan (p->outSec, 59.0);
                expectLessThan (p->endSec - p->outSec, 1.0);
            }
        }

        beginTest ("mix points are not fooled by a quiet intro or a short break");
        {
            auto audio = track (0, 90, 0, 0);
            for (int i = 0; i < (int) (10 * rate); ++i) audio[(size_t) i] *= 0.1f;
            for (int i = (int) (40 * rate); i < (int) (44 * rate); ++i) audio[(size_t) i] = 0.0f;
            const auto p = mixPoints (view (audio));
            expect (p.has_value());
            if (p)
            {
                expectNear (p->inSec, 0, 1e-9, "in");
                expectNear (p->loudSec, 10, 0.5, "loud");
                expectGreaterThan (p->outSec, 89.0);
            }
        }

        beginTest ("mix points give nothing for silence or very short audio");
        {
            const std::vector<float> silence ((size_t) (rate * 60), 0.0f);
            expect (! mixPoints (view (silence)).has_value());
            const auto shortTrack = track (0, 10, 0, 0);
            expect (! mixPoints (view (shortTrack)).has_value());
        }
    }

    void loudness()
    {
        for (const auto r : { 48000.0, 44100.0, 22050.0 })
        {
            beginTest ("loudness reads the reference tone (" + juce::String ((int) r) + " Hz)");
            const auto tone = sine (0.1, 10, r);
            const std::vector<float> silent (tone.size(), 0.0f);
            expectNear (integratedLoudness (view (tone, tone, r)).value_or (0), -20, 0.05, "both channels");
            // On one channel only it is 3 dB quieter.
            expectNear (integratedLoudness (view (tone, silent, r)).value_or (0), -23.01, 0.05, "one channel");
        }

        beginTest ("loudness counts a mono file as playing from both speakers");
        {
            const auto tone = sine (0.1, 10, 22050);
            expectNear (integratedLoudness (view (tone, 22050)).value_or (0), -20, 0.05, "mono");
        }

        beginTest ("loudness weights highs up and deep lows down, like the ear");
        {
            const auto at = [] (double hz)
            {
                const auto tone = sine (0.1, 10, 48000, hz);
                return integratedLoudness (view (tone, 48000)).value_or (-100);
            };
            expectGreaterThan (at (4000), at (997) + 3);
            expectLessThan (at (25), at (997) - 3);
        }

        beginTest ("loudness ignores silence and quiet passages through its gates");
        {
            const auto loud = sine (0.1, 10, 22050);
            auto withSilence = loud;
            withSilence.resize (loud.size() * 2, 0.0f);
            expectNear (integratedLoudness (view (withSilence, 22050)).value_or (0), -20, 0.05, "silence");
            auto withQuiet = loud;
            const auto quiet = sine (0.1 / 31.6, 10, 22050);
            withQuiet.insert (withQuiet.end(), quiet.begin(), quiet.end());
            expectNear (integratedLoudness (view (withQuiet, 22050)).value_or (0), -20, 0.05, "quiet passage");
        }

        beginTest ("loudness gives nothing for silence or less than one block");
        {
            const std::vector<float> silence ((size_t) (22050 * 5), 0.0f);
            expect (! integratedLoudness (view (silence, 22050)).has_value());
            const auto brief = sine (0.5, 0.2, 22050);
            expect (! integratedLoudness (view (brief, 22050)).has_value());
        }
    }

    void grids()
    {
        const auto analysis = [] (double bpm = 128, double confidence = 0.8)
        {
            WindowAnalysis a;
            a.bpm = bpm;
            a.beatSec = 1.2;
            a.confidence = confidence;
            a.windowSec = 30;
            a.pattern = { 1 };
            return a;
        };

        beginTest ("a grid from an analysis lands on the track clock");
        {
            const auto g = gridFrom (analysis(), 100, 128.0);
            expect (g.has_value());
            if (g)
            {
                expectNear (g->bpm, 128, 1e-9, "bpm");
                expectNear (g->beatSec, 101.2, 1e-9, "beat");
                expectNear (g->fromSec, 100, 1e-9, "from");
                expectNear (g->toSec, 130, 1e-9, "to");
                expect (g->pattern == std::vector<double> { 1 });
            }
        }

        beginTest ("a result an octave away is scaled and loses its pattern");
        {
            const auto g = gridFrom (analysis (64.1), 0, 128.0);
            expect (g.has_value() && std::abs (g->bpm - 128.2) < 1e-9 && g->pattern.empty());
        }

        beginTest ("weak or contradicting results are rejected");
        {
            expect (! gridFrom (analysis (128, 0.1), 0, 128.0).has_value());
            expect (! gridFrom (analysis (140), 0, 128.0).has_value());
            expect (! gridFrom (analysis (0), 0, 128.0).has_value());
            const auto g = gridFrom (analysis (140), 0, std::nullopt);
            expect (g.has_value() && juce::exactlyEqual (g->bpm, 140.0));
        }
    }

    void preparation()
    {
        beginTest ("measures both ends of a track on its beats");
        {
            const auto audio = drums (126, 60, 0.25, 0.003);
            const auto prep = prepareTrack (view (audio), 0, 60, 126.0);
            expect (prep.out.has_value() && prep.in.has_value());
            if (prep.out)
            {
                expectNear (prep.out->fromSec, 60 - analysisWindowSec, 0.6, "out window");
                expectLessThan (std::abs (prep.out->bpm - 126), 0.15);
                // Beats fall at 0.25 + n x 60/126.
                const auto period = 60.0 / 126.0;
                const auto offset = std::fmod (std::fmod (prep.out->beatSec - 0.25, period) + period, period);
                expectLessThan (std::min (offset, period - offset), 0.025);
                expect (prep.out->pattern.size() == 3 * patternSteps);
            }
            if (prep.in)
                expectNear (prep.in->fromSec, 0, 1e-9, "in window");
        }

        beginTest ("finds where a track is audible and measures the end grid there");
        {
            // 50 s of drums followed by 10 s of silence.
            auto audio = drums (128, 50);
            audio.resize ((size_t) (rate * 60), 0.0f);
            const auto prep = prepareTrack (view (audio), 0, 60, 128.0);
            expect (prep.points.has_value());
            if (prep.points)
            {
                expectNear (prep.points->inSec, 0, 1e-9, "in");
                expect (prep.points->outSec > 49 && prep.points->outSec <= 50.5, juce::String (prep.points->outSec));
                if (prep.out)
                    expectNear (prep.out->toSec, prep.points->outSec, 0.05, "end grid");
                else
                    expect (false, "no end grid");
            }
            // Its loudness, for levelling: the silent tail is gated out.
            expect (prep.lufs.has_value() && *prep.lufs < 0 && *prep.lufs > -40);
        }

        beginTest ("synthetic tracks with drums get grids at both ends, on their tempo");
        {
            int tracks = 0, gridded = 0;
            for (const auto& spec : bench::makeCorpus (9))
            {
                if (spec.style == bench::Style::ambient)
                    continue;
                const auto audio = bench::render (spec, rate);
                const auto prep = prepareTrack (view (audio), 0, audio.size() / rate, spec.bpm);
                ++tracks;
                const auto onTempo = [&spec] (const std::optional<BeatGrid>& g)
                {
                    return g.has_value() && std::abs (g->bpm - spec.bpm) / spec.bpm < 0.01;
                };
                if (onTempo (prep.in) && onTempo (prep.out))
                    ++gridded;
                else
                    logMessage ("no grid: " + bench::styleName (spec.style) + " " + juce::String (spec.bpm));
            }
            expectGreaterOrEqual (gridded * 10, tracks * 8);
        }

        beginTest ("noise has no grid to mix on");
        {
            std::vector<float> noise ((size_t) (rate * 60));
            juce::Random random (3);
            for (auto& v : noise)
                v = (float) (0.3 * (random.nextDouble() * 2.0 - 1.0));
            const auto prep = prepareTrack (view (noise), 0, 60, 128.0);
            expect (! prep.in.has_value() && ! prep.out.has_value());
        }
    }

    void dynamics()
    {
        constexpr double r = 48000.0;
        constexpr int block = 128;
        const auto ceiling = std::pow (10.0, -3.0 / 20.0);

        const auto run = [] (MasterDynamics& bus, std::vector<float> l, std::vector<float> rr, bool enabled = true)
        {
            for (size_t i = 0; i < l.size(); i += block)
            {
                const auto n = (int) std::min<size_t> (block, l.size() - i);
                bus.process (l.data() + i, rr.data() + i, n, enabled);
            }
            return std::make_pair (l, rr);
        };
        const auto peak = [] (const std::vector<float>& x, size_t from = 0)
        {
            float m = 0.0f;
            for (size_t i = from; i < x.size(); ++i)
                m = std::max (m, std::abs (x[i]));
            return (double) m;
        };

        beginTest ("Normalizar never lets a sample above -3 dBFS, however loud and sudden");
        {
            std::vector<float> l ((size_t) r * 3), rr ((size_t) r * 3);
            juce::Random random (7);
            for (size_t i = 0; i < l.size(); ++i)
            {
                const auto swell = 0.2 + 3.8 * std::abs (std::sin ((double) i / 9000.0));
                l[i] = (float) ((random.nextDouble() * 2 - 1) * swell * (i % 7919 == 0 ? 2 : 1));
                rr[i] = (float) ((random.nextDouble() * 2 - 1) * swell * (i % 4243 == 0 ? 2 : 1));
            }
            MasterDynamics bus (r);
            const auto [outL, outR] = run (bus, l, rr);
            expectLessOrEqual (std::max (peak (outL), peak (outR)), ceiling + 1e-6);
            expectGreaterThan (peak (outL), ceiling * 0.9);
        }

        beginTest ("Normalizar leaves quiet audio untouched, only delayed by its lookahead");
        {
            MasterDynamics bus (r);
            const auto quiet = sine (0.05, 1, r, 220);
            const auto out = run (bus, quiet, quiet).first;
            const auto d = bus.getLatency();
            expectEquals (d, (int) std::lround (0.005 * r));
            auto worst = 0.0;
            for (size_t i = (size_t) d; i < out.size(); i += 97)
                worst = std::max (worst, (double) std::abs (out[i] - quiet[i - (size_t) d]));
            expectLessThan (worst, 1e-6);
        }

        beginTest ("Normalizar compresses a loud passage about 2:1 above -18 dBFS RMS");
        {
            const auto amplitude = std::sqrt (2.0) * std::pow (10.0, -12.0 / 20.0);
            const auto loud = sine (amplitude, 2, r, 220);
            MasterDynamics bus (r);
            const auto out = run (bus, loud, loud).first;
            const auto settled = peak (out, (size_t) r);
            const auto expected = amplitude * std::pow (10.0, compressorCurve (-12) / 20.0);
            expectNear (compressorCurve (-12), -3, 1e-6, "curve");
            expect (settled / expected > 0.97 && settled / expected < 1.03, juce::String (settled / expected));
        }

        beginTest ("Normalizar passes everything through when switched off");
        {
            MasterDynamics bus (r);
            const auto loud = sine (1.5, 0.5, r, 220);
            const auto out = run (bus, loud, loud, false).first;
            auto worst = 0.0;
            for (size_t i = (size_t) bus.getLatency(); i < out.size(); i += 101)
                worst = std::max (worst, (double) std::abs (out[i] - loud[i - (size_t) bus.getLatency()]));
            expectLessThan (worst, 1e-6);
        }

        beginTest ("Normalizar has a soft knee");
        {
            expect (juce::exactlyEqual (compressorCurve (-30), 0.0));
            expectNear (compressorCurve (-21), 0, 1e-9, "knee start");
            expectNear (compressorCurve (-18), -0.375, 1e-6, "threshold");
            expectNear (compressorCurve (-15), -1.5, 1e-6, "knee end");
            expectNear (compressorCurve (-6), -6, 1e-6, "above");
        }
    }
};

static MixAnalysisTests mixAnalysisTests;

} // namespace bati::autodj
