#include "autodj/MixAnalysis.h"

#include "analysis/TrackAnalyzer.h"

#include <juce_dsp/juce_dsp.h>

#include <algorithm>
#include <cmath>
#include <numeric>

namespace bati::autodj
{

namespace
{
    std::vector<float> toMono (const AudioView& audio)
    {
        std::vector<float> mono ((size_t) audio.numSamples, 0.0f);
        if (audio.channels.empty())
            return mono;

        const auto scale = 1.0f / (float) audio.channels.size();
        for (const auto* channel : audio.channels)
            for (int i = 0; i < audio.numSamples; ++i)
                mono[(size_t) i] += channel[i] * scale;

        return mono;
    }

    //==========================================================================
    constexpr double pointWindowSec = 0.5;
    /** Windows averaged when looking for the end, so one quiet beat does not end the track. */
    constexpr int smoothWindows = 4;
    /** Shortest stretch between both points for them to be trusted. */
    constexpr double minPlayableSec = 30.0;

    //==========================================================================
    struct Biquad
    {
        double b0, b1, b2, a1, a2;
    };

    /** The two K-weighting stages (a high shelf for the head, a high-pass), designed for any
        sample rate with the parameters of the standard's 48 kHz coefficients. */
    std::array<Biquad, 2> kWeighting (double sampleRate)
    {
        const auto pi = juce::MathConstants<double>::pi;
        auto k = std::tan (pi * 1681.974450955533 / sampleRate);
        const auto q1 = 0.7071752369554196;
        const auto vh = std::pow (10.0, 3.999843853973347 / 20.0);
        const auto vb = std::pow (vh, 0.4996667741545416);
        auto a0 = 1.0 + k / q1 + k * k;
        const Biquad shelf { (vh + vb * k / q1 + k * k) / a0, 2.0 * (k * k - vh) / a0, (vh - vb * k / q1 + k * k) / a0,
                             2.0 * (k * k - 1.0) / a0, (1.0 - k / q1 + k * k) / a0 };

        k = std::tan (pi * 38.13547087602444 / sampleRate);
        const auto q2 = 0.5003270373238773;
        a0 = 1.0 + k / q2 + k * k;
        const Biquad highPass { 1.0, -2.0, 1.0, 2.0 * (k * k - 1.0) / a0, (1.0 - k / q2 + k * k) / a0 };
        return { shelf, highPass };
    }

    double toLufs (double meanSquare) { return -0.691 + 10.0 * std::log10 (meanSquare); }

    //==========================================================================
    /** Rate for rhythm analysis: keeps hi-hats, which help tell beats from off-beats. */
    constexpr double rhythmRate = 22050.0;
    constexpr int fftOrder = 10;
    constexpr int frameSize = 1 << fftOrder;
    constexpr int hop = 256;

    struct OnsetEnvelope
    {
        std::vector<double> values;
        std::array<std::vector<double>, 3> bands;
        double fps = 0.0;
        double offsetSec = 0.0;
    };

    /** Subtracts a one-second moving average, keeps the positive part, normalises to 1. */
    std::vector<double> detrend (const std::vector<double>& flux, double fps)
    {
        const auto frames = (int) flux.size();
        const auto half = (int) std::lround (fps / 2.0);
        std::vector<double> values ((size_t) frames, 0.0);
        double running = 0.0, max = 0.0;
        int lo = 0, hi = -1;

        for (int i = 0; i < frames; ++i)
        {
            while (hi < std::min (frames - 1, i + half)) running += flux[(size_t) ++hi];
            while (lo < i - half)                        running -= flux[(size_t) lo++];
            const auto v = std::max (0.0, flux[(size_t) i] - running / (hi - lo + 1));
            values[(size_t) i] = v;
            max = std::max (max, v);
        }

        if (max > 0.0)
            for (auto& v : values)
                v /= max;

        return values;
    }

