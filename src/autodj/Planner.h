#pragma once

#include "autodj/AutoDjTypes.h"

/** AlbumWall's planner: picks and orders tracks so that the session follows the target
    curve, lands each segment's end on time, keeps keys compatible and does not repeat
    artists, relaxing those rules step by step when there are not enough tracks. Ported
    from AlbumWall-DJ packages/core/src/planner and spec/validate.ts. */
namespace bati::autodj
{

//==============================================================================
inline constexpr double maxSessionSec = 12.0 * 3600.0;
inline constexpr double maxTrimSec = 180.0;
inline constexpr double maxCrossfadeSec = 30.0;
/** Below this a segment is shorter than most tracks, so its end can only be approximate. */
inline constexpr double shortSegmentSec = 120.0;

struct SpecError
{
    juce::String field;   // "spec", "duration", "plan", "crossfade", "trim"
    juce::String message; // for the user, translated
    bool operator== (const SpecError&) const = default;
};

struct Validation
{
    std::vector<SpecError> errors;   // block planning
    std::vector<PlanWarning> warnings;
};

/** The form's rules: errors block planning, warnings do not. */
Validation validateSpec (const SessionSpec& spec);

//==============================================================================
/** Relative weights of the placement cost terms. */
struct CostWeights
{
    double bpm = 1.0;        // distance to the target band, as (deviation / tolerance)^2
    double ideal = 0.3;      // pull towards the ideal BPM inside a wide band
    double jump = 0.6;       // BPM change against the change the curve asks for
    double key = 0.4;        // Camelot clash with the previous track
    double style = 0.8;      // a neighbouring style instead of a requested one
    double confidence = 0.3; // low confidence in the BPM value
    double boundary = 4.0;   // segment end error, as (error / tolerance)^2
    double trim = 0.2;       // share of the maximum trim used
    double noise = 0.05;     // seeded jitter, so that different seeds give different sessions
    double fallback = 10.0;  // a fallback track (outside the chosen playlists) instead of a playlist one
};

/** How close segment ends must land: 90 s without trimming, 10 s with it. */
inline constexpr double boundaryToleranceSec = 90.0;
inline constexpr double trimmedBoundaryToleranceSec = 10.0;

inline constexpr int defaultBeamWidth = 8;
inline constexpr int defaultChildrenPerState = 12;

struct PlannerOptions
{
    CostWeights weights;
    int beamWidth = defaultBeamWidth;
    int childrenPerState = defaultChildrenPerState;
    /** Planning horizon of continuous sessions. */
    std::optional<double> horizonSec;
    /** Entries already played or playing; planning continues after them. */
    std::vector<PlanEntry> prefix;
    /** Tracks the user vetoed. */
    juce::StringArray excludeIds;
    /** Upcoming entries that must stay, in order and as close as possible to their start
        times (pinned tracks, or every other track when swapping one). */
    std::vector<PlanEntry> anchors;
};

//==============================================================================
struct RelaxationLevel
{
    double tolerancePct = 3.0;
    bool allowHalfDouble = true;
    bool neighbourStyles = false;
    /** A track's artist must not appear in this many previous tracks. */
    int artistGap = 4;
};

struct RelaxationStep
{
    juce::String id;
    juce::String message; // for the user, translated
    RelaxationLevel level;
};

inline constexpr int defaultArtistGap = 4;
inline constexpr int relaxedArtistGap = 2;

RelaxationLevel baseLevel (const SessionSpec& spec);

/** The steps tried in order, each on top of the previous, when the base level cannot fill
    the session. */
std::vector<RelaxationStep> relaxationSteps (const SessionSpec& spec);

/** Lookahead for the search: the smallest segment end error reachable with `gapSec` left,
    given the track lengths available. Exposed for the tests. */
std::function<double (double)> boundaryErrorEstimator (const std::vector<double>& durationsSec,
                                                       double maxGapSec, double maxTrimSec);

//==============================================================================
/** The target curve planMix aims at for this spec and pool (a styles-only session centres
    on the tempo of the matching tracks), so that the panel draws exactly that. */
TargetCurve sessionCurve (const SessionSpec& spec, const TrackPool& pool,
                          std::optional<double> horizonSec = {});

/** Builds a plan. Never fails on scarce or unsuitable tracks: it relaxes the rules step by
    step and says what it did in `warnings`. Throws std::invalid_argument only when the
    spec breaks validateSpec(). */
MixPlan planMix (const SessionSpec& spec, const TrackPool& pool, const PlannerOptions& options = {});

/** What the user did to the upcoming tracks. */
struct LiveChanges
{
    CostWeights weights;
    int beamWidth = defaultBeamWidth;
    int childrenPerState = defaultChildrenPerState;
    std::optional<double> horizonSec;
    juce::StringArray excludeIds;
    /** More upcoming tracks to keep in place besides the pinned ones. */
    juce::StringArray keepIds;
};

/** Plans again after entry `keepThroughIndex` (inclusive; -1 keeps nothing): what has played
    or is playing stays, pinned upcoming entries (and `keepIds`) stay as anchors, the rest is
    planned anew with `spec`, which may have changed. */
MixPlan replanAfter (const SessionSpec& spec, const TrackPool& pool, const MixPlan& previous,
                     int keepThroughIndex, const LiveChanges& changes = {});

/** Plans again from `fromSec`, keeping every entry that has started and the pinned ones. */
MixPlan replanMix (const SessionSpec& spec, const TrackPool& pool, const MixPlan& previous,
                   double fromSec, const LiveChanges& changes = {});

/** "Otra": replaces one upcoming entry with a similar track. Every other upcoming entry
    stays and the planner fills the gap, so the new one fits the same time and tempo.
    Returns `previous` unchanged when the entry has already started. */
MixPlan swapEntry (const SessionSpec& spec, const TrackPool& pool, const MixPlan& previous,
                   int index, int keepThroughIndex, const LiveChanges& changes = {});

/** Continuous sessions: plans `moreSec` further, keeping everything already planned. */
MixPlan extendPlan (const SessionSpec& spec, const TrackPool& pool, const MixPlan& previous,
                    double moreSec, const LiveChanges& changes = {});

} // namespace bati::autodj
