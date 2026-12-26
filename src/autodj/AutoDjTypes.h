#pragma once

#include <juce_core/juce_core.h>

#include "library/TempoMap.h"
#include "library/MusicalKey.h"

#include <functional>
#include <memory>
#include <optional>
#include <vector>

/** AlbumWall's domain model, ported from AlbumWall-DJ (packages/core/src/types.ts).
    Times are in seconds throughout. */
namespace bati::autodj
{

/** The tempo a segment asks for: one value, a ramp from one value to another, or any
    value inside a range. */
struct BpmSpec
{
    enum class Kind { fixed, ramp, range };

    Kind kind = Kind::fixed;
    double from = 0.0; // fixed: the value; ramp: start; range: minimum
    double to = 0.0;   // fixed: the value; ramp: end;   range: maximum

    static BpmSpec fixed (double bpm)              { return { Kind::fixed, bpm, bpm }; }
    static BpmSpec ramp (double start, double end) { return { Kind::ramp, start, end }; }
    static BpmSpec range (double min, double max)  { return { Kind::range, min, max }; }

    bool operator== (const BpmSpec&) const = default;
};

struct SegmentSpec
{
    double durationSec = 0.0;
    BpmSpec bpm;
    /** Normalised style names for this segment; empty uses the session's styles. */
    juce::StringArray styles;

    bool operator== (const SegmentSpec&) const = default;
};

enum class CurveShape { asc, flat, desc, wave };

struct BpmBand
{
    double min = 0.0, max = 0.0;
    bool operator== (const BpmBand&) const = default;
};

/** What the AlbumWall form asks for. */
struct SessionSpec
{
    /** Normalised style names; empty means "any style". */
    juce::StringArray styles;
    /** Hard filter on the BPM a track is heard at. */
    std::optional<BpmBand> bpmRange;
    /** Length for sessions without segments; unset is one hour. Ignored when infinite. */
    std::optional<double> durationSec;
    /** Continuous session: planned an hour ahead at a time and extended on the go. */
    bool infinite = false;
    std::vector<SegmentSpec> segments;
    CurveShape shape = CurveShape::asc;
    double bpmTolerancePct = 3.0;
    bool allowHalfDouble = true;
    /** Most a track's end may be cut to land a segment boundary; 0 disables trimming. */
    double maxTrimSec = 0.0;
    /** Seconds each transition overlaps the next track (0 = back to back). The planner
        counts every track as its length minus this, so segment ends stay right once the
        transitions overlap. */
    double crossfadeSec = 0.0;
    juce::uint32 seed = 1;
    /** Playlist only: the pool's tracks that are not fallback ones come from the chosen
        playlists. They are not held to bpmRange (the curve still applies), and the curve
        of a session without a BPM centres on them alone. */
    bool playlist = false;
};

/** Acceptable BPM band at a given instant, with the preferred value inside it. */
struct TargetPoint
{
    double ideal = 0.0, min = 0.0, max = 0.0;
    bool operator== (const TargetPoint&) const = default;
};

/** The target BPM band for every instant of a session. */
struct TargetCurve
{
    /** Planning length; for continuous sessions, the planning horizon. */
    double durationSec = 0.0;
    bool infinite = false;
    /** Cumulative segment end times; the last one equals durationSec. */
    std::vector<double> boundariesSec;
    std::function<TargetPoint (double)> pointAt;

    TargetPoint at (double tSec) const { return pointAt (tSec); }

    int segmentAt (double tSec) const
    {
        for (size_t i = 0; i < boundariesSec.size(); ++i)
            if (tSec < boundariesSec[i])
                return (int) i;

        return (int) boundariesSec.size() - 1;
    }
};

/** A track's tempo and key, and where they come from. */
struct BpmInfo
{
    double bpm = 0.0;
    MusicalKey key;            // invalid when unknown
    juce::String source;       // "manual", "tags", "analysis", "audius", "synthetic"...
    double confidence = 0.0;   // 0..1
    /** The value was corrected x2 or x1/2 using the style's typical tempo range. */
    bool octaveAdjusted = false;
    juce::String resolvedAt;   // ISO 8601

