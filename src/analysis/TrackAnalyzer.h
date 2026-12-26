#pragma once

#include <juce_audio_formats/juce_audio_formats.h>

#include "genre/StyleCatalog.h"
#include "library/MusicalKey.h"
#include "library/TempoMap.h"

#include <atomic>

namespace bati
{

/** Detects tempo and key from audio.

    BPM: an onset-strength envelope (spectral flux) over the whole track is measured at
    the frequency of each candidate tempo (70-180 BPM, the usual DJ range) and its
    harmonics, with a mild preference for usual dance tempos to pick the right
    half/double. The exact value comes from a fine search (+-1.5 BPM in 0.005 steps,
    interpolated) of the same periodicity without that preference, and is snapped to the
    whole number when within 0.03.

    Beat grid (as Traktor keeps it: a tempo and an anchor on beat 1 of a bar): the beats
    fall at the strongest kick phase; which of every four beats starts the bar comes from
    where the harmony changes (chords usually change on beat 1), where sections start
    (energy jumps) and where the backbeat is not (snares and claps on beats 2 and 4).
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
        double firstBeat = -1.0; // grid anchor: the first downbeat, 0 .. one bar (seconds), -1 = unknown
        // The grid at the tempo asked for with `gridBpm` (see analyseFile), -1 = not asked.
        double givenBpmFirstBeat = -1.0;
        // The grid when the tempo is not steady (then `bpm` is its average and `firstBeat`
        // its first downbeat); empty for a steady one. Found at `gridBpm` when that is given.
        TempoMap map;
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
        double firstBeat = -1.0; // the first downbeat, 0 .. one bar (seconds)
    };

    /** The beat grid at a known tempo: the time of the first downbeat (0 .. one bar of
        4 beats, in seconds), -1 when it can't be found (silence, too short). */
    double detectGrid (const float* mono, int numSamples, double sampleRate, double bpm);

    /** Which of the four beats after `beatPhase` (a beat, 0 .. one beat in seconds) is
        beat 1 of the bar: 0..3. */
    int downbeatOffset (const float* mono, int numSamples, double sampleRate, double bpm, double beatPhase);
    /** The same over a grid of its own: which beat of `map` (0..3) is beat 1. */
    int downbeatOffset (const float* mono, int numSamples, double sampleRate, const TempoMap& map);

    /** The grid of a track whose tempo is not steady (a live drummer, a tempo change), near
        `bpm` (from 23 % slower to 30 % faster). Empty when the tempo is steady, or when the
        beat is not clear enough to be sure that it is not. */
    TempoMap detectTempoMap (const float* mono, int numSamples, double sampleRate, double bpm);

    /** `expected`: the typical tempo ranges of the track's genre (see
        styles::tempoRanges), empty when unknown. */
    Tempo detectTempo (const float* mono, int numSamples, double sampleRate,
                       const std::vector<styles::BpmRange>& expected = {});

    struct Grids
    {
        Tempo tempo;                     // the average and first downbeat when the tempo varies
        TempoMap map;                    // empty when the tempo is steady
        double givenBpmFirstBeat = -1.0; // see Result
    };

    /** detectTempo() and detectTempoMap() in one go, plus the grid at `givenBpm` (the tags'
        BPM, 0 = none) when it is far from the detected tempo. */
    Grids detectGrids (const float* mono, int numSamples, double sampleRate,
                       const std::vector<styles::BpmRange>& expected = {}, double givenBpm = 0.0);

    /** For inspection: the low-band energy averaged over every beat (one value per
        millisecond, starting at the detected beat minus `before` seconds). */
    std::vector<float> foldedBassProfile (const float* mono, int numSamples, double sampleRate,
                                          double bpm, double firstBeat, double before);
    double detectBpm (const float* mono, int numSamples, double sampleRate);
    MusicalKey detectKey (const float* mono, int numSamples, double sampleRate);
    KeyEstimate estimateKey (const float* mono, int numSamples, double sampleRate);

    /** A file as the analyses take it: mono, at most its first 15 minutes. */
    struct Audio
    {
        std::vector<float> samples; // empty when it can't be read, or cancelled
        double sampleRate = 0.0;
    };

    Audio decodeMono (const juce::File&, juce::AudioFormatManager&, const std::atomic<bool>* cancel = nullptr);

    /** Analyses audio already decoded; see analyseFile. */
    Result analyseAudio (const Audio&, const std::atomic<bool>* cancel = nullptr,
                         const std::vector<styles::BpmRange>& expected = {}, double gridBpm = 0.0);

    /** Decodes and analyses a file. Stops early (ok = false) if cancel becomes true.
        `gridBpm` (the tags' BPM, for example): when it differs from the detected tempo
        by more than 0.5, the grid at that tempo is found too (givenBpmFirstBeat). */
    Result analyseFile (const juce::File&, juce::AudioFormatManager&, const std::atomic<bool>* cancel = nullptr,
                        const std::vector<styles::BpmRange>& expected = {}, double gridBpm = 0.0);
}

} // namespace bati
