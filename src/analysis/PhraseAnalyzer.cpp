#include "analysis/PhraseAnalyzer.h"

#include <juce_dsp/juce_dsp.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numeric>

namespace bati::PhraseAnalyzer
{

namespace
{
    constexpr int fftOrder = 11;
    constexpr int frameSize = 1 << fftOrder;
    constexpr double analysisRate = 22050.0;

    constexpr int numBands = 12;
    constexpr double lowestHz = 30.0, highestHz = 10500.0, bassHz = 150.0;
    /** Band levels below this (against the band's own loud bars) all count as silent. */
    constexpr double floorDb = -30.0;

    constexpr double minTrackSeconds = 30.0;
    constexpr int minBars = 16;
    constexpr double barSecondsWithoutGrid = 2.0;

    //== Splitting ==================================================================
    /** What a cut costs, in dB^2 per band summed over bars. */
    constexpr double cutCost = 95.0;
    constexpr int minStretchBars = 4;

    //== Naming =====================================================================
    constexpr double fullBassDb = -5.0;     // at least this: the kick and bass are in
    constexpr double fullTextureDb = -5.5;  // at least this: the whole arrangement
    constexpr double peakLoudnessDb = -1.6; // at least this: as loud as the track gets
    constexpr int maxDropBars = 32;         // stretches later than this after a drop are groove
    constexpr double buildRiseDb = 2.0;
    constexpr int maxBuildBars = 16;
    constexpr double maxIntroShare = 0.34, maxOutroShare = 0.3;

    double toDb (double power) { return 10.0 * std::log10 (std::max (power, 1.0e-12)); }

    double percentile (std::vector<double> values, double share)
    {
        if (values.empty())
            return 0.0;
        const auto n = (size_t) std::min ((double) values.size() - 1.0, share * (double) values.size());
        std::nth_element (values.begin(), values.begin() + (ptrdiff_t) n, values.end());
        return values[n];
    }

    /** The start of every bar, from the first downbeat; the last value is the track's end. */
    std::vector<double> barTimes (const TempoMap& grid, double seconds)
    {
        std::vector<double> times;

        if (grid.isEmpty())
        {
            for (double t = 0.0; t < seconds; t += barSecondsWithoutGrid)
                times.push_back (t);
        }
        else
        {
            for (auto beat = (juce::int64) std::ceil (grid.beatAt (0.0) - 1.0e-6);; ++beat)
            {
                const auto t = grid.timeOfBeat ((double) beat);
                if (t >= seconds)
                    break;
                if (grid.beatInBar (beat) == 0)
                    times.push_back (std::max (0.0, t));
            }
        }

        // A last bar cut short belongs to the one before it.
        if (times.size() > 2 && seconds - times.back() < 0.5 * (times.back() - times[times.size() - 2]))
            times.pop_back();

        times.push_back (seconds);
        return times;
    }

    struct Bar
    {
        std::array<double, numBands> power {};
        double bass = 0.0, total = 0.0;
        int frames = 0;
    };

    std::vector<Bar> measureBars (const float* mono, int numSamples, double sampleRate, const std::vector<double>& times,
                                  const std::atomic<bool>* cancel)
    {
        const auto factor = std::max (1, (int) std::lround (sampleRate / analysisRate));
        const auto rate = sampleRate / factor;
        const auto count = numSamples / factor;

        std::array<int, frameSize / 2 + 1> bandOf {};
        for (int k = 0; k <= frameSize / 2; ++k)
        {
            const auto hz = k * rate / frameSize;
            const auto band = std::log (std::max (hz, 1.0) / lowestHz) / std::log (highestHz / lowestHz) * numBands;
            bandOf[(size_t) k] = hz < lowestHz || hz >= highestHz ? -1 : std::min (numBands - 1, (int) band);
        }
        const auto lastBassBin = (int) (bassHz * frameSize / rate);

        juce::dsp::FFT fft (fftOrder);
        std::vector<float> window ((size_t) frameSize), buffer ((size_t) frameSize * 2);
        for (int i = 0; i < frameSize; ++i)
            window[(size_t) i] = 0.5f - 0.5f * std::cos (2.0f * juce::MathConstants<float>::pi * (float) i / (float) frameSize);

        std::vector<Bar> bars (times.size() - 1);
        size_t bar = 0;

        for (int start = 0; start + frameSize <= count; start += frameSize / 2)
        {
            if (cancel != nullptr && cancel->load())
                return {};

            const auto middle = (start + frameSize / 2) / rate;
            while (bar + 1 < bars.size() && middle >= times[bar + 1])
                ++bar;
            if (middle < times[0])
                continue; // before the first downbeat

            for (int i = 0; i < frameSize; ++i)
            {
                const auto* s = mono + (size_t) (start + i) * (size_t) factor;
                auto sum = 0.0f;
                for (int k = 0; k < factor; ++k)
                    sum += s[k];
                buffer[(size_t) i] = sum / (float) factor * window[(size_t) i];
            }
            std::fill (buffer.begin() + frameSize, buffer.end(), 0.0f);
            fft.performFrequencyOnlyForwardTransform (buffer.data(), true);

            auto& b = bars[bar];
            for (int k = 1; k <= frameSize / 2; ++k)
            {
                const auto p = (double) buffer[(size_t) k] * buffer[(size_t) k];
                if (const auto band = bandOf[(size_t) k]; band >= 0)
                    b.power[(size_t) band] += p;
                if (k <= lastBassBin)
                    b.bass += p;
                b.total += p;
            }
            ++b.frames;
        }

        for (auto& b : bars)
            if (b.frames > 0)
            {
                for (auto& p : b.power)
                    p /= b.frames;
                b.bass /= b.frames;
                b.total /= b.frames;
            }
        return bars;
    }