    /** Spectral flux: how much log-magnitude rises from one frame to the next, over the whole
        spectrum and per band (bass up to 180 Hz, mids up to 2 kHz, highs). */
    OnsetEnvelope onsetEnvelope (const std::vector<float>& samples, double rate)
    {
        constexpr int bins = frameSize / 2;
        std::array<int, bins + 1> bandOf {};
        for (int k = 0; k <= bins; ++k)
        {
            const auto f = k * rate / frameSize;
            bandOf[(size_t) k] = f < 180.0 ? 0 : f < 2000.0 ? 1 : 2;
        }

        const auto frames = std::max (0, ((int) samples.size() - frameSize) / hop + 1);
        std::vector<double> flux ((size_t) frames, 0.0);
        std::array<std::vector<double>, 3> bandFlux;
        for (auto& b : bandFlux)
            b.assign ((size_t) frames, 0.0);

        juce::dsp::FFT fft (fftOrder);
        std::vector<float> window ((size_t) frameSize), buffer ((size_t) frameSize * 2);
        for (int i = 0; i < frameSize; ++i)
            window[(size_t) i] = 0.5f - 0.5f * std::cos (2.0f * juce::MathConstants<float>::pi * (float) i / (float) frameSize);

        std::vector<double> previous ((size_t) bins + 1), current ((size_t) bins + 1);

        for (int f = 0; f < frames; ++f)
        {
            std::fill (buffer.begin(), buffer.end(), 0.0f);
            for (int i = 0; i < frameSize; ++i)
                buffer[(size_t) i] = samples[(size_t) (f * hop + i)] * window[(size_t) i];

            fft.performFrequencyOnlyForwardTransform (buffer.data(), true);
            double sum = 0.0;

            for (int k = 1; k <= bins; ++k)
            {
                const auto v = std::log1p (1000.0 * buffer[(size_t) k]);
                current[(size_t) k] = v;
                if (f > 0)
                {
                    const auto rise = std::max (0.0, v - previous[(size_t) k]);
                    sum += rise;
                    bandFlux[(size_t) bandOf[(size_t) k]][(size_t) f] += rise;
                }
            }

            flux[(size_t) f] = sum;
            std::swap (previous, current);
        }

        OnsetEnvelope env;
        env.fps = rate / hop;
        env.values = detrend (flux, env.fps);
        for (size_t b = 0; b < 3; ++b)
            env.bands[b] = detrend (bandFlux[b], env.fps);
        env.offsetSec = frameSize / 2.0 / rate;
        return env;
    }


    //==========================================================================
    /** The first drop: the low end, its level every 10 ms, and the stretches compared. */
    constexpr double bassHz = 150.0;
    constexpr double levelHopSec = 0.01;
    constexpr double blockSec = 0.5;
    constexpr double dropSideSec = 6.0;
    constexpr double quietBassDb = -8.0;
    constexpr double fullBassDb = -4.0;
    constexpr double maxDropSearchSec = 240.0;
    constexpr double dropGridSec = 20.0;
    constexpr int maxDropCandidates = 6;

    /** Mean power below bassHz every levelHopSec, through two 2nd-order low-passes (24 dB/oct). */
    std::vector<double> bassPowers (const std::vector<float>& mono, double sampleRate)
    {
        const auto w = 2.0 * juce::MathConstants<double>::pi * bassHz / sampleRate;
        const auto alpha = std::sin (w) / (2.0 * std::sqrt (0.5));
        const auto a0 = 1.0 + alpha;
        const Biquad lp { (1.0 - std::cos (w)) / 2.0 / a0, (1.0 - std::cos (w)) / a0, (1.0 - std::cos (w)) / 2.0 / a0,
                          -2.0 * std::cos (w) / a0, (1.0 - alpha) / a0 };

        const auto hop = std::max (1, (int) std::lround (levelHopSec * sampleRate));
        std::vector<double> powers (mono.size() / (size_t) hop, 0.0);
        std::array<double, 4> s1 {}, s2 {};
        const auto run = [] (const Biquad& f, std::array<double, 4>& s, double x)
        {
            const auto y = f.b0 * x + f.b1 * s[0] + f.b2 * s[1] - f.a1 * s[2] - f.a2 * s[3];
            s = { x, s[0], y, s[2] };
            return y;
        };

        for (size_t h = 0; h < powers.size(); ++h)
        {
            double sum = 0.0;
            for (size_t i = h * (size_t) hop; i < (h + 1) * (size_t) hop; ++i)
            {
                const auto y = run (lp, s2, run (lp, s1, (double) mono[i]));
                sum += y * y;
            }
            powers[h] = sum / hop;
        }
        return powers;
    }

