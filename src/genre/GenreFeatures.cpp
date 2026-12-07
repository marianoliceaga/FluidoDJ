#include "genre/GenreFeatures.h"
#include "audio/TrackRepair.h"

#include "analysis/TrackAnalyzer.h"

#include <juce_dsp/juce_dsp.h>

namespace bati::genre
{

namespace
{
    constexpr int fftOrder = 11, fftSize = 1 << fftOrder, hop = fftSize / 2;
    constexpr int melBands = 32, mfccs = 12, rhythmBins = 12;
    constexpr double melLow = 40.0, melHigh = 12000.0;
    constexpr double rhythmLowBpm = 60.0, rhythmHighBpm = 200.0;
    constexpr float tiny = 1.0e-10f;

    double hzToMel (double hz) { return 2595.0 * std::log10 (1.0 + hz / 700.0); }
    double melToHz (double mel) { return 700.0 * (std::pow (10.0, mel / 2595.0) - 1.0); }

    /** Triangular mel filters over the FFT bins: weights[band][bin]. */
    std::vector<std::vector<float>> melFilters (double sampleRate)
    {
        const auto high = juce::jmin (melHigh, sampleRate * 0.45);
        std::vector<double> edges (melBands + 2);
        for (int i = 0; i < melBands + 2; ++i)
            edges[(size_t) i] = melToHz (hzToMel (melLow) + (hzToMel (high) - hzToMel (melLow)) * i / (melBands + 1));

        std::vector<std::vector<float>> filters ((size_t) melBands, std::vector<float> (fftSize / 2 + 1, 0.0f));
        for (int b = 0; b < melBands; ++b)
        {
            const auto lo = edges[(size_t) b], mid = edges[(size_t) b + 1], hi = edges[(size_t) b + 2];
            for (int k = 0; k <= fftSize / 2; ++k)
            {
                const auto f = k * sampleRate / fftSize;
                const auto w = f <= lo || f >= hi ? 0.0 : (f < mid ? (f - lo) / (mid - lo) : (hi - f) / (hi - mid));
                filters[(size_t) b][(size_t) k] = (float) w;
            }
        }
        return filters;
    }

    struct Stats
    {
        double sum = 0.0, sumSquares = 0.0;
        int count = 0;