    using Levels = std::array<double, numBands>;

    /** Each band in dB against its own loud bars, so every band weighs the same. */
    std::vector<Levels> relativeLevels (const std::vector<Bar>& bars)
    {
        std::vector<Levels> levels (bars.size());
        for (size_t band = 0; band < numBands; ++band)
        {
            std::vector<double> all;
            for (const auto& b : bars)
                all.push_back (b.power[band]);
            const auto reference = toDb (percentile (all, 0.8));
            for (size_t i = 0; i < bars.size(); ++i)
                levels[i][band] = std::clamp (toDb (bars[i].power[band]) - reference, floorDb, 6.0);
        }
        return levels;
    }

    double lengthCost (int bars, bool atTheEnd)
    {
        if (atTheEnd)
            return 0.0;
        return bars % 8 == 0 ? 0.0 : bars % 4 == 0 ? 0.35 * cutCost : bars % 2 == 0 ? 0.9 * cutCost : 1.3 * cutCost;
    }

    /** The first bar of every stretch. */
    std::vector<int> split (const std::vector<Levels>& levels)
    {
        const auto n = (int) levels.size();

        // Running sums give how uneven any stretch is at once.
        std::vector<Levels> sums ((size_t) n + 1), squares ((size_t) n + 1);
        for (size_t i = 0; i < (size_t) n; ++i)
            for (size_t b = 0; b < numBands; ++b)
            {
                sums[i + 1][b] = sums[i][b] + levels[i][b];
                squares[i + 1][b] = squares[i][b] + levels[i][b] * levels[i][b];
            }

        const auto unevenness = [&] (int from, int to)
        {
            double total = 0.0;
            for (size_t b = 0; b < numBands; ++b)
            {
                const auto sum = sums[(size_t) to][b] - sums[(size_t) from][b];
                total += squares[(size_t) to][b] - squares[(size_t) from][b] - sum * sum / (to - from);
            }
            return std::max (0.0, total) / numBands;
        };

        std::vector<double> best ((size_t) n + 1, std::numeric_limits<double>::max());
        std::vector<int> from ((size_t) n + 1, 0);
        best[0] = 0.0;

        for (int to = minStretchBars; to <= n; ++to)
            for (int start = 0; start <= to - minStretchBars; ++start)
            {
                if (start > 0 && start < minStretchBars)
                    continue;
                // The first stretch may start on a pick-up, and the last one ends with the file.
                const auto cost = best[(size_t) start] + unevenness (start, to) + cutCost
                                + lengthCost (to - start, to == n) * (start == 0 ? 0.5 : 1.0);
                if (cost < best[(size_t) to])
                {
                    best[(size_t) to] = cost;
                    from[(size_t) to] = start;
                }
            }

        std::vector<int> starts;
        for (int to = n; to > 0; to = from[(size_t) to])
            starts.push_back (from[(size_t) to]);
        std::reverse (starts.begin(), starts.end());
        return starts;
    }

