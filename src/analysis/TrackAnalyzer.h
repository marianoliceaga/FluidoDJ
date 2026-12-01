#pragma once

#include <juce_audio_formats/juce_audio_formats.h>

#include "genre/StyleCatalog.h"
#include "library/MusicalKey.h"

#include <atomic>

namespace bati
{

/** Detects tempo and key from audio.

    BPM: an onset-strength envelope (spectral flux) over the whole track is measured at
    the frequency of each candidate tempo (70-180 BPM, the usual DJ range) and its
    harmonics, with a mild preference for usual dance tempos to pick the right
    half/double. The exact value comes from a fine search (+-1.5 BPM in 0.005 steps,
    interpolated) of the same periodicity without that preference, and is snapped to the
    whole number when within 0.03. The grid starts at the strongest kick phase.
    When the track's genre is known, its typical tempo settles half or double readings
    (hip-hop found at 174 becomes 87) before the exact value is searched.

    Key: a chromagram (energy per pitch class, 65 Hz - 2 kHz) summed over the whole
    track is correlated with Temperley's major and minor key profiles.

    Accuracy is measured with the analysis bench (tests/bench, docs/ANALYSIS.md). */
namespace TrackAnalyzer
{
    struct Result
    {
        double bpm = 0.0;        // 0 = not detected
        double firstBeat = -1.0; // seconds to the first beat of the grid, -1 = unknown
        MusicalKey key;
        double keyConfidence = 0.0; // 0..1: how clearly the key beats the runner-up
        bool ok = false;
    };

    struct KeyEstimate
    {
        MusicalKey key;            // invalid = no harmonic content
        double confidence = 0.0;   // 0..1
    };

    struct Tempo
    {
        double bpm = 0.0;
        double firstBeat = -1.0; // position of a beat, 0 .. one beat period (seconds)
    };

    /** `expected`: the typical tempo ranges of the track's genre (see
        styles::tempoRanges), empty when unknown. */
    Tempo detectTempo (const float* mono, int numSamples, double sampleRate,
                       const std::vector<styles::BpmRange>& expected = {});

    /** For inspection: the low-band energy averaged over every beat (one value per
        millisecond, starting at the detected beat minus `before` seconds). */
    std::vector<float> foldedBassProfile (const float* mono, int numSamples, double sampleRate,
                                          double bpm, double firstBeat, double before);
    double detectBpm (const float* mono, int numSamples, double sampleRate);
    MusicalKey detectKey (const float* mono, int numSamples, double sampleRate);
    KeyEstimate estimateKey (const float* mono, int numSamples, double sampleRate);

    /** Decodes and analyses a file. Stops early (ok = false) if cancel becomes true. */
    Result analyseFile (const juce::File&, juce::AudioFormatManager&, const std::atomic<bool>* cancel = nullptr,
                        const std::vector<styles::BpmRange>& expected = {});
}

} // namespace bati
