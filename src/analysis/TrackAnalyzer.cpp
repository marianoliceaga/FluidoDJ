#include "analysis/TrackAnalyzer.h"
#include "audio/TrackRepair.h"

#include <juce_dsp/juce_dsp.h>

#include <algorithm>
#include <array>
#include <cmath>

namespace bati
{

namespace
{
    //== Onset envelopes ==========================================================
    /** Removes the slowly changing part (local mean over ~0.5 s) and smooths the peaks
        (Gaussian, sigma = 2 frames) so fractional periods can be measured precisely. */
    std::vector<float> cleanEnvelope (const std::vector<float>& envelope, double framesPerSecond)
    {
        const auto radius = juce::jmax (1, (int) (framesPerSecond * 0.25));
        std::vector<float> result (envelope.size());
        double sum = 0.0;
        int count = 0, lo = 0, hi = 0;

        for (int i = 0; i < (int) envelope.size(); ++i)
        {
            while (hi < (int) envelope.size() && hi <= i + radius) { sum += envelope[(size_t) hi++]; ++count; }
            while (lo < i - radius) { sum -= envelope[(size_t) lo++]; --count; }
            result[(size_t) i] = juce::jmax (0.0f, envelope[(size_t) i] - (float) (sum / count));
        }

        constexpr int kernelRadius = 6;
        float kernel[2 * kernelRadius + 1];
        float kernelSum = 0.0f;
        for (int k = -kernelRadius; k <= kernelRadius; ++k)
            kernelSum += kernel[k + kernelRadius] = std::exp (-0.5f * (k * k) / 4.0f);

        std::vector<float> smoothed (result.size(), 0.0f);
        for (int i = 0; i < (int) result.size(); ++i)
        {
            float acc = 0.0f;
            for (int k = -kernelRadius; k <= kernelRadius; ++k)
                if (const auto j = i + k; j >= 0 && j < (int) result.size())
                    acc += result[(size_t) j] * kernel[k + kernelRadius];
            smoothed[(size_t) i] = acc / kernelSum;
        }

        return smoothed;
    }

    /** Spectral-flux onset envelope over the full band (for the tempo). */
    void onsetEnvelopes (const float* mono, int numSamples, double sampleRate, double& framesPerSecond,
                         std::vector<float>& full)
    {
        constexpr int order = 10, fftSize = 1 << order;
        const auto hop = juce::jmax (1, juce::roundToInt (sampleRate / 172.0)); // ~5.8 ms
        framesPerSecond = sampleRate / hop;

        juce::dsp::FFT fft (order);
        juce::dsp::WindowingFunction<float> window (fftSize, juce::dsp::WindowingFunction<float>::hann);
        std::vector<float> buffer (fftSize * 2), previous (fftSize / 2 + 1, 0.0f), rawFull;

        for (int start = 0; start + fftSize <= numSamples; start += hop)
        {
            std::fill (buffer.begin(), buffer.end(), 0.0f);
            std::copy (mono + start, mono + start + fftSize, buffer.begin());
            window.multiplyWithWindowingTable (buffer.data(), fftSize);
            fft.performFrequencyOnlyForwardTransform (buffer.data(), true);

            float flux = 0.0f;
            for (int b = 1; b <= fftSize / 2; ++b)
            {
                const auto value = std::log1p (100.0f * buffer[(size_t) b]);
                const auto rise = juce::jmax (0.0f, value - previous[(size_t) b]);
                flux += rise;
                previous[(size_t) b] = value;
            }

            rawFull.push_back (flux);
        }

        full = cleanEnvelope (rawFull, framesPerSecond);
    }

    /** Offset from the middle of a kick's energy rise to its start (calibrated with
        synthetic kicks). */
    constexpr double kickLatencySeconds = 0.0095;

    /** Time from the start of an envelope frame to where an attack shows up in it
        (the onset frames are 1024 samples long; calibrated with synthetic beats). */
    double envelopeLatencySeconds (double sampleRate) { return 780.0 / sampleRate; }

    /** Strength of one frequency in the envelope (Goertzel). Unlike comparing the
        envelope with a shifted copy, this is exact for fractional periods. */
    double magnitudeAt (const std::vector<float>& e, double framesPerSecond, double hz)
    {
        const auto w = juce::MathConstants<double>::twoPi * hz / framesPerSecond;
        const auto coeff = 2.0 * std::cos (w);
        double s1 = 0.0, s2 = 0.0;

        for (auto x : e)
        {
            const auto s = x + coeff * s1 - s2;
            s2 = s1;
            s1 = s;
        }

        const auto power = s1 * s1 + s2 * s2 - coeff * s1 * s2;
        return std::sqrt (juce::jmax (0.0, power)) / (double) e.size();
    }

