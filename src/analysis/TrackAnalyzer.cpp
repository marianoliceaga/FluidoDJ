#include "analysis/TrackAnalyzer.h"

#include <juce_dsp/juce_dsp.h>

#include <numeric>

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

    /** Spectral-flux onset envelopes: full band (for the tempo) and bass only (for
        the beat phase: kicks mark the beats, hats and claps often fall between them). */
    void onsetEnvelopes (const float* mono, int numSamples, double sampleRate, double& framesPerSecond,
                         std::vector<float>& full, std::vector<float>& bass)
    {
        constexpr int order = 10, fftSize = 1 << order;
        const auto hop = juce::jmax (1, juce::roundToInt (sampleRate / 172.0)); // ~5.8 ms
        framesPerSecond = sampleRate / hop;
        const auto bassBins = juce::jmax (2, (int) (150.0 * fftSize / sampleRate));

        juce::dsp::FFT fft (order);
        juce::dsp::WindowingFunction<float> window (fftSize, juce::dsp::WindowingFunction<float>::hann);
        std::vector<float> buffer (fftSize * 2), previous (fftSize / 2 + 1, 0.0f), rawFull, rawBass;

        for (int start = 0; start + fftSize <= numSamples; start += hop)
        {
            std::fill (buffer.begin(), buffer.end(), 0.0f);
            std::copy (mono + start, mono + start + fftSize, buffer.begin());
            window.multiplyWithWindowingTable (buffer.data(), fftSize);
            fft.performFrequencyOnlyForwardTransform (buffer.data(), true);

            float flux = 0.0f, bassFlux = 0.0f;
            for (int b = 1; b <= fftSize / 2; ++b)
            {
                const auto value = std::log1p (100.0f * buffer[(size_t) b]);
                const auto rise = juce::jmax (0.0f, value - previous[(size_t) b]);
                flux += rise;
                if (b <= bassBins)
                    bassFlux += rise;
                previous[(size_t) b] = value;
            }

            rawFull.push_back (flux);
            rawBass.push_back (bassFlux);
        }

        full = cleanEnvelope (rawFull, framesPerSecond);
        bass = cleanEnvelope (rawBass, framesPerSecond);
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

    /** Where the kicks fall within the beat, in seconds (0 .. one beat).

        The low band (below ~120 Hz, filtered forwards and backwards so nothing is
        delayed) is turned into an attack-strength curve, which is folded over every
        beat of the track at the exact tempo. Kicks hit at the same place in every beat
        and are the strongest low-end attacks, so they make the highest peak of the
        folded curve; bass lines between the kicks spread out or stay lower. */
    double kickPhase (const float* mono, int numSamples, double sampleRate, double bpm)
    {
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
            const auto phase = std::fmod (seconds, period) / period;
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

    /** Phase of the component at angular frequency w (radians per frame) in the
        frames [start, end), measured at their energy-weighted centre (not the middle of
        the range: a breakdown with no beats would shift where the phase really applies),
        and how strong that component is. */
    struct Phase { double angle, centre, strength; };

    Phase phaseAt (const std::vector<float>& e, size_t start, size_t end, double w)
    {
        double weight = 0.0, weighted = 0.0;
        for (auto n = start; n < end; ++n)
        {
            weight += e[n];
            weighted += e[n] * (double) n;
        }

        const auto centre = weight > 0.0 ? weighted / weight : (start + end) / 2.0;
        double re = 0.0, im = 0.0;

        for (auto n = start; n < end; ++n)
        {
            const auto angle = w * ((double) n - centre);
            re += e[n] * std::cos (angle);
            im -= e[n] * std::sin (angle);
        }

        return { std::atan2 (im, re), centre, std::sqrt (re * re + im * im) };
    }

    /** Tempo correction from how the beat phase moves through the track: the phase is
        measured in 8-second windows, unwrapped, and a line is fitted through it (weighted
        by how clearly each window beats). Its slope is the tempo error. Windows without
        a clear beat (intros, breakdowns) count for little or nothing. Returns the
        corrected BPM, or the same one if the phase gives no reliable answer. */
    double refineByPhase (const std::vector<float>& e, double fps, double bpm)
    {
        const auto w = juce::MathConstants<double>::twoPi * (bpm / 60.0) / fps;
        static const int segments = juce::jmax (2, juce::SystemStats::getEnvironmentVariable ("FDJ_SEG", "2").getIntValue());
        const auto length = e.size() / (size_t) segments;
        if (length < (size_t) (fps * 4.0))
            return bpm;

        std::vector<Phase> windows;
        double strongest = 0.0;
        for (size_t start = 0; start + length <= e.size(); start += length)
        {
            windows.push_back (phaseAt (e, start, start + length, w));
            strongest = juce::jmax (strongest, windows.back().strength);
        }

        // Each angle is about (w_true - w) * centre + constant: unwrap it along the track.
        std::vector<double> xs, ys, weights;
        double previous = 0.0;
        for (const auto& p : windows)
        {
            if (p.strength < 0.25 * strongest)
                continue;

            auto angle = p.angle;
            if (! ys.empty())
                angle = previous + std::remainder (angle - previous, juce::MathConstants<double>::twoPi);

            xs.push_back (p.centre);
            ys.push_back (angle);
            weights.push_back (p.strength);
            previous = angle;
        }

        if (xs.size() < 2)
            return bpm;

        double sw = 0, sx = 0, sy = 0;
        for (size_t i = 0; i < xs.size(); ++i) { sw += weights[i]; sx += weights[i] * xs[i]; sy += weights[i] * ys[i]; }
        const auto mx = sx / sw, my = sy / sw;
        double sxx = 0, sxy = 0;
        for (size_t i = 0; i < xs.size(); ++i)
        {
            sxx += weights[i] * (xs[i] - mx) * (xs[i] - mx);
            sxy += weights[i] * (xs[i] - mx) * (ys[i] - my);
        }

        if (sxx <= 0.0)
            return bpm;

        const auto correctedOmega = w + sxy / sxx;
        const auto corrected = correctedOmega * fps * 60.0 / juce::MathConstants<double>::twoPi;
        return std::abs (corrected - bpm) > 1.0 ? bpm : corrected; // implausible: keep the estimate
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

TrackAnalyzer::Tempo TrackAnalyzer::detectTempo (const float* mono, int numSamples, double sampleRate)
{
    double fps = 0.0;
    std::vector<float> envelope, bass;
    onsetEnvelopes (mono, numSamples, sampleRate, fps, envelope, bass);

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

    // Refine around the chosen region using periodicity alone.
    const auto centre = best;
    bestScore = 0.0;
    for (double bpm = centre - 1.5; bpm <= centre + 1.5; bpm += 0.005)
    {
        const auto score = periodicity (envelope, fps, bpm);
        if (score > bestScore) { bestScore = score; best = bpm; }
    }

    // Beat phase comes from the bass envelope (kicks mark the beats); tracks without
    // bass onsets fall back to the full-band envelope.
    const auto bassEnergy = std::accumulate (bass.begin(), bass.end(), 0.0);
    const auto& phaseSource = bassEnergy > 1.0e-3 ? bass : envelope;

    // Precise tempo: any tempo error makes the beat phase drift through the track, and
    // that drift gives the correction. Repeated a few times, it converges to a tiny
    // fraction of a BPM, which matters because sync errors add up over minutes of playback.
    for (int iteration = 0; iteration < 4; ++iteration)
    {
        const auto corrected = refineByPhase (phaseSource, fps, best);
        const auto change = std::abs (corrected - best);
        best = corrected;
        if (change < 1.0e-4)
            break;
    }

    // Most electronic music has a whole-number tempo: snap when within 0.03 BPM.
    if (std::abs (best - std::round (best)) < 0.03)
        best = std::round (best);

    Tempo tempo;
    tempo.bpm = std::round (best * 1000.0) / 1000.0;

    tempo.firstBeat = kickPhase (mono, numSamples, sampleRate, tempo.bpm);
    return tempo;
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

TrackAnalyzer::Result TrackAnalyzer::analyseFile (const juce::File& file, juce::AudioFormatManager& formats,
                                                  const std::atomic<bool>* cancel)
{
    Result result;
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));

    if (reader == nullptr || reader->lengthInSamples <= 0 || reader->sampleRate <= 0)
        return result;

    // Mono, decoded in blocks; at most 15 minutes are analysed.
    const auto length = (int) juce::jmin ((juce::int64) reader->lengthInSamples, (juce::int64) (reader->sampleRate * 900));
    std::vector<float> mono ((size_t) length);
    juce::AudioBuffer<float> block (2, 65536);

    for (int pos = 0; pos < length; pos += block.getNumSamples())
    {
        if (cancel != nullptr && cancel->load())
            return result;

        const auto n = juce::jmin (block.getNumSamples(), length - pos);
        reader->read (&block, 0, n, pos, true, true);

        for (int i = 0; i < n; ++i)
            mono[(size_t) (pos + i)] = 0.5f * (block.getSample (0, i) + block.getSample (1, i));
    }

    const auto tempo = detectTempo (mono.data(), length, reader->sampleRate);
    result.bpm = tempo.bpm;
    result.firstBeat = tempo.firstBeat;

    if (cancel != nullptr && cancel->load())
        return result;

    const auto key = estimateKey (mono.data(), length, reader->sampleRate);
    result.key = key.key;
    result.keyConfidence = key.confidence;
    result.ok = result.bpm > 0.0 || result.key.isValid();
    return result;
}

} // namespace bati
