#pragma once

#include "autodj/MixPlayer.h"

/** What AlbumWall measures on a track before mixing it: where it is audible, how loud it
    is and where its beats fall near both ends. Ported from AlbumWall-DJ
    packages/analysis (mix.ts, loudness.ts, pattern.ts) and apps/web/src/player/analyzer.ts;
    the tempo itself comes from FluidoDJ's TrackAnalyzer. */
namespace bati::autodj
{

/** Audio to analyse: one pointer per channel (one or two), all `numSamples` long. */
struct AudioView
{
    std::vector<const float*> channels;
    int numSamples = 0;
    double sampleRate = 44100.0;

    double lengthSec() const { return numSamples / sampleRate; }
};

/** Where a track starts and stops being audible, from its level every half second against
    its typical level (70th percentile), so quiet intros, breaks and outros do not move it.
    `inDb`: level at which it counts as started; `outDb`: below which it is fading out.
    Empty for silence or under 30 s of audio. */
std::optional<MixPoints> mixPoints (const AudioView&, double inDb = -30.0, double outDb = -12.0);

/** Integrated loudness (ITU-R BS.1770-4) in LUFS: K-weighting, 400 ms blocks every 100 ms,
    gates at -70 LUFS and 10 LU below. A single channel counts twice, as it plays from both
    speakers. Empty for silence or under one block. */
std::optional<double> integratedLoudness (const AudioView&);

//==============================================================================
/** Tempo and beat of a stretch of audio, in seconds from its own start. */
struct WindowAnalysis
{
    double bpm = 0.0;          // 0 = none found
    double beatSec = 0.0;      // a beat near the middle of the stretch
    double confidence = 0.0;   // 0..1: how much the beats stand out
    double windowSec = 0.0;
    std::vector<double> pattern;
};

/** Measures a stretch (mono). */
WindowAnalysis analyseWindow (const float* mono, int numSamples, double sampleRate);

/** Seconds analysed at each end of a track, where its transitions happen. */
inline constexpr double analysisWindowSec = 40.0;
/** Grids whose beat is less clear than this are not trusted for mixing. AlbumWall used 0.2;
    with this analysis plain noise reaches 0.2 to 0.33 and steady drums 0.95, so the bar is
    higher: a track whose beat is not clear fades, which always works. */
inline constexpr double minBeatConfidence = 0.5;
/** Largest disagreement with the catalogue's BPM (after half/double) for a grid to count. */
inline constexpr double maxBpmDisagreement = 0.04;

/** A grid from the analysis of the stretch starting at `offsetSec`, checked against the
    catalogue's tempo: a result an octave away is scaled (without its rhythm pattern, which
    no longer fits), anything else is dropped. */
std::optional<BeatGrid> gridFrom (const WindowAnalysis&, double offsetSec, std::optional<double> catalogBpm);

/** Average attack strength per band (bass, mids, highs) at each sixteenth of a beat, over
    every beat: where kicks, claps and hi-hats fall against the grid. Each band sums to 1. */
std::vector<double> beatPattern (const std::array<std::vector<double>, 3>& bands, double fps,
                                 double offsetSec, double bpm, double beatSec);

//==============================================================================
/** The first drop of a track between `fromSec` and `toSec`: the first kick at full weight
    after its first build-up or breakdown, where a DJ drops a track in.

    Measured on the low end (below 150 Hz, kick and bass): the first point where the six
    seconds before lack it (median at least 8 dB under the track's typical low end) and the
    six seconds after have it in full (within 4 dB), with a steady beat from there
    (confidence at least minBeatConfidence). The point is then moved to the jump itself and to
    the attack of its first kick. Only the first half of the stretch is searched, four
    minutes at most. Empty when the track has no such moment: one that starts at full weight
    and never breaks down, or one without kicks. */
std::optional<double> firstDrop (const AudioView&, double fromSec, double toSec);

/** Everything the player learns about one planned entry. */
struct TrackPrep
{
    std::optional<MixPoints> points;
    std::optional<double> lufs;
    std::optional<BeatGrid> in, out;
    /** Where the Drop lands this track: see firstDrop(). */
    std::optional<double> drop;
};

/** Mix points over the whole track, loudness over the part that plays (its cue points),
    grids at the audible start and end, and its first drop. With the `map` of a track whose
    tempo varies its beats come from there; an end where the tempo changes by more than
    maxRateChange gets no grid, so that its transition fades. */
TrackPrep prepareTrack (const AudioView&, double cueInSec, double cueOutSec, std::optional<double> catalogBpm,
                       const TempoMap& map = {});

} // namespace bati::autodj