    /** Where the kicks fall within the beat, in seconds (0 .. one beat of average length)
        after the beats of `grid`, whose phase does not matter.

        The low band (below ~120 Hz, filtered forwards and backwards so nothing is
        delayed) is turned into an attack-strength curve, which is folded over every
        beat of the track at the exact tempo. Kicks hit at the same place in every beat
        and are the strongest low-end attacks, so they make the highest peak of the
        folded curve; bass lines between the kicks spread out or stay lower. */
    double kickPhase (const float* mono, int numSamples, double sampleRate, const TempoMap& grid,
                      double* halfBeatLevel = nullptr)
    {
        const auto bpm = grid.averageBpm (numSamples / sampleRate);
        if (bpm <= 0.0 || numSamples < (int) sampleRate)
            return -1.0;

        // Zero-phase 4th-order low-pass at 120 Hz.
        std::vector<float> low (mono, mono + numSamples);
        auto coefficients = juce::dsp::IIR::Coefficients<float>::makeLowPass (sampleRate, 120.0f);

        for (int pass = 0; pass < 2; ++pass)
        {
            juce::dsp::IIR::Filter<float> a, b;
            a.coefficients = coefficients;
            b.coefficients = coefficients;
            for (auto& x : low) x = b.processSample (a.processSample (x));
            std::reverse (low.begin(), low.end());
        }

        // Energy in 6 ms windows centred on each frame, one frame every 32 samples.
        constexpr int hop = 32, window = 256;
        const auto frames = numSamples / hop;
        std::vector<double> cumulative ((size_t) numSamples + 1, 0.0);
        for (int i = 0; i < numSamples; ++i)
            cumulative[(size_t) i + 1] = cumulative[(size_t) i] + (double) low[(size_t) i] * low[(size_t) i];

        std::vector<float> logEnergy ((size_t) frames);
        for (int f = 0; f < frames; ++f)
        {
            const auto centre = f * hop;
            const auto from = juce::jlimit (0, numSamples, centre - window / 2);
            const auto to   = juce::jlimit (0, numSamples, centre + window / 2);
            logEnergy[(size_t) f] = (float) std::log (1.0e-9 + (cumulative[(size_t) to] - cumulative[(size_t) from]) / window);
        }

        // Fold both the energy level and its rise (attack strength) over the beat.
        const auto framesPerSecond = sampleRate / hop;
        const auto period = 60.0 / bpm;
        const auto bins = juce::jmax (8, (int) std::round (period * framesPerSecond));
        std::vector<double> level ((size_t) bins, 0.0), attack ((size_t) bins, 0.0);
        std::vector<int> counts ((size_t) bins, 0);
        constexpr int span = 4; // ~3 ms

        const auto binOf = [&] (double seconds)
        {
            const auto beat = grid.beatAt (seconds);
            const auto phase = beat - std::floor (beat);
            return juce::jlimit (0, bins - 1, (int) (phase * bins));
        };

        for (int f = span; f < frames; ++f)
        {
            const auto b = binOf (f / framesPerSecond);
            level[(size_t) b] += logEnergy[(size_t) f];
            ++counts[(size_t) b];

            if (const auto rise = logEnergy[(size_t) f] - logEnergy[(size_t) (f - span)]; rise > 0.0f)
                attack[(size_t) binOf ((f - span * 0.5) / framesPerSecond)] += rise;
        }

        for (int b = 0; b < bins; ++b)
            level[(size_t) b] /= juce::jmax (1, counts[(size_t) b]);

        const auto smoothCircular = [bins] (const std::vector<double>& v, int radius)
        {
            std::vector<double> out ((size_t) bins, 0.0);
            for (int i = 0; i < bins; ++i)
                for (int k = -radius; k <= radius; ++k)
                    out[(size_t) i] += v[(size_t) ((i + k + bins) % bins)] * std::exp (-0.5 * k * k / (radius * radius / 4.0 + 0.25));
            return out;
        };

        // 1. The kick body: where the low end is loudest on average. In techno the bass
        //    is often ducked by the kick (sidechain) and swells between kicks, so its
        //    *attacks* can sit off the beat, but the loudest low end is the kick.
        const auto smoothLevel = smoothCircular (level, 6);
        const auto body = (int) (std::max_element (smoothLevel.begin(), smoothLevel.end()) - smoothLevel.begin());

        // How much quieter the low end is half a beat later (natural log of energy): near
        // 0 when kicks also fall between the beats.
        if (halfBeatLevel != nullptr)
            *halfBeatLevel = smoothLevel[(size_t) body] - smoothLevel[(size_t) ((body + bins / 2) % bins)];

        // 2. The kick starts at the strongest attack in the 80 ms before its body.
        const auto smoothAttack = smoothCircular (attack, 2);
        const auto lookBack = juce::jmax (1, (int) std::round (0.080 * framesPerSecond));
        auto bestBin = body;
        auto bestAttack = -1.0;

        for (int k = 0; k <= lookBack; ++k)
        {
            const auto b = (body - k + bins) % bins;
            if (smoothAttack[(size_t) b] > bestAttack)
            {
                bestAttack = smoothAttack[(size_t) b];
                bestBin = b;
            }
        }

        auto result = (bestBin + 0.5) / bins * period + kickLatencySeconds;
        return std::fmod (std::fmod (result, period) + period, period);
    }

    /** A beat at `bpm` puts energy at its frequency and its multiples. Summing the
        harmonics (weighted 1/k) makes the true tempo beat its half and double. */
    double periodicity (const std::vector<float>& envelope, double framesPerSecond, double bpm)
    {
        const auto hz = bpm / 60.0;
        double sum = 0.0;

        for (int k = 1; k <= 4; ++k)
            sum += magnitudeAt (envelope, framesPerSecond, hz * k) / k;

        return sum;
    }

    /** Periodicity with a mild preference for usual dance tempos (log-Gaussian around
        128 BPM). Only used to pick the tempo region: it would bias the exact value. */
    double tempoScore (const std::vector<float>& envelope, double framesPerSecond, double bpm)
    {
        const auto octaves = std::log2 (bpm / 128.0) / 0.9;
        return periodicity (envelope, framesPerSecond, bpm) * std::exp (-0.5 * octaves * octaves);
    }

    /** How strong the onsets are, on average, at one place in the beat (`phase`, 0..1): the
        strongest envelope value within ~12 ms of each beat, or (peak = false) the value
        right there. */
    double onsetStrengthAt (const std::vector<float>& envelope, double fps, double sampleRate,
                            const TempoMap& grid, double phase, bool peak = true)
    {
        const auto latency = envelopeLatencySeconds (sampleRate);
        double sum = 0.0;
        int count = 0;

        for (auto beat = std::ceil (grid.beatAt (0.0) - phase - 1.0e-9) + phase; ; beat += 1.0)
        {
            const auto t = grid.timeOfBeat (beat);
            const auto position = (t - latency) * fps;
            const auto centre = (int) std::floor (position);
            if (centre + 1 >= (int) envelope.size())
                break;

            if (peak)
            {
                float best = 0.0f;
                for (int f = centre - 2; f <= centre + 2; ++f)
                    if (f >= 0 && f < (int) envelope.size())
                        best = juce::jmax (best, envelope[(size_t) f]);
                sum += best;
            }
            else if (centre >= 0)
            {
                const auto frac = (float) (position - centre);
                sum += envelope[(size_t) centre] * (1.0f - frac) + envelope[(size_t) centre + 1] * frac;
            }
            ++count;
        }

        return count > 0 ? sum / count : 0.0;
    }


    //== Variable tempo ===========================================================
    // When a track counts as having a variable tempo (calibrated on the analysis bench and
    // on real recordings, see docs/ANALYSIS.md). In doubt the grid stays fixed.
    constexpr double minDeviationSeconds = 0.030, maxJitterSeconds = 0.020, minClearness = 1.0;

    struct TrackedBeat { double seconds = 0.0, weight = 0.0; };