    void name (std::vector<Stretch>& list, int numBars)
    {
        const auto full = [] (const Stretch& s) { return s.bassDb >= fullBassDb; };
        const auto complete = [&full] (const Stretch& s) { return full (s) && s.textureDb >= fullTextureDb; };
        const auto n = (int) list.size();

        // The intro and the outro: what is not yet, or no longer, the whole arrangement.
        int first = 0, last = n - 1;
        while (first < n && ! complete (list[(size_t) first]))
            ++first;
        while (last >= 0 && ! complete (list[(size_t) last]))
            --last;

        if (first >= n) // nothing stands out: one long groove
        {
            for (auto& s : list)
                s.kind = PhraseKind::groove;
            return;
        }

        for (int i = 0; i < n; ++i)
        {
            auto& s = list[(size_t) i];
            s.kind = full (s) ? PhraseKind::groove : PhraseKind::breakdown;
        }

        // A drop: the low end comes back in full, as loud as the track gets, after a
        // stretch without it. What follows at the same level is still the drop,
        // for a while: a track that goes on the same for minutes is back to its groove.
        // Where the beat first comes in after the intro is a drop only out of a build-up.
        int dropBar = 0;
        for (int i = 1; i < n; ++i)
        {
            auto& s = list[(size_t) i];
            const auto& before = list[(size_t) i - 1];
            if (! full (s) || s.loudnessDb < peakLoudnessDb)
                continue;

            if (! full (before) && (i > first || before.riseDb >= buildRiseDb))
            {
                s.kind = PhraseKind::drop;
                dropBar = s.firstBar;
            }
            else if (before.kind == PhraseKind::drop && s.firstBar - dropBar < maxDropBars)
                s.kind = PhraseKind::drop;
        }

        // The build-up: the end of what leads to a drop, when it rises.
        for (int i = 0; i + 1 < n; ++i)
            if (auto& s = list[(size_t) i]; ! full (s) && list[(size_t) i + 1].kind == PhraseKind::drop && s.riseDb >= buildRiseDb)
                s.kind = PhraseKind::build;

        for (int i = 0; i < first; ++i)
        {
            auto& s = list[(size_t) i];
            if (s.firstBar + s.numBars <= maxIntroShare * numBars && s.kind != PhraseKind::build)
                s.kind = PhraseKind::intro;
            else if (i == 0)
                s.kind = PhraseKind::intro;
        }
        for (int i = n - 1; i > last; --i)
        {
            auto& s = list[(size_t) i];
            if (s.firstBar >= (1.0 - maxOutroShare) * numBars)
                s.kind = PhraseKind::outro;
        }
    }
}

std::vector<Stretch> findStretches (const float* mono, int numSamples, double sampleRate, const TempoMap& grid,
                                    const std::atomic<bool>* cancel)
{
    const auto seconds = numSamples / sampleRate;
    if (mono == nullptr || seconds < minTrackSeconds)
        return {};

    const auto times = barTimes (grid, seconds);
    if ((int) times.size() - 1 < minBars)
        return {};

    const auto bars = measureBars (mono, numSamples, sampleRate, times, cancel);
    if (bars.empty())
        return {};

    const auto numBars = (int) bars.size();
    std::vector<double> bass, total;
    for (const auto& b : bars)
    {
        bass.push_back (b.bass);
        total.push_back (b.total);
    }
    const auto fullBass = toDb (percentile (bass, 0.75));
    const auto fullTotal = toDb (percentile (total, 0.85));
    if (fullTotal < -60.0)
        return {}; // silence

    const auto levels = relativeLevels (bars);
    std::vector<double> texture;
    for (const auto& l : levels)
        texture.push_back (std::accumulate (l.begin(), l.end(), 0.0) / numBands);

    const auto starts = split (levels);
    std::vector<Stretch> result;

    for (size_t i = 0; i < starts.size(); ++i)
    {
        Stretch s;
        s.firstBar = starts[i];
        s.numBars = (i + 1 < starts.size() ? starts[i + 1] : numBars) - s.firstBar;
        s.start = i == 0 ? 0.0 : times[(size_t) s.firstBar];

        // Medians, so one fill or one bar of silence decides nothing.
        const auto median = [&s] (const std::vector<double>& v)
        {
            return percentile ({ v.begin() + s.firstBar, v.begin() + s.firstBar + s.numBars }, 0.5);
        };
        s.bassDb = toDb (median (bass)) - fullBass;
        s.loudnessDb = toDb (median (total)) - fullTotal;
        s.textureDb = median (texture);

        const auto above = [&] (int from, int to)
        {
            double sum = 0.0;
            for (int b = from; b < to; ++b)
                sum += toDb (bars[(size_t) b].total - std::min (bars[(size_t) b].bass, bars[(size_t) b].total));
            return sum / std::max (1, to - from);
        };
        const auto part = std::max (1, s.numBars / 3);
        s.riseDb = above (s.firstBar + s.numBars - part, s.firstBar + s.numBars) - above (s.firstBar, s.firstBar + part);
        result.push_back (s);
    }

    name (result, numBars);

    // A whole breakdown that rises: only its last bars are the build-up.
    for (size_t i = 0; i < result.size(); ++i)
        if (result[i].kind == PhraseKind::build && result[i].numBars > maxBuildBars)
        {
            auto build = result[i];
            build.firstBar += build.numBars - maxBuildBars;
            build.numBars = maxBuildBars;
            build.start = times[(size_t) build.firstBar];
            result[i].numBars -= maxBuildBars;
            result[i].kind = i == 0 ? PhraseKind::intro : PhraseKind::breakdown;
            result.insert (result.begin() + (ptrdiff_t) ++i, build);
        }

    return result;
}

PhraseMap analyse (const float* mono, int numSamples, double sampleRate, const TempoMap& grid, const std::atomic<bool>* cancel)
{
    const auto stretches = findStretches (mono, numSamples, sampleRate, grid, cancel);
    if (cancel != nullptr && cancel->load())
        return {};

    // Neighbours with the same name are one phrase.
    std::vector<PhraseMap::Phrase> phrases;
    for (const auto& s : stretches)
        if (phrases.empty() || phrases.back().kind != s.kind)
            phrases.push_back ({ s.start, s.kind });

    return PhraseMap (std::move (phrases));
}

} // namespace bati::PhraseAnalyzer