        void add (double v) { sum += v; sumSquares += v * v; ++count; }
        float mean() const  { return count > 0 ? (float) (sum / count) : 0.0f; }
        float std() const
        {
            if (count < 2) return 0.0f;
            const auto m = sum / count;
            return (float) std::sqrt (juce::jmax (0.0, sumSquares / count - m * m));
        }
    };
}

const juce::StringArray& featureNames()
{
    static const auto names = []
    {
        juce::StringArray n;
        for (int b = 0; b < melBands; ++b) n.add ("mel_shape_" + juce::String (b));
        for (int b = 0; b < melBands; ++b) n.add ("mel_std_" + juce::String (b));
        for (int c = 1; c <= mfccs; ++c)   n.add ("mfcc_mean_" + juce::String (c));
        for (int c = 1; c <= mfccs; ++c)   n.add ("mfcc_std_" + juce::String (c));
        n.addArray ({ "centroid_mean", "centroid_std", "rolloff_mean", "rolloff_std",
                      "flatness_mean", "flatness_std", "flux_mean", "flux_std",
                      "low_ratio", "level_mean", "level_std", "zero_crossings" });
        n.add ("tempo");
        for (int r = 0; r < rhythmBins; ++r) n.add ("rhythm_" + juce::String (r));
        n.add ("pulse_clarity");
        return n;
    }();
    return names;
}

int numFeatures() { return featureNames().size(); }

std::vector<float> extract (const float* mono, int numSamples, double sampleRate)
{
    if (mono == nullptr || sampleRate <= 0.0 || numSamples < (int) (sampleRate * 8.0))
        return {};

    // The central clip.
    const auto clip = juce::jmin (numSamples, (int) (sampleRate * clipSeconds));
    const auto* audio = mono + (numSamples - clip) / 2;

    static const auto window = []
    {
        std::vector<float> w (fftSize);
        for (int i = 0; i < fftSize; ++i)
            w[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * i / fftSize);
        return w;
    }();

    const auto filters = melFilters (sampleRate);
    juce::dsp::FFT fft (fftOrder);
    std::vector<float> buffer (fftSize * 2);
    const auto frames = (clip - fftSize) / hop + 1;
    const auto lowBin = (int) std::ceil (150.0 * fftSize / sampleRate);

    std::vector<std::vector<float>> logMel ((size_t) frames, std::vector<float> (melBands));
    std::vector<float> flux ((size_t) frames, 0.0f);
    Stats centroid, rolloff, flatness, fluxStats, level, zeroCrossings;
    double lowEnergy = 0.0, totalEnergy = 0.0;
    std::vector<float> power (fftSize / 2 + 1);

    for (int f = 0; f < frames; ++f)
    {
        const auto* x = audio + f * hop;
        std::fill (buffer.begin(), buffer.end(), 0.0f);
        double rms = 0.0;
        int crossings = 0;
        for (int i = 0; i < fftSize; ++i)
        {
            buffer[(size_t) i] = x[i] * window[(size_t) i];
            rms += (double) x[i] * x[i];
            if (i > 0 && (x[i] >= 0.0f) != (x[i - 1] >= 0.0f))
                ++crossings;
        }
        fft.performFrequencyOnlyForwardTransform (buffer.data(), true);

        double sum = 0.0, weighted = 0.0, logSum = 0.0;
        for (int k = 0; k <= fftSize / 2; ++k)
        {
            power[(size_t) k] = buffer[(size_t) k] * buffer[(size_t) k];
            sum += power[(size_t) k];
            weighted += power[(size_t) k] * k * sampleRate / fftSize;
            logSum += std::log (power[(size_t) k] + tiny);
            if (k < lowBin)
                lowEnergy += power[(size_t) k];
        }
        totalEnergy += sum;

        level.add (10.0 * std::log10 (rms / fftSize + 1.0e-10));
        zeroCrossings.add ((double) crossings / fftSize);

        if (sum > 1.0e-8)
        {
            centroid.add (std::log2 (juce::jmax (20.0, weighted / sum) / 1000.0));

            double running = 0.0;
            int k85 = fftSize / 2;
            for (int k = 0; k <= fftSize / 2; ++k)
                if ((running += power[(size_t) k]) >= 0.85 * sum) { k85 = k; break; }
            rolloff.add (std::log2 (juce::jmax (20.0, k85 * sampleRate / fftSize) / 1000.0));

            const auto bins = fftSize / 2 + 1;
            flatness.add (std::exp (logSum / bins) / (sum / bins + tiny));
        }

        for (int b = 0; b < melBands; ++b)
        {
            double e = 0.0;
            const auto& filter = filters[(size_t) b];
            for (int k = 0; k <= fftSize / 2; ++k)
                e += filter[(size_t) k] * power[(size_t) k];
            logMel[(size_t) f][(size_t) b] = (float) std::log (e + 1.0e-8);
        }

        if (f > 0)
        {
            double rise = 0.0;
            for (int b = 0; b < melBands; ++b)
                rise += juce::jmax (0.0f, logMel[(size_t) f][(size_t) b] - logMel[(size_t) f - 1][(size_t) b]);
            flux[(size_t) f] = (float) (rise / melBands);
            fluxStats.add (flux[(size_t) f]);
        }
    }

    std::vector<float> features;
    features.reserve ((size_t) numFeatures());

    // Spectral shape (each frame relative to its own mean level, so loudness doesn't
    // count) and how much each band moves.
    std::vector<Stats> shape ((size_t) melBands), bandLevel ((size_t) melBands), mfccStats ((size_t) mfccs);
    for (const auto& frame : logMel)
    {
        double mean = 0.0;
        for (auto v : frame) mean += v;
        mean /= melBands;

        for (int b = 0; b < melBands; ++b)
        {
            shape[(size_t) b].add (frame[(size_t) b] - mean);
            bandLevel[(size_t) b].add (frame[(size_t) b]);
        }

        for (int c = 1; c <= mfccs; ++c)
        {
            double v = 0.0;
            for (int b = 0; b < melBands; ++b)
                v += frame[(size_t) b] * std::cos (juce::MathConstants<double>::pi * c * (b + 0.5) / melBands);
            mfccStats[(size_t) c - 1].add (v / melBands);
        }
    }

    for (const auto& s : shape)      features.push_back (s.mean());
    for (const auto& s : bandLevel)  features.push_back (s.std());
    for (const auto& s : mfccStats)  features.push_back (s.mean());
    for (const auto& s : mfccStats)  features.push_back (s.std());

    for (const auto* s : { &centroid, &rolloff, &flatness, &fluxStats })
    {
        features.push_back (s->mean());
        features.push_back (s->std());
    }

    features.push_back ((float) (totalEnergy > 0.0 ? lowEnergy / totalEnergy : 0.0));
    features.push_back (level.mean() / 20.0f);
    features.push_back (level.std() / 10.0f);
    features.push_back (zeroCrossings.mean());

    // Rhythm: the detected tempo (as octaves from 120 BPM) and how strongly the onsets
    // repeat at each tempo from 60 to 200 BPM (autocorrelation of the flux).
    const auto tempo = TrackAnalyzer::detectTempo (audio, clip, sampleRate);
    features.push_back (tempo.bpm > 0.0 ? (float) std::log2 (tempo.bpm / 120.0) : 0.0f);

    const auto fps = sampleRate / hop;
    double mean = 0.0;
    for (auto v : flux) mean += v;
    mean /= juce::jmax (1, frames);
    std::vector<double> centred ((size_t) frames);
    for (int f = 0; f < frames; ++f)
        centred[(size_t) f] = flux[(size_t) f] - mean;

    const auto autocorrelation = [&] (double lag)
    {
        const auto whole = (int) lag;
        const auto frac = lag - whole;
        double a = 0.0, b = 0.0;
        for (int f = 0; f + whole + 1 < frames; ++f)
        {
            a += centred[(size_t) f] * centred[(size_t) (f + whole)];
            b += centred[(size_t) f] * centred[(size_t) (f + whole + 1)];
        }
        return (1.0 - frac) * a + frac * b;
    };

    const auto zero = juce::jmax (1.0e-12, autocorrelation (0.0));
    double strongest = 0.0;
    for (int r = 0; r < rhythmBins; ++r)
    {
        // Each bin covers a slice of the log-tempo range; keep its strongest lag.
        const auto from = rhythmLowBpm * std::pow (rhythmHighBpm / rhythmLowBpm, (double) r / rhythmBins);
        const auto to   = rhythmLowBpm * std::pow (rhythmHighBpm / rhythmLowBpm, (double) (r + 1) / rhythmBins);
        double best = 0.0;
        for (double bpm = from; bpm < to; bpm += 1.0)
            best = juce::jmax (best, autocorrelation (fps * 60.0 / bpm) / zero);
        features.push_back ((float) best);
        strongest = juce::jmax (strongest, best);
    }
    features.push_back ((float) strongest);

    jassert ((int) features.size() == numFeatures());
    for (auto& v : features)
        if (! std::isfinite (v))
            v = 0.0f;
    return features;
}

std::vector<float> extractFromFile (const juce::File& file, juce::AudioFormatManager& formats)
{
    auto reader = TrackRepair::openReader (formats, file); // a repaired copy stands in for a damaged file
    if (reader == nullptr || reader->lengthInSamples <= 0 || reader->sampleRate <= 0)
        return {};

    const auto rate = reader->sampleRate;
    const auto wanted = (juce::int64) (rate * (clipSeconds + 2.0));
    const auto start = juce::jmax ((juce::int64) 0, (reader->lengthInSamples - wanted) / 2);
    const auto length = (int) juce::jmin (reader->lengthInSamples - start, wanted);
    juce::AudioBuffer<float> buffer (2, length);
    reader->read (&buffer, 0, length, start, true, true);

    std::vector<float> mono ((size_t) length);
    for (int i = 0; i < length; ++i)
        mono[(size_t) i] = 0.5f * (buffer.getSample (0, i) + buffer.getSample (1, i));

    return extract (mono.data(), length, rate);
}

} // namespace bati::genre