    bool operator== (const BpmInfo&) const = default;
};

/** A track AlbumWall may plan with. */
struct CandidateTrack
{
    /** Unique across sources, prefixed with the source ("audius:...", "local:..."). */
    juce::String id;
    juce::String provider;     // "local", "library", "audius", "archive", "synthetic"
    /** Where the player gets the audio: a file path or a stream address. */
    juce::String location;
    juce::String title;
    juce::StringArray artists;
    double durationSec = 0.0;
    /** The styles of the searches that found it, plus its own genre. */
    juce::StringArray styles;
    std::optional<BpmInfo> bpm;
    /** Its beat grid when the library knows that its tempo varies; empty otherwise. */
    TempoMap tempoMap;
    /** False when the track has no audio the player can reach. */
    bool playable = true;
    /** A stand-in from outside the session's chosen playlists: planned only when no
        playlist track fits (or none is left). */
    bool fallback = false;

    bool operator== (const CandidateTrack&) const = default;
};

using TrackPtr = std::shared_ptr<const CandidateTrack>;
using TrackPool = std::vector<TrackPtr>;

/** One placed track of a plan. */
struct PlanEntry
{
    TrackPtr track;
    /** Start time within the session. */
    double startSec = 0.0;
    /** Play window inside the track; 0 and its duration when untrimmed. */
    double cueInSec = 0.0, cueOutSec = 0.0;
    double effectiveBpm = 0.0;
    double tempoFactor = 1.0; // 0.5, 1 or 2
    double targetBpm = 0.0;
    double deviationPct = 0.0;
    int segmentIndex = 0;
    bool pinned = false;
    /** Played from a deck after the DJ mixed by hand ("Back to AlbumWall"): it starts at
        startSec, whatever the entries before it last, and nothing fades into it. */
    bool resumed = false;

    const CandidateTrack& getTrack() const { return *track; }

    bool operator== (const PlanEntry& other) const
    {
        const auto sameTrack = track == other.track || (track != nullptr && other.track != nullptr && *track == *other.track);
        const auto eq = [] (double a, double b) { return juce::exactlyEqual (a, b); };
        return sameTrack && eq (startSec, other.startSec) && eq (cueInSec, other.cueInSec) && eq (cueOutSec, other.cueOutSec)
            && eq (effectiveBpm, other.effectiveBpm) && eq (tempoFactor, other.tempoFactor) && eq (targetBpm, other.targetBpm)
            && eq (deviationPct, other.deviationPct) && segmentIndex == other.segmentIndex && pinned == other.pinned && resumed == other.resumed;
    }
};

struct PlanWarning
{
    enum class Code { relaxed, incomplete, boundaryOff, missingBpm, horizon, shortSegment };

    Code code = Code::relaxed;
    /** For the user, translated. */
    juce::String message;
    int segmentIndex = -1;

    bool operator== (const PlanWarning&) const = default;
};

struct SegmentSummary
{
    double requestedEndSec = 0.0, actualEndSec = 0.0, meanBpm = 0.0;
    bool operator== (const SegmentSummary&) const = default;
};

struct MixPlan
{
    /** Planned length; for continuous sessions, the planning horizon. */
    double durationSec = 0.0;
    bool infinite = false;
    /** Overlap between consecutive tracks the plan was built for. */
    double crossfadeSec = 0.0;
    std::vector<PlanEntry> entries;
    std::vector<SegmentSummary> segments;
    std::vector<PlanWarning> warnings;
    /** Relaxation steps applied, in order ("tolerance-5", "halftime"...). */
    juce::StringArray relaxations;
    juce::uint32 seed = 1;

    bool operator== (const MixPlan&) const = default;
};

} // namespace bati::autodj