    double dbToPower (double db) { return std::pow (10.0, db / 10.0); }

    double at (const std::vector<double>& values, double x)
    {
        const auto i = (int) std::floor (x);
        if (i < 0 || i >= (int) values.size())
            return 0.0;

        const auto f = x - i;
        const auto next = i + 1 < (int) values.size() ? values[(size_t) i + 1] : 0.0;
        return values[(size_t) i] * (1.0 - f) + next * f;
    }

    /** Mean onset strength at each half-frame phase of the beat period. */
    std::vector<double> combScores (const std::vector<double>& values, double period)
    {
        std::vector<double> scores ((size_t) std::ceil (period * 2.0), 0.0);
        for (size_t p = 0; p < scores.size(); ++p)
        {
            double sum = 0.0;
            int n = 0;
            for (auto x = (double) p / 2.0; x < (double) values.size() - 1.0; x += period, ++n)
                sum += at (values, x);
            scores[p] = n > 0 ? sum / n : 0.0;
        }
        return scores;
    }
}

//==============================================================================
std::optional<MixPoints> mixPoints (const AudioView& audio, double inDb, double outDb)
{
    const auto mono = toMono (audio);
    const auto size = std::max (1, (int) std::lround (pointWindowSec * audio.sampleRate));
    const auto count = (int) mono.size() / size;
    if (count * pointWindowSec < minPlayableSec)
        return std::nullopt;

    std::vector<double> rms ((size_t) count);
    for (int w = 0; w < count; ++w)
    {
        double sum = 0.0;
        for (int i = w * size; i < (w + 1) * size; ++i)
            sum += (double) mono[(size_t) i] * mono[(size_t) i];
        rms[(size_t) w] = std::sqrt (sum / size);
    }

    auto sorted = rms;
    std::sort (sorted.begin(), sorted.end());
    const auto reference = sorted[(size_t) (count * 7 / 10)];
    if (reference <= 1e-6)
        return std::nullopt;

    const auto startLevel = reference * std::pow (10.0, inDb / 20.0);
    const auto endLevel = reference * std::pow (10.0, outDb / 20.0);
    const auto firstAtLeast = [&rms] (double level)
    {
        const auto it = std::find_if (rms.begin(), rms.end(), [level] (double v) { return v >= level; });
        return it == rms.end() ? -1 : (int) (it - rms.begin());
    };

    const auto first = firstAtLeast (startLevel);
    const auto loud = firstAtLeast (endLevel);
    auto sounding = count - 1;
    while (sounding > 0 && rms[(size_t) sounding] < startLevel)
        --sounding;

    auto last = -1;
    for (int w = count - 1; w >= 0 && last < 0; --w)
    {
        double sum = 0.0;
        int n = 0;
        for (int k = std::max (0, w - smoothWindows + 1); k <= w; ++k, ++n)
            sum += rms[(size_t) k];
        if (sum / n >= endLevel)
            last = w;
    }

    if (first < 0 || last < 0)
        return std::nullopt;

    // The smoothing lags behind: don't let it carry the end into silence.
    while (last > first && rms[(size_t) last] < endLevel / 4.0)
        --last;

    const auto inSec = first * pointWindowSec;
    const auto outSec = (last + 1) * pointWindowSec;
    if (outSec - inSec < minPlayableSec)
        return std::nullopt;

    return MixPoints { inSec, outSec, std::max (inSec, loud * pointWindowSec), std::max (outSec, (sounding + 1) * pointWindowSec) };
}

std::optional<double> integratedLoudness (const AudioView& audio)
{
    const auto length = audio.numSamples;
    const auto block = (int) std::lround (0.4 * audio.sampleRate);
    const auto step = (int) std::lround (0.1 * audio.sampleRate);
    if (audio.channels.empty() || length < block || block <= 0 || step <= 0)
        return std::nullopt;

    const auto weight = audio.channels.size() == 1 ? 2.0 : 1.0;
    const auto stages = kWeighting (audio.sampleRate);
    const auto count = (length - block) / step + 1;
    std::vector<double> blocks ((size_t) count, 0.0);
    std::vector<double> prefix ((size_t) length + 1);

    for (const auto* channel : audio.channels)
    {
        // Both stages per sample, then running sums of squares make each block O(1).
        std::array<double, 4> s1 {}, s2 {};
        prefix[0] = 0.0;

        for (int i = 0; i < length; ++i)
        {
            const auto run = [] (const Biquad& f, std::array<double, 4>& s, double x)
            {
                const auto y = f.b0 * x + f.b1 * s[0] + f.b2 * s[1] - f.a1 * s[2] - f.a2 * s[3];
                s = { x, s[0], y, s[2] };
                return y;
            };
            const auto y = run (stages[1], s2, run (stages[0], s1, (double) channel[i]));
            prefix[(size_t) i + 1] = prefix[(size_t) i] + y * y;
        }

        for (int j = 0; j < count; ++j)
        {
            const auto start = j * step;
            blocks[(size_t) j] += weight * (prefix[(size_t) (start + block)] - prefix[(size_t) start]) / block;
        }
    }

    const auto gated = [&blocks] (double threshold) -> std::optional<double>
    {
        double sum = 0.0;
        int n = 0;
        for (const auto z : blocks)
            if (z > 0.0 && toLufs (z) > threshold)
            {
                sum += z;
                ++n;
            }
        return n > 0 ? std::optional<double> (sum / n) : std::nullopt;
    };

    const auto absolute = gated (-70.0);
    if (! absolute)
        return std::nullopt;

    const auto relative = gated (toLufs (*absolute) - 10.0);
    return relative ? std::optional<double> (toLufs (*relative)) : std::nullopt;
}

//==============================================================================
std::vector<double> beatPattern (const std::array<std::vector<double>, 3>& bands, double fps,
                                 double offsetSec, double bpm, double beatSec)
{
    const auto period = 60.0 / bpm * fps;
    const auto first = (beatSec - offsetSec) * fps;
    const auto start = first - std::floor (first / period) * period;
    std::vector<double> out;

    for (const auto& band : bands)
    {
        std::array<double, patternSteps> sums {};
        for (auto beat = start; beat + period < (double) band.size(); beat += period)
            for (int s = 0; s < patternSteps; ++s)
                sums[(size_t) s] += at (band, beat + s * period / patternSteps);

        const auto total = std::accumulate (sums.begin(), sums.end(), 0.0);
        for (const auto v : sums)
            out.push_back (total > 0.0 ? v / total : 0.0);
    }

    return out;
}

WindowAnalysis analyseWindow (const float* mono, int numSamples, double sampleRate)
{
    WindowAnalysis result;
    result.windowSec = numSamples / sampleRate;

    const auto tempo = TrackAnalyzer::detectTempo (mono, numSamples, sampleRate);
    if (tempo.bpm <= 0.0)
        return result;

    // Onsets at about 22 kHz, averaging groups of samples.
    const auto factor = std::max (1, (int) std::lround (sampleRate / rhythmRate));
    const auto rate = sampleRate / factor;
    std::vector<float> rhythm ((size_t) (numSamples / factor));
    for (size_t i = 0; i < rhythm.size(); ++i)
    {
        float sum = 0.0f;
        for (int k = 0; k < factor; ++k)
            sum += mono[i * (size_t) factor + (size_t) k];
        rhythm[i] = sum / (float) factor;
    }

    const auto env = onsetEnvelope (rhythm, rate);
    if (env.values.empty())
        return result;

    // The strongest attacks give the phase, and how far they stand out the confidence.
    const auto period = 60.0 * env.fps / tempo.bpm;
    const auto scores = combScores (env.values, period);
    const auto best = std::max_element (scores.begin(), scores.end());
    const auto mean = std::accumulate (scores.begin(), scores.end(), 0.0) / (double) std::max<size_t> (1, scores.size());
    const auto score = best != scores.end() ? *best : 0.0;
    const auto phase = best != scores.end() ? (double) (best - scores.begin()) / 2.0 : 0.0;

    const auto periodSec = 60.0 / tempo.bpm;
    const auto firstSec = env.offsetSec + phase / env.fps;
    const auto middle = result.windowSec / 2.0;

    result.bpm = tempo.bpm;
    result.beatSec = firstSec + std::round ((middle - firstSec) / periodSec) * periodSec;
    result.confidence = score > 0.0 ? std::clamp ((score - mean) / score, 0.0, 1.0) : 0.0;
    result.pattern = beatPattern (env.bands, env.fps, env.offsetSec, tempo.bpm, result.beatSec);
    for (auto& v : result.pattern)
        v = std::round (v * 1e4) / 1e4;

    return result;
}

std::optional<BeatGrid> gridFrom (const WindowAnalysis& result, double offsetSec, std::optional<double> catalogBpm)
{
    if (result.bpm <= 0.0 || result.confidence < minBeatConfidence)
        return std::nullopt;

    auto bpm = result.bpm;
    auto scaled = false;

    if (catalogBpm && *catalogBpm > 0.0)
    {
        std::optional<double> fit;
        for (const auto m : { 1.0, 2.0, 0.5 })
            if (std::abs (result.bpm * m - *catalogBpm) / *catalogBpm <= maxBpmDisagreement)
            {
                fit = m;
                break;
            }

        if (! fit)
            return std::nullopt;

        bpm = result.bpm * *fit;
        scaled = ! juce::exactlyEqual (*fit, 1.0);
    }

    BeatGrid g;
    g.bpm = bpm;
    g.beatSec = offsetSec + result.beatSec;
    g.fromSec = offsetSec;
    g.toSec = offsetSec + result.windowSec;
    if (! scaled)
        g.pattern = result.pattern;
    return g;
}

std::optional<double> firstDrop (const AudioView& audio, double fromSec, double toSec)
{
    const auto mono = toMono (audio);
    const auto powers = bassPowers (mono, audio.sampleRate);
    const auto hops = (int) powers.size();
    const auto hopSec = std::max (1, (int) std::lround (levelHopSec * audio.sampleRate)) / audio.sampleRate;
    const auto toHop = [hopSec] (double sec) { return (int) std::lround (sec / hopSec); };
    const auto first = std::max (0, toHop (fromSec));
    const auto last = std::min (hops, toHop (toSec));
    const auto block = toHop (blockSec);
    const auto side = toHop (dropSideSec);
    if (last - first < 4 * side)
        return std::nullopt;

    std::vector<double> prefix ((size_t) hops + 1, 0.0);
    for (int h = 0; h < hops; ++h)
        prefix[(size_t) h + 1] = prefix[(size_t) h] + powers[(size_t) h];
    const auto mean = [&prefix] (int from, int to) { return (prefix[(size_t) to] - prefix[(size_t) from]) / std::max (1, to - from); };

    // The typical low end: the 70th percentile of half-second blocks over the whole stretch.
    std::vector<double> blocks;
    for (int h = first; h + block <= last; h += block)
        blocks.push_back (mean (h, h + block));
    std::sort (blocks.begin(), blocks.end());
    const auto reference = blocks[blocks.size() * 7 / 10];
    if (reference <= 1e-12)
        return std::nullopt;

    const auto quiet = reference * dbToPower (quietBassDb);
    const auto full = reference * dbToPower (fullBassDb);

    // Medians of half-second blocks, so that a kick roll in a build-up or a short gap after
    // the drop do not decide it.
    const auto median = [&] (int from)
    {
        std::array<double, 64> values {};
        const auto n = std::min ((int) values.size(), side / block);
        for (int i = 0; i < n; ++i)
            values[(size_t) i] = mean (from + i * block, from + (i + 1) * block);
        std::nth_element (values.begin(), values.begin() + n / 2, values.begin() + n);
        return values[(size_t) n / 2];
    };

    const auto searchEnd = std::min (first + toHop (maxDropSearchSec), first + (last - first) / 2);
    const auto pass = [&] (int h) { return median (h - side) <= quiet && median (h) >= full; };
    auto candidates = 0;

    for (auto h = first + side; h <= searchEnd && h + side <= last && candidates < maxDropCandidates; ++h)
    {
        if (! pass (h))
            continue;

        ++candidates;

        // The jump itself: where the low end of the two seconds after exceeds that of the two
        // before by the most (a difference: a ratio would be led by near-silence before).
        const auto shortSide = toHop (2.0);
        auto jump = h;
        auto best = -1.0;
        for (auto k = std::max (first + shortSide, h - toHop (1.0)); k <= std::min (last - shortSide, h + side); ++k)
        {
            const auto rise = mean (k, k + shortSide) - mean (k - shortSide, k);
            if (rise > best)
            {
                best = rise;
                jump = k;
            }
        }

        // Its first kick: the first 10 ms at a quarter of the loudest moment of the next second.
        double peak = 0.0;
        for (auto k = jump; k < std::min (last, jump + toHop (1.0)); ++k)
            peak = std::max (peak, powers[(size_t) k]);
        auto kick = jump;
        for (auto k = std::max (first, jump - toHop (0.3)); k < std::min (last, jump + toHop (0.3)); ++k)
            if (powers[(size_t) k] >= 0.25 * peak)
            {
                kick = k;
                break;
            }

        // From there on the beat has to be clear, or it was a bass swell, not a drop.
        const auto kickSec = std::max (fromSec, (kick - 1) * hopSec);
        const auto start = (int) std::floor (kickSec * audio.sampleRate);
        const auto length = std::min ((int) std::floor (dropGridSec * audio.sampleRate), audio.numSamples - start);
        if (length > 0 && analyseWindow (mono.data() + start, length, audio.sampleRate).confidence >= minBeatConfidence)
            return kickSec;

        h = std::max (h, jump) + side;
    }

    return std::nullopt;
}

TrackPrep prepareTrack (const AudioView& audio, double cueInSec, double cueOutSec, std::optional<double> catalogBpm,
                        const TempoMap& map)
{
    TrackPrep prep;
    const auto duration = audio.lengthSec();
    prep.points = mixPoints (audio);

    // Over the part that plays, for the track's levelling.
    const auto from = std::clamp ((int) std::floor (cueInSec * audio.sampleRate), 0, audio.numSamples);
    const auto to = std::clamp ((int) std::floor (std::min (cueOutSec, duration) * audio.sampleRate), from, audio.numSamples);
    AudioView played { {}, to - from, audio.sampleRate };
    for (const auto* c : audio.channels)
        played.channels.push_back (c + from);
    prep.lufs = integratedLoudness (played);

    // The grids are measured where the transitions happen: at the audible start and end.
    const auto start = std::max (cueInSec, prep.points ? prep.points->inSec : 0.0);
    const auto end = std::min ({ cueOutSec, duration, prep.points ? prep.points->outSec : duration });
    const auto seconds = std::min (analysisWindowSec, end - start);
    if (seconds <= 0.0)
        return prep;

    const auto mono = toMono (audio);
    const auto gridAt = [&] (double fromSec) -> std::optional<BeatGrid>
    {
        if (map.isVariable())
        {
            const auto toSec = fromSec + seconds;
            if (map.tempoSpread (fromSec, toSec) > maxRateChange)
                return {};

            BeatGrid grid;
            grid.bpm = (map.beatAt (toSec) - map.beatAt (fromSec)) * 60.0 / seconds;
            grid.beatSec = map.timeOfBeat (std::round (map.beatAt ((fromSec + toSec) / 2.0)));
            grid.fromSec = fromSec;
            grid.toSec = toSec;
            grid.map = map;
            return grid;
        }

        const auto s = std::clamp ((int) std::floor (fromSec * audio.sampleRate), 0, audio.numSamples);
        const auto n = std::min ((int) std::floor (seconds * audio.sampleRate), audio.numSamples - s);
        return gridFrom (analyseWindow (mono.data() + s, n, audio.sampleRate), fromSec, catalogBpm);
    };

    prep.in = gridAt (start);
    prep.out = gridAt (std::max (start, end - seconds));
    prep.drop = firstDrop (audio, start, end);
    return prep;
}

} // namespace bati::autodj