    /** The tempo through the track, one value every `hopSeconds`: the periodicity of the
        onsets in windows of 10 s, and the most likely path through them (Viterbi). Small
        changes from one window to the next cost little; a jump costs a fixed amount, so it
        needs several windows that agree. */
    std::vector<double> tempoCurve (const std::vector<float>& envelope, double fps, double centreBpm, double hopSeconds)
    {
        // From 23 % slower to 30 % faster, in 0.5 % steps: half and double are left out.
        constexpr double stepRatio = 1.005;
        std::vector<double> tempos;
        for (auto bpm = centreBpm * 0.77; bpm <= centreBpm * 1.30; bpm *= stepRatio)
            tempos.push_back (bpm);

        // The envelope at about 57 frames a second is enough for the tempo.
        const auto reduce = juce::jmax (1, (int) (fps / 57.0));
        const auto rate = fps / reduce;
        std::vector<float> coarse (envelope.size() / (size_t) reduce);
        for (size_t i = 0; i < coarse.size(); ++i)
            for (int k = 0; k < reduce; ++k)
                coarse[i] += envelope[i * (size_t) reduce + (size_t) k];

        const auto half = (int) (5.0 * rate);
        const auto length = 2 * half;
        std::vector<float> hann ((size_t) length);
        for (int i = 0; i < length; ++i)
            hann[(size_t) i] = 0.5f - 0.5f * (float) std::cos (juce::MathConstants<double>::twoPi * (i + 0.5) / length);

        const auto steps = (int) (coarse.size() / rate / hopSeconds) + 1;
        const auto n = tempos.size();
        std::vector<std::vector<float>> score ((size_t) steps, std::vector<float> (n, 0.0f));
        std::vector<float> level ((size_t) steps, 0.0f), window ((size_t) length);

        for (int s = 0; s < steps; ++s)
        {
            const auto centre = (int) (s * hopSeconds * rate);
            double sum = 0.0;
            for (int i = 0; i < length; ++i)
            {
                const auto j = centre - half + i;
                window[(size_t) i] = j >= 0 && j < (int) coarse.size() ? coarse[(size_t) j] * hann[(size_t) i] : 0.0f;
                sum += window[(size_t) i];
            }
            const auto mean = (float) (sum / juce::jmax (1, length)) * 2.0f;
            for (int i = 0; i < length; ++i)
                window[(size_t) i] -= mean * hann[(size_t) i];

            for (size_t t = 0; t < n; ++t)
                score[(size_t) s][t] = (float) periodicity (window, rate, tempos[t]);
            level[(size_t) s] = *std::max_element (score[(size_t) s].begin(), score[(size_t) s].end());
        }

        // Quiet windows (a break without drums) weigh less against the changes.
        auto sorted = level;
        std::sort (sorted.begin(), sorted.end());
        const auto typical = juce::jmax (1.0e-9f, sorted[sorted.size() / 2]);
        for (int s = 0; s < steps; ++s)
            for (auto& v : score[(size_t) s])
                v /= juce::jmax (typical * 0.5f, level[(size_t) s]);

        constexpr float drift = 0.02f, jump = 1.2f;
        std::vector<std::vector<int>> from ((size_t) steps, std::vector<int> (n, 0));
        auto best = score[0];
        for (int s = 1; s < steps; ++s)
        {
            const auto top = (int) (std::max_element (best.begin(), best.end()) - best.begin());
            std::vector<float> next (n);
            for (int t = 0; t < (int) n; ++t)
            {
                auto value = best[(size_t) top] - jump;
                auto source = top;
                for (int d = -7; d <= 7; ++d)
                    if (const auto k = t + d; k >= 0 && k < (int) n && best[(size_t) k] - drift * (float) (d * d) > value)
                    {
                        value = best[(size_t) k] - drift * (float) (d * d);
                        source = k;
                    }
                next[(size_t) t] = value + score[(size_t) s][(size_t) t];
                from[(size_t) s][(size_t) t] = source;
            }
            best = std::move (next);
        }

        std::vector<double> curve ((size_t) steps);
        auto t = (int) (std::max_element (best.begin(), best.end()) - best.begin());
        for (int s = steps; --s >= 0;)
        {
            curve[(size_t) s] = tempos[(size_t) t];
            t = from[(size_t) s][(size_t) t];
        }
        return curve;
    }

    /** Every beat of the track, following the tempo curve (Ellis' dynamic programming beat
        tracker, with the expected beat length changing along the way). */
    std::vector<TrackedBeat> trackBeats (const std::vector<float>& envelope, double fps, double latencySeconds, double centreBpm)
    {
        constexpr double hopSeconds = 1.0;
        const auto curve = tempoCurve (envelope, fps, centreBpm, hopSeconds);
        const auto frames = (int) envelope.size();

        double square = 0.0;
        for (auto x : envelope) square += (double) x * x;
        const auto scale = (float) (1.0 / juce::jmax (1.0e-9, std::sqrt (square / frames)));

        const auto periodAt = [&] (int frame)
        {
            const auto x = frame / fps / hopSeconds;
            const auto i = juce::jlimit (0, (int) curve.size() - 1, (int) std::round (x));
            return 60.0 / curve[(size_t) i] * fps;
        };

        constexpr float tightness = 400.0f;
        std::vector<float> total ((size_t) frames, 0.0f);
        std::vector<int> previous ((size_t) frames, -1);
        for (int f = 0; f < frames; ++f)
        {
            const auto period = periodAt (f);
            auto best = 0.0f;
            auto source = -1;
            const auto last = f - (int) std::round (period * 0.8);
            for (int p = juce::jmax (0, f - (int) std::round (period * 1.25)); p <= last; ++p)
            {
                const auto r = (float) std::log ((f - p) / period);
                const auto value = total[(size_t) p] - tightness * r * r;
                if (source < 0 || value > best) { best = value; source = p; }
            }
            total[(size_t) f] = juce::jmin (12.0f, envelope[(size_t) f] * scale) + (source >= 0 ? best : 0.0f);
            previous[(size_t) f] = source;
        }

        auto end = frames - 1;
        for (int f = juce::jmax (0, frames - (int) (periodAt (frames - 1) * 1.2)); f < frames; ++f)
            if (total[(size_t) f] > total[(size_t) end])
                end = f;

        std::vector<TrackedBeat> beats;
        for (auto f = end; f >= 0; f = previous[(size_t) f])
        {
            // The top of the onset near the beat, between frames.
            auto peak = f;
            for (int k = juce::jmax (1, f - 3); k <= juce::jmin (frames - 2, f + 3); ++k)
                if (envelope[(size_t) k] > envelope[(size_t) peak])
                    peak = k;

            auto offset = 0.0;
            if (peak > 0 && peak + 1 < frames)
            {
                const auto a = envelope[(size_t) peak - 1], b = envelope[(size_t) peak], c = envelope[(size_t) peak + 1];
                if (const auto d = a - 2.0f * b + c; d < 0.0f)
                    offset = juce::jlimit (-0.5, 0.5, 0.5 * (a - c) / d);
            }
            beats.push_back ({ (peak + offset) / fps + latencySeconds, (double) juce::jmin (4.0f, envelope[(size_t) peak] * scale) });
        }
        std::reverse (beats.begin(), beats.end());
        return beats;
    }

    /** Weighted straight line through some beats: time = a + b * index. */
    struct Line { double a = 0.0, b = 0.0; double at (double x) const { return a + b * x; } };

