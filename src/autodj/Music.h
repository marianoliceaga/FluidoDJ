#pragma once

#include "autodj/AutoDjTypes.h"

#include <map>

/** The small pieces AlbumWall's planner is built on: seeded randomness, key and tempo
    distances, the target curve, BPM corrections and the playback timeline. Ported from
    AlbumWall-DJ packages/core/src (random, camelot, tempo, curve, windows, overrides,
    analysis, playback and time). */
namespace bati::autodj
{

/** Rounds halves up, like JavaScript's Math.round, so results match AlbumWall-DJ. */
inline double roundHalfUp (double x) { return std::floor (x + 0.5); }
inline double round2 (double x)      { return roundHalfUp (x * 100.0) / 100.0; }

//==============================================================================
/** Seeded random numbers (mulberry32), the same sequence as AlbumWall-DJ. */
class Rng
{
public:
    explicit Rng (juce::uint32 seed) : state (seed) {}

    /** A float in [0, 1). */
    double next();

    int nextInt (int min, int max) { return min + (int) std::floor (next() * (max - min + 1)); }

private:
    juce::uint32 state;
};

//==============================================================================
/** Steps between two keys on the Camelot wheel: 0 same key, 1 adjacent number or the
    relative major/minor, 2 and up increasingly clashing. */
int camelotDistance (const MusicalKey& a, const MusicalKey& b);

/** Mixing cost in [0, 1] for a key change. */
double keyTransitionCost (const MusicalKey& a, const MusicalKey& b);

//==============================================================================
/** Percent distance from the target band; 0 inside it. */
double bandDeviationPct (double bpm, const TargetPoint& target);

/** Signed percent difference from the target's ideal BPM. */
double idealDeviationPct (double bpm, const TargetPoint& target);

struct EffectiveBpm
{
    double effectiveBpm = 0.0;
    double tempoFactor = 1.0;
    bool operator== (const EffectiveBpm&) const = default;
};

/** How to hear a track against the target: as is, double or half time. Ties go to the
    track's own tempo. */
EffectiveBpm pickEffectiveBpm (double rawBpm, const TargetPoint& target, bool allowHalfDouble);

//==============================================================================
/** Planning horizon of continuous sessions, and the length when none is given. */
inline constexpr double defaultSessionSec = 3600.0;
/** With only a BPM range, "asc" and "desc" reach the far end at this share of the session. */
inline constexpr double shapeRampFraction = 0.7;
inline constexpr double wavePeriodSec = 1200.0;

/** The target BPM band at every instant. `poolBpms` (the tempos of the tracks that match
    the styles) centres a styles-only session; `horizonSec` is the planning length of a
    continuous one. */
TargetCurve buildTargetCurve (const SessionSpec& spec,
                              const std::vector<double>& poolBpms = {},
                              std::optional<double> horizonSec = {});

/** Widest tolerance the relaxation steps may reach. */
inline constexpr double maxRelaxedTolerancePct = 8.0;

/** BPM ranges worth looking for tracks in, one per segment, widened by the largest relaxed
    tolerance, clipped to the global range and merged when they overlap. Empty for a
    styles-only session (any tempo will do). */
std::vector<BpmBand> bpmWindowsFor (const SessionSpec& spec);

/** Every style the session names, overall or per segment, in order and without repeats. */
juce::StringArray stylesOf (const SessionSpec& spec);

//==============================================================================
/** A tempo (and optionally key) the user set by hand for one track. */
struct BpmOverride
{
    double bpm = 0.0;
    MusicalKey key;
    bool operator== (const BpmOverride&) const = default;
};

using BpmOverrides = std::map<juce::String, BpmOverride>;

/** The tracks with the user's corrections: manual values win over any source, at full
    confidence. Tracks without a correction are shared, not copied. */
TrackPool applyOverrides (const TrackPool& tracks, const BpmOverrides& overrides,
                          const juce::String& resolvedAt = juce::Time::getCurrentTime().toISO8601 (true));

/** What AlbumWall keeps from analysing a track's audio. */
struct AnalysisSummary
{
    double bpm = 0.0;          // 0 = no clear beat
    MusicalKey key;
    double bpmConfidence = 0.0; // 0..1
    double keyConfidence = 0.0; // 0..1
    juce::String analyzedAt;
};

/** Below this the detected key is more a guess than a reading, so it is not used. */
inline constexpr double minKeyConfidence = 0.15;

/** Fills in what a track lacks (BPM, key or both) from an analysis. Tags and the source's
    own values always win; the analysed tempo moves an octave when the track's styles say
    so. Returns the same track when nothing changes. */
TrackPtr withAnalysis (const TrackPtr& track, const AnalysisSummary& analysis);

//==============================================================================
/** Time a track takes in the session: its played length minus the overlap with the next. */
double entrySlotEnd (const PlanEntry& entry, double crossfadeSec);

struct TimelineItem
{
    int index = 0;
    /** Session time at which the track starts sounding (at its cue-in point). */
    double startSec = 0.0;
    /** Session time at which it stops (at its cue-out point). */
    double endSec = 0.0;
    double fadeInSec = 0.0, fadeOutSec = 0.0;
};

/** When each planned track sounds and how long it fades: consecutive tracks overlap by the
    plan's crossfade, never more than half of either track. */
std::vector<TimelineItem> playbackTimeline (const MixPlan& plan);

struct Gains
{
    double out = 1.0, in = 0.0;
};

/** Equal-power crossfade gains at `progress` in [0, 1]. */
Gains crossfadeGains (double progress);

/** m:ss, or h:mm:ss from one hour up. Fractions are dropped. */
juce::String formatClock (double totalSec);

} // namespace bati::autodj