    template <typename Weight>
    Line fitLine (const std::vector<TrackedBeat>& beats, int from, int to, Weight weightOf)
    {
        double w = 0, x = 0, y = 0;
        for (int i = from; i < to; ++i) { const auto k = weightOf (i); w += k; x += k * i; y += k * beats[(size_t) i].seconds; }
        if (w <= 0.0) return {};
        x /= w; y /= w;
        double xx = 0, xy = 0;
        for (int i = from; i < to; ++i)
        {
            const auto k = weightOf (i), dx = i - x;
            xx += k * dx * dx;
            xy += k * dx * (beats[(size_t) i].seconds - y);
        }
        const auto slope = xx > 0.0 ? xy / xx : 0.0;
        return { y - slope * x, slope };
    }

    /** Whether the beats of a track fit one tempo from end to end. The tracker slips by half
        or a quarter of a beat in breaks and where the drums change, and catches up with a
        burst of another tempo that is not in the music, so where a beat falls is compared
        by quarters of a beat. A stretch that really goes at another tempo is told apart by
        its length. */
    bool keepsOneTempo (const std::vector<TrackedBeat>& beats, const std::vector<double>& smooth,
                        const std::vector<double>& strength)
    {
        constexpr double binSeconds = 0.005, reachSeconds = 0.015, minShare = 0.62,
                         sameTempo = 0.003, minSame = 0.66, otherTempo = 0.015;
        constexpr int side = 8, minOtherBeats = 24;

        const auto n = (int) beats.size();
        std::vector<double> lengths ((size_t) n - 1);
        for (int i = 0; i + 1 < n; ++i)
            lengths[(size_t) i] = smooth[(size_t) i + 1] - smooth[(size_t) i];
        std::nth_element (lengths.begin(), lengths.begin() + n / 2, lengths.end());
        const auto typical = lengths[(size_t) n / 2];
        if (typical < 0.1)
            return false;

        auto total = 0.0;
        for (const auto& b : beats)
            total += b.weight;

        // The tempo that gathers most onsets within 15 ms of the same place.
        auto mostGathered = 0.0, period = typical, place = 0.0;
        std::vector<double> bins;
        for (int step = -600; step <= 600; ++step)
        {
            const auto candidate = typical * (1.0 + step * 1.0e-5), quarter = candidate / 4.0;
            const auto count = (int) (quarter / binSeconds);
            bins.assign ((size_t) count, 0.0);
            for (const auto& b : beats)
            {
                const auto turns = b.seconds / quarter;
                bins[(size_t) juce::jlimit (0, count - 1, (int) ((turns - std::floor (turns)) * count))] += b.weight;
            }

            const auto width = juce::jmin (count, (int) std::round (2.0 * reachSeconds / binSeconds));
            for (int from = 0; from < count; ++from)
            {
                auto gathered = 0.0;
                for (int k = 0; k < width; ++k)
                    gathered += bins[(size_t) ((from + k) % count)];
                if (gathered > mostGathered) { mostGathered = gathered; period = candidate; place = (from + width * 0.5) / count; }
            }
        }
        if (mostGathered < minShare * total)
            return false;

        // Most clear beats go at that very tempo, which a drummer or a slow drift doesn't
        // hold, and no long clear stretch goes at another: that is a real change. Only onsets
        // off the grid count there, since a dotted rhythm reads as 5/4 of the tempo on it.
        int clear = 0, same = 0, run = 0;
        for (int i = side; i + side < n; ++i)
        {
            if (strength[(size_t) i] <= 1.0)
                continue;
            const auto local = (smooth[(size_t) (i + side)] - smooth[(size_t) (i - side)]) / (2.0 * side);
            const auto off = std::abs (local / period - 1.0);
            ++clear;
            same += off < sameTempo;
            const auto turns = beats[(size_t) i].seconds / (period / 4.0) - place;
            const auto offGrid = beats[(size_t) i].weight > 1.0
                                 && std::abs (turns - std::round (turns)) * period / 4.0 > reachSeconds;
            run = off <= otherTempo ? 0 : offGrid ? run + 1 : run;
            if (run >= minOtherBeats)
                return false;
        }
        return same >= minSame * clear;
    }

    /** Markers for tracked beats, as few as follow them closely; one marker or none when
        the track keeps a steady tempo or its beat is not clear enough to say. */
    TempoMap mapFrom (const std::vector<TrackedBeat>& beats)
    {
        const auto n = (int) beats.size();
        if (n < 48)
            return {};

        // Each beat smoothed with its neighbours: what is left is the tempo, not how the
        // drummer places each hit. Beats without an onset hardly count.
        constexpr int reach = 8;
        std::vector<double> smooth ((size_t) n), strength ((size_t) n);
        for (int i = 0; i < n; ++i)
        {
            const auto fit = [&] (int from, int to, double& spread)
            {
                from = juce::jmax (0, from);
                to = juce::jmin (n, to);
                std::vector<double> residual ((size_t) (to - from), 0.0);
                Line line;
                const auto weightOf = [&] (int k)
                {
                    const auto d = std::abs (k - i) / (reach + 1.0);
                    const auto near = std::pow (1.0 - d * d * d, 3.0);
                    const auto off = residual[(size_t) (k - from)] / 0.030; // Cauchy: outliers count less
                    return near * (0.02 + beats[(size_t) k].weight) / (1.0 + off * off);
                };
                for (int pass = 0; pass < 2; ++pass)
                {
                    line = fitLine (beats, from, to, weightOf);
                    for (int k = from; k < to; ++k)
                        residual[(size_t) (k - from)] = beats[(size_t) k].seconds - line.at (k);
                }
                double sum = 0.0, total = 0.0;
                for (int k = from; k < to; ++k)
                {
                    const auto w = 0.02 + beats[(size_t) k].weight;
                    sum += w * std::abs (residual[(size_t) (k - from)]);
                    total += w;
                }
                spread = sum / total;
                return line.at (i);
            };

            // Next to a sudden change, the beats on this side of it say where this one is:
            // the window that fits clearly better than the centred one.
            double centred = 0.0, before = 0.0, after = 0.0;
            smooth[(size_t) i] = fit (i - reach, i + reach + 1, centred);
            if (centred > 0.012 && i >= reach && i + reach < n)
            {
                const auto left = fit (i - reach, i + 1, before), right = fit (i, i + reach + 1, after);
                if (juce::jmin (before, after) < centred * 0.5)
                    smooth[(size_t) i] = before < after ? left : right;
            }

            const auto from = juce::jmax (0, i - reach), to = juce::jmin (n, i + reach + 1);
            for (int k = from; k < to; ++k)
                strength[(size_t) i] += beats[(size_t) k].weight / (to - from);
        }

        // Steady or not: how far the beats get from the best straight line, where there are
        // clear onsets, for at least four bars in all.
        const auto whole = fitLine (beats, 0, n, [&] (int k) { return 0.02 + beats[(size_t) k].weight; });
        std::vector<double> away;
        for (int i = 0; i < n; ++i)
            if (strength[(size_t) i] > 1.0)
                away.push_back (std::abs (smooth[(size_t) i] - whole.at (i)));
        if (away.size() < 32)
            return {};
        std::sort (away.begin(), away.end());
        const auto deviation = away[away.size() - 16];

        double jitter = 0.0, clear = 0.0;
        for (int i = 0; i < n; ++i)
        {
            jitter += beats[(size_t) i].weight * std::abs (beats[(size_t) i].seconds - smooth[(size_t) i]);
            clear += beats[(size_t) i].weight;
        }
        jitter /= juce::jmax (1.0e-9, clear);
        clear /= n;

        if (deviation < minDeviationSeconds || jitter > maxJitterSeconds || clear < minClearness)
            return {};
        if (keepsOneTempo (beats, smooth, strength))
            return {};

        // Knots where straight stretches between them stay within the tolerance.
        std::vector<int> knots { 0, n - 1 };
        constexpr double tolerance = 0.010;
        for (;;)
        {
            std::vector<int> added;
            for (size_t k = 0; k + 1 < knots.size(); ++k)
            {
                const auto a = knots[k], b = knots[k + 1];
                auto worst = tolerance;
                auto where = -1;
                for (int i = a + 4; i <= b - 4; ++i)
                {
                    const auto t = (i - a) / (double) (b - a);
                    const auto off = std::abs (smooth[(size_t) i] - (smooth[(size_t) a] * (1.0 - t) + smooth[(size_t) b] * t));
                    if (off > worst) { worst = off; where = i; }
                }
                if (where > 0)
                    added.push_back (where);
            }
            if (added.empty())
                break;
            knots.insert (knots.end(), added.begin(), added.end());
            std::sort (knots.begin(), knots.end());
        }

        std::vector<TempoMap::Marker> markers;
        for (size_t k = 0; k < knots.size(); ++k)
        {
            const auto a = knots[k == knots.size() - 1 ? k - 1 : k], b = knots[k == knots.size() - 1 ? k : k + 1];
            markers.push_back ({ smooth[(size_t) knots[k]], (b - a) * 60.0 / (smooth[(size_t) b] - smooth[(size_t) a]), 0, 0 });
        }
        return TempoMap (std::move (markers));
    }

    double gridAt (const float* mono, int numSamples, double sampleRate, double bpm,
                   const std::vector<float>& envelope, double fps);
    double beatPhaseOf (const float* mono, int numSamples, double sampleRate, const TempoMap& grid,
                        const std::vector<float>& envelope, double fps);

    //== Key profiles ============================================================
    constexpr double minBpm = 70.0, maxBpm = 180.0;

    // Temperley's key profiles (Kostka-Payne corpus, "Music and Probability", 2007). On the
    // analysis bench they found the exact key in 60% of the tracks against 49% for the
    // Krumhansl-Kessler profiles used before (see docs/ANALYSIS.md).
    constexpr double majorProfile[12] { 5.0, 2.0, 3.5, 2.0, 4.5, 4.0, 2.0, 4.5, 2.0, 3.5, 1.5, 4.0 };
    constexpr double minorProfile[12] { 5.0, 2.0, 3.5, 4.5, 2.0, 4.0, 2.0, 4.5, 3.5, 2.0, 1.5, 4.0 };

    double pearson (const double* a, const double* b)
    {
        double ma = 0, mb = 0;
        for (int i = 0; i < 12; ++i) { ma += a[i]; mb += b[i]; }
        ma /= 12; mb /= 12;

        double num = 0, da = 0, db = 0;
        for (int i = 0; i < 12; ++i)
        {
            num += (a[i] - ma) * (b[i] - mb);
            da  += (a[i] - ma) * (a[i] - ma);
            db  += (b[i] - mb) * (b[i] - mb);
        }

        return da > 0 && db > 0 ? num / std::sqrt (da * db) : 0.0;
    }
}

namespace
{
    TempoMap findTempoMap (const float* mono, int numSamples, double sampleRate, double bpm,
                           std::vector<float> envelope, double fps)
    {
        if (bpm <= 0.0 || envelope.size() < (size_t) (fps * 30.0))
            return {};

        const auto beats = trackBeats (envelope, fps, envelopeLatencySeconds (sampleRate), bpm);
        auto map = mapFrom (beats);
        if (! map.isVariable())
            return {};

        // Which part of the beat the tracker locked onto: it can settle on the off-beats.
        auto shift = beatPhaseOf (mono, numSamples, sampleRate, map, envelope, fps);
        if (shift < 0.0)
            return {};
        if (shift > 0.5)
            shift -= 1.0;

        auto moved = map.getMarkers();
        for (auto& m : moved)
            m.seconds = map.timeOfBeat ((double) m.beat + shift);

        const TempoMap onBeat (moved);
        moved = onBeat.getMarkers();
        const auto downbeat = TrackAnalyzer::downbeatOffset (mono, numSamples, sampleRate, onBeat);
        for (auto& m : moved)
            m.beatInBar = (int) (((m.beat - downbeat) % 4 + 4) % 4);
        return TempoMap (std::move (moved));
    }
}

namespace
{
TrackAnalyzer::Tempo tempoFrom (const float* mono, int numSamples, double sampleRate,
                                const std::vector<styles::BpmRange>& expected, double& fps, std::vector<float>& envelope)
{
    onsetEnvelopes (mono, numSamples, sampleRate, fps, envelope);

    if (envelope.size() < (size_t) (fps * 8.0)) // need a few seconds
        return {};

    double best = 0.0, bestScore = 0.0;

    // Usual DJ range: faster or slower tracks are shown at double or half tempo.
    for (double bpm = minBpm; bpm <= maxBpm; bpm += 0.1)
    {
        const auto score = tempoScore (envelope, fps, bpm);
        if (score > bestScore) { bestScore = score; best = bpm; }
    }

    if (best <= 0.0)
        return {};

    // The genre's typical tempo settles half or double readings, as AlbumWall-DJ does.
    // Done here rather than on the result so that the grid is found at the right tempo.
    best = styles::correctOctave (best, expected).bpm;

    // Refine around the chosen region using periodicity alone, then interpolate between
    // the grid steps (parabola through the best step and its neighbours). Over a whole
    // track the peak is sharp enough to give the tempo within about 0.01 BPM.
    //
    // (An earlier version also tracked how the beat phase drifts through the track. On
    // the analysis bench that made things worse: when the bass line or the drums change
    // between sections, the phase jumps and the drift is misread. See docs/ANALYSIS.md.)
    constexpr double step = 0.005;
    const auto centre = best;
    std::vector<double> scores;
    std::vector<double> tempos;
    for (double bpm = centre - 1.5; bpm <= centre + 1.5; bpm += step)
    {
        tempos.push_back (bpm);
        scores.push_back (periodicity (envelope, fps, bpm));
    }

    const auto peak = (size_t) (std::max_element (scores.begin(), scores.end()) - scores.begin());
    best = tempos[peak];
    if (peak > 0 && peak + 1 < scores.size())
    {
        const auto a = scores[peak - 1], b = scores[peak], c = scores[peak + 1];
        const auto denominator = a - 2.0 * b + c;
        if (denominator < 0.0)
            best += step * juce::jlimit (-0.5, 0.5, 0.5 * (a - c) / denominator);
    }

    // Most electronic music has a whole-number tempo: snap when within 0.03 BPM.
    if (std::abs (best - std::round (best)) < 0.03)
        best = std::round (best);

    TrackAnalyzer::Tempo tempo;
    tempo.bpm = std::round (best * 1000.0) / 1000.0;

    tempo.firstBeat = gridAt (mono, numSamples, sampleRate, tempo.bpm, envelope, fps);
    return tempo;
}
}

TrackAnalyzer::Tempo TrackAnalyzer::detectTempo (const float* mono, int numSamples, double sampleRate,
                                                 const std::vector<styles::BpmRange>& expected)
{
    double fps = 0.0;
    std::vector<float> envelope;
    return tempoFrom (mono, numSamples, sampleRate, expected, fps, envelope);
}

TempoMap TrackAnalyzer::detectTempoMap (const float* mono, int numSamples, double sampleRate, double bpm)
{
    double fps = 0.0;
    std::vector<float> envelope;
    onsetEnvelopes (mono, numSamples, sampleRate, fps, envelope);
    return findTempoMap (mono, numSamples, sampleRate, bpm, std::move (envelope), fps);
}

TrackAnalyzer::Grids TrackAnalyzer::detectGrids (const float* mono, int numSamples, double sampleRate,
                                                 const std::vector<styles::BpmRange>& expected, double givenBpm)
{
    double fps = 0.0;
    std::vector<float> envelope;
    Grids result;
    result.tempo = tempoFrom (mono, numSamples, sampleRate, expected, fps, envelope);
    if (envelope.empty())
        return result;

    // Around the BPM given when there is one, which settles half and double.
    result.map = findTempoMap (mono, numSamples, sampleRate, givenBpm > 0.0 ? givenBpm : result.tempo.bpm, envelope, fps);
    if (result.map.isVariable())
        result.tempo = { result.map.averageBpm (numSamples / sampleRate), result.map.firstDownbeat() };
    else if (givenBpm > 0.0 && std::abs (givenBpm - result.tempo.bpm) > 0.5)
        result.givenBpmFirstBeat = gridAt (mono, numSamples, sampleRate, givenBpm, envelope, fps);
    return result;
}

double TrackAnalyzer::detectGrid (const float* mono, int numSamples, double sampleRate, double bpm)
{
    double fps = 0.0;
    std::vector<float> envelope;
    onsetEnvelopes (mono, numSamples, sampleRate, fps, envelope);
    return gridAt (mono, numSamples, sampleRate, bpm, envelope, fps);
}

namespace
{
    /** Where the beats fall between those of `grid` (0 .. 1 beat after each), -1 = unknown. */
    double beatPhaseOf (const float* mono, int numSamples, double sampleRate, const TempoMap& grid,
                        const std::vector<float>& envelope, double fps)
    {
        const auto period = 60.0 / grid.averageBpm (numSamples / sampleRate);
        double halfBeat = 0.0;
        auto phase = kickPhase (mono, numSamples, sampleRate, grid, &halfBeat) / period;
        if (phase < 0.0)
            return -1.0;

        if (! envelope.empty())
        {
            // When the onsets over the whole band hardly ever line up with the kick phase,
            // the low end misled it (a bass note longer than the kick): the beat is where
            // the onsets line up best within a quarter beat (further away is the offbeat,
            // where open hi-hats are often the strongest onsets).
            const auto atKick = onsetStrengthAt (envelope, fps, sampleRate, grid, phase, false);
            double best = phase, bestStrength = atKick;
            for (double d = -0.25; d <= 0.25; d += 0.001 / period)
            {
                const auto p = std::fmod (phase + d + 1.0, 1.0);
                if (const auto v = onsetStrengthAt (envelope, fps, sampleRate, grid, p, false); v > bestStrength)
                {
                    bestStrength = v;
                    best = p;
                }
            }
            if (atKick < 0.25 * bestStrength)
                phase = best;

            // Kicks on and between the beats (drum & bass: beat 1 and the "and" of 3)
            // leave the low end about as loud half a beat later. The beat is where the
            // onsets are stronger overall: snares and claps sit on the beat too.
            // (Calibrated on the analysis bench: drum & bass and dubstep stay below 8.5,
            // four-to-the-floor styles above 9.)
            const auto other = std::fmod (phase + 0.5, 1.0);
            if (halfBeat < 8.5
                 && onsetStrengthAt (envelope, fps, sampleRate, grid, other)
                      > 1.2 * onsetStrengthAt (envelope, fps, sampleRate, grid, phase))
                phase = other;
        }

        return phase;
    }

    /** The grid at a tempo: the kicks give the place in the beat, the downbeat which
        beat of four starts the bar. */
    double gridAt (const float* mono, int numSamples, double sampleRate, double bpm,
                   const std::vector<float>& envelope, double fps)
    {
        if (bpm <= 0.0)
            return -1.0;

        const auto period = 60.0 / bpm;
        const auto phase = beatPhaseOf (mono, numSamples, sampleRate, TempoMap::fixed (bpm, 0.0), envelope, fps) * period;
        return phase < 0.0 ? -1.0 : phase + TrackAnalyzer::downbeatOffset (mono, numSamples, sampleRate, bpm, phase) * period;
    }
}

int TrackAnalyzer::downbeatOffset (const float* mono, int numSamples, double sampleRate, double bpm, double beatPhase)
{
    return downbeatOffset (mono, numSamples, sampleRate, TempoMap::fixed (bpm, beatPhase));
}

int TrackAnalyzer::downbeatOffset (const float* mono, int numSamples, double sampleRate, const TempoMap& map)
{
    if (map.isEmpty())
        return 0;

    // One spectrum every ~23 ms (2048-sample frames at 44.1 kHz). Each frame counts for
    // the beat its centre falls in; per beat: the pitch-class profile (65 Hz - 2 kHz),
    // the overall and low-end energy, and the energy above 2 kHz (snares, claps).
    constexpr int order = 11, fftSize = 1 << order, hop = fftSize / 2;
    const auto beats = (int) std::floor (map.beatAt (numSamples / sampleRate));
    if (beats < 16)
        return 0;

    juce::dsp::FFT fft (order);
    juce::dsp::WindowingFunction<float> window (fftSize, juce::dsp::WindowingFunction<float>::hann);
    std::vector<float> buffer (fftSize * 2);

    std::vector<int> pitchClassOfBin (fftSize / 2 + 1, -1);
    const auto binHz = sampleRate / fftSize;
    for (int b = 1; b <= fftSize / 2; ++b)
        if (const auto hz = b * binHz; hz >= 65.0 && hz <= 2100.0)
            pitchClassOfBin[(size_t) b] = ((int) std::round (69.0 + 12.0 * std::log2 (hz / 440.0)) % 12 + 12) % 12;

    struct Beat { std::array<double, 12> chroma {}; double energy = 0.0, low = 0.0, high = 0.0; int frames = 0; };
    std::vector<Beat> perBeat ((size_t) beats);

    for (int start = 0; start + fftSize <= numSamples; start += hop)
    {
        const auto centre = (start + fftSize / 2) / sampleRate;
        const auto index = (int) std::floor (map.beatAt (centre));
        if (index < 0 || index >= beats)
            continue;

        std::fill (buffer.begin(), buffer.end(), 0.0f);
        std::copy (mono + start, mono + start + fftSize, buffer.begin());
        window.multiplyWithWindowingTable (buffer.data(), fftSize);
        fft.performFrequencyOnlyForwardTransform (buffer.data(), true);

        auto& beat = perBeat[(size_t) index];
        for (int b = 1; b <= fftSize / 2; ++b)
        {
            const auto power = (double) buffer[(size_t) b] * buffer[(size_t) b];
            beat.energy += power;
            if (b * binHz < 150.0)          beat.low += power;
            else if (b * binHz > 2000.0)    beat.high += power;
            if (const auto pc = pitchClassOfBin[(size_t) b]; pc >= 0)
                beat.chroma[(size_t) pc] += buffer[(size_t) b];
        }
        ++beat.frames;
    }

    // Changes from one beat to the next. A beat with no sound is left out.
    double peakEnergy = 0.0;
    for (auto& beat : perBeat)
    {
        if (beat.frames > 0)
        {
            beat.energy /= beat.frames;
            beat.low /= beat.frames;
            beat.high /= beat.frames;
        }
        peakEnergy = juce::jmax (peakEnergy, beat.energy);
    }

    if (peakEnergy <= 0.0)
        return 0;

    const auto audible = [&] (const Beat& b) { return b.frames > 0 && b.energy > peakEnergy * 1.0e-4; };
    const auto cosine = [] (const std::array<double, 12>& a, const std::array<double, 12>& b)
    {
        double ab = 0.0, aa = 0.0, bb = 0.0;
        for (size_t i = 0; i < 12; ++i) { ab += a[i] * b[i]; aa += a[i] * a[i]; bb += b[i] * b[i]; }
        return aa > 0.0 && bb > 0.0 ? ab / std::sqrt (aa * bb) : 1.0;
    };
    const auto logOf = [] (double x) { return std::log (x + 1.0e-12); };

    // Each cue, added up per position in the bar (0..3), then compared between the
    // four positions relative to how much it varies from beat to beat.
    std::array<double, 4> harmony {}, rise {}, backbeat {};
    std::vector<double> harmonyValues, riseValues, highValues;

    for (int i = 1; i < beats; ++i)
    {
        const auto& before = perBeat[(size_t) i - 1];
        const auto& now = perBeat[(size_t) i];
        if (! audible (before) || ! audible (now))
            continue;

        const auto change = 1.0 - cosine (before.chroma, now.chroma);
        const auto jump = juce::jmax (0.0, logOf (now.energy) - logOf (before.energy))
                        + juce::jmax (0.0, logOf (now.low) - logOf (before.low));
        harmony[(size_t) (i % 4)] += change;
        rise[(size_t) (i % 4)] += jump;
        harmonyValues.push_back (change);
        riseValues.push_back (jump);
    }

    for (int i = 0; i < beats; ++i)
        if (audible (perBeat[(size_t) i]))
        {
            const auto h = logOf (perBeat[(size_t) i].high);
            backbeat[(size_t) (i % 4)] += h;
            highValues.push_back (h);
        }

    const auto spread = [] (const std::vector<double>& v)
    {
        if (v.size() < 2) return 0.0;
        double mean = 0.0, sq = 0.0;
        for (auto x : v) mean += x;
        mean /= (double) v.size();
        for (auto x : v) sq += (x - mean) * (x - mean);
        return std::sqrt (sq / (double) v.size());
    };

    const auto groups = juce::jmax (1.0, beats / 4.0);
    const auto hs = spread (harmonyValues), rs = spread (riseValues), bs = spread (highValues);

    // Beat 1 and 3 (where a 4/4 bar's backbeat is not) against beats 2 and 4.
    std::array<double, 4> score {};
    for (int c = 0; c < 4; ++c)
    {
        const auto at = [c] (const std::array<double, 4>& v, int k) { return v[(size_t) ((c + k) % 4)]; };
        if (hs > 0.0) score[(size_t) c] += 1.0 * (at (harmony, 0) - (at (harmony, 1) + at (harmony, 2) + at (harmony, 3)) / 3.0) / groups / hs;
        if (rs > 0.0) score[(size_t) c] += 1.0 * (at (rise, 0) - (at (rise, 1) + at (rise, 2) + at (rise, 3)) / 3.0) / groups / rs;
        if (bs > 0.0) score[(size_t) c] += 0.5 * ((at (backbeat, 1) + at (backbeat, 3)) - (at (backbeat, 0) + at (backbeat, 2))) / groups / bs;
    }

    return (int) (std::max_element (score.begin(), score.end()) - score.begin());
}

std::vector<float> TrackAnalyzer::foldedBassProfile (const float* mono, int numSamples, double sampleRate,
                                                    double bpm, double firstBeat, double before)
{
    std::vector<float> low (mono, mono + numSamples);
    auto coefficients = juce::dsp::IIR::Coefficients<float>::makeLowPass (sampleRate, 120.0f);
    for (int pass = 0; pass < 2; ++pass)
    {
        juce::dsp::IIR::Filter<float> a, b;
        a.coefficients = coefficients;
        b.coefficients = coefficients;
        for (auto& x : low) x = b.processSample (a.processSample (x));
        std::reverse (low.begin(), low.end());
    }

    const auto period = 60.0 / bpm;
    const auto bins = (int) (period * 1000.0);
    std::vector<double> sum ((size_t) bins, 0.0);
    std::vector<int> count ((size_t) bins, 0);

    for (int i = 0; i < numSamples; ++i)
    {
        auto phase = std::fmod (i / sampleRate - firstBeat + before + 100.0 * period, period);
        const auto b = juce::jlimit (0, bins - 1, (int) (phase * 1000.0));
        sum[(size_t) b] += (double) low[(size_t) i] * low[(size_t) i];
        ++count[(size_t) b];
    }

    std::vector<float> profile ((size_t) bins);
    for (int b = 0; b < bins; ++b)
        profile[(size_t) b] = (float) (sum[(size_t) b] / juce::jmax (1, count[(size_t) b]));
    return profile;
}

double TrackAnalyzer::detectBpm (const float* mono, int numSamples, double sampleRate)
{
    return detectTempo (mono, numSamples, sampleRate).bpm;
}

TrackAnalyzer::KeyEstimate TrackAnalyzer::estimateKey (const float* mono, int numSamples, double sampleRate)
{
    constexpr int order = 13, fftSize = 1 << order;
    const auto hop = fftSize / 2;

    juce::dsp::FFT fft (order);
    juce::dsp::WindowingFunction<float> window (fftSize, juce::dsp::WindowingFunction<float>::hann);
    std::vector<float> buffer (fftSize * 2);

    // Pitch class of each FFT bin in the useful range, and how much it counts: 1 on a
    // semitone, falling to 0 a quarter-tone away, so bins between two notes count for
    // neither (-1 = ignored).
    std::vector<int> pitchClassOfBin (fftSize / 2 + 1, -1);
    std::vector<float> weightOfBin (fftSize / 2 + 1, 0.0f);
    for (int b = 1; b <= fftSize / 2; ++b)
    {
        const auto frequency = b * sampleRate / fftSize;
        if (frequency >= 65.0 && frequency <= 2100.0)
        {
            const auto midi = 69.0 + 12.0 * std::log2 (frequency / 440.0);
            const auto nearest = std::round (midi);
            const auto weight = 1.0 - 2.0 * std::abs (midi - nearest);
            if (weight > 0.0)
            {
                pitchClassOfBin[(size_t) b] = ((int) nearest % 12 + 12) % 12;
                weightOfBin[(size_t) b] = (float) weight;
            }
        }
    }

    double chroma[12] {};

    for (int start = 0; start + fftSize <= numSamples; start += hop)
    {
        std::fill (buffer.begin(), buffer.end(), 0.0f);
        std::copy (mono + start, mono + start + fftSize, buffer.begin());
        window.multiplyWithWindowingTable (buffer.data(), fftSize);
        fft.performFrequencyOnlyForwardTransform (buffer.data(), true);

        double frame[12] {}, total = 0.0;
        for (int b = 1; b <= fftSize / 2; ++b)
            if (const auto pc = pitchClassOfBin[(size_t) b]; pc >= 0)
            {
                const auto v = (double) buffer[(size_t) b] * weightOfBin[(size_t) b];
                frame[pc] += v;
                total += v;
            }

        // Normalise each frame so loud passages don't dominate.
        if (total > 1.0e-6)
            for (int i = 0; i < 12; ++i)
                chroma[i] += frame[i] / total;
    }

    double best = -2.0, second = -2.0;
    KeyEstimate result;

    for (int tonic = 0; tonic < 12; ++tonic)
    {
        double rotated[12];
        for (int i = 0; i < 12; ++i)
            rotated[i] = chroma[(tonic + i) % 12];

        for (auto major : { true, false })
        {
            const auto r = pearson (rotated, major ? majorProfile : minorProfile);
            if (r > best)
            {
                second = best;
                best = r;
                result.key = MusicalKey::fromPitchClass (tonic, major);
            }
            else if (r > second)
            {
                second = r;
            }
        }
    }

    if (best <= 0.0)
        return {};

    // How far ahead of the runner-up the key is (0.2 of correlation or more = sure).
    result.confidence = juce::jlimit (0.0, 1.0, (best - second) / 0.2);
    return result;
}

MusicalKey TrackAnalyzer::detectKey (const float* mono, int numSamples, double sampleRate)
{
    return estimateKey (mono, numSamples, sampleRate).key;
}

TrackAnalyzer::Audio TrackAnalyzer::decodeMono (const juce::File& file, juce::AudioFormatManager& formats,
                                                const std::atomic<bool>* cancel)
{
    auto reader = TrackRepair::openReader (formats, file); // a repaired copy stands in for a damaged file

    if (reader == nullptr || reader->lengthInSamples <= 0 || reader->sampleRate <= 0)
        return {};

    // Decoded in blocks; at most 15 minutes are analysed.
    const auto length = (int) juce::jmin ((juce::int64) reader->lengthInSamples, (juce::int64) (reader->sampleRate * 900));
    Audio audio { std::vector<float> ((size_t) length), reader->sampleRate };
    juce::AudioBuffer<float> block (2, 65536);

    for (int pos = 0; pos < length; pos += block.getNumSamples())
    {
        if (cancel != nullptr && cancel->load())
            return {};

        const auto n = juce::jmin (block.getNumSamples(), length - pos);
        reader->read (&block, 0, n, pos, true, true);

        for (int i = 0; i < n; ++i)
            audio.samples[(size_t) (pos + i)] = 0.5f * (block.getSample (0, i) + block.getSample (1, i));
    }

    return audio;
}

TrackAnalyzer::Result TrackAnalyzer::analyseAudio (const Audio& audio, const std::atomic<bool>* cancel,
                                                   const std::vector<styles::BpmRange>& expected, double gridBpm)
{
    Result result;
    if (audio.samples.empty())
        return result;

    const auto* mono = audio.samples.data();
    const auto length = (int) audio.samples.size();
    const auto grids = detectGrids (mono, length, audio.sampleRate, expected, gridBpm);
    result.bpm = grids.tempo.bpm;
    result.firstBeat = grids.tempo.firstBeat;
    result.givenBpmFirstBeat = grids.givenBpmFirstBeat;
    result.map = grids.map;

    if (cancel != nullptr && cancel->load())
        return result;

    const auto key = estimateKey (mono, length, audio.sampleRate);
    result.key = key.key;
    result.keyConfidence = key.confidence;
    result.ok = result.bpm > 0.0 || result.key.isValid();
    return result;
}

TrackAnalyzer::Result TrackAnalyzer::analyseFile (const juce::File& file, juce::AudioFormatManager& formats,
                                                  const std::atomic<bool>* cancel,
                                                  const std::vector<styles::BpmRange>& expected, double gridBpm)
{
    return analyseAudio (decodeMono (file, formats, cancel), cancel, expected, gridBpm);
}

} // namespace bati
