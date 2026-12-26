#pragma once

#include <juce_core/juce_core.h>

#include "library/TempoMap.h"

#include <optional>
#include <vector>

/** How AlbumWall goes from one track to the next: beat matching, the choice of transition
    and its timing, and the Drop. Pure calculation: the channel's players follow the steps.
    Ported from AlbumWall-DJ apps/web/src/player (beats.ts and transitions.ts) and
    packages/analysis/src/pattern.ts. */
namespace bati::autodj
{

//==============================================================================
/** Where the beats of a track fall, measured on part of it. */
struct BeatGrid
{
    /** Tempo of the track itself (at playback rate 1). */
    double bpm = 0.0;
    /** Time of one beat, in seconds into the track. */
    double beatSec = 0.0;
    /** The stretch the grid was measured on; it holds a little beyond. */
    double fromSec = 0.0, toSec = 0.0;
    /** Rhythm fingerprint (3 bands x 16 steps per beat) to tell beats from off-beats
        between two tracks. Empty when unknown. */
    std::vector<double> pattern;
    /** The markers of a track whose tempo varies: the beats fall where they say, and `bpm`
        is the average of the stretch. Empty for a steady tempo. */
    TempoMap map {};

    double beatAt (double sec) const { return map.isEmpty() ? (sec - beatSec) * bpm / 60.0 : map.beatAt (sec); }
    double timeOf (double beat) const { return map.isEmpty() ? beatSec + beat * 60.0 / bpm : map.timeOfBeat (beat); }
    double bpmAt (double sec) const { return map.isEmpty() ? bpm : map.bpmAt (sec); }
};

/** Largest tempo change applied to line up two tracks (DJ pitch faders usually go to 8 %). */
inline constexpr double maxRateChange = 0.08;
/** How far outside its measured stretch a grid is still trusted. */
inline constexpr double gridMarginSec = 10.0;
inline constexpr int patternSteps = 16;

bool gridCovers (const BeatGrid& grid, double positionSec);

/** Wraps a phase difference to [-0.5, 0.5) beats. */
double wrapBeats (double beats);

/** Whether track B's grid should move half a beat to line up with track A's, comparing
    their rhythm patterns band by band. `margin` (0..1) says how clear the choice was. */
struct PatternAlignment
{
    double shiftBeats = 0.0; // 0 or 0.5
    double margin = 0.0;
};

PatternAlignment alignPatterns (const std::vector<double>& a, const std::vector<double>& b);

/** How the incoming track must play for its beats to land on the outgoing ones. */
struct BeatMatch
{
    /** Playback rate for the incoming track. */
    double rate = 1.0;
    /** Incoming beat period in its own seconds (a half-time track counts half beats). */
    double periodSec = 0.5;
    /** Incoming grid anchor, moved half a beat when its rhythm says it sat on off-beats. */
    double anchorSec = 0.0;
    /** The incoming markers when its tempo varies, and how many of the beats counted here
        go in each of theirs (2 when it is matched at double time). */
    TempoMap map {};
    double multiple = 1.0;

    double beatAt (double sec) const { return map.isEmpty() ? (sec - anchorSec) / periodSec : map.beatAt (sec) * multiple; }
    double timeOf (double beat) const { return map.isEmpty() ? anchorSec + beat * periodSec : map.timeOfBeat (beat / multiple); }
    double periodAt (double sec) const { return map.isEmpty() ? periodSec : 60.0 / (map.bpmAt (sec) * multiple); }
};

/** Beats of two tracks tied together through a beatmix where either tempo varies. */
struct BeatFollow
{
    BeatGrid out;
    BeatMatch in;
};

/** Tempo match between the outgoing track (playing at `outRate`) and the incoming one,
    allowing half and double time. Empty when that takes more than maxRateChange. */
std::optional<BeatMatch> matchBeats (const BeatGrid& out, double outRate, const BeatGrid& incoming);

/** How far the incoming beats are ahead (positive) or behind the outgoing ones, in
    wall-clock seconds, given both track positions. */
double phaseErrorSec (const BeatGrid& out, double outRate, double outPositionSec,
                      const BeatMatch& match, double inPositionSec);

/** First position at or after `fromSec` where the incoming track is in phase. */
double alignedStart (const BeatGrid& out, double outPositionSec, const BeatMatch& match, double fromSec);

//==============================================================================
/** The transitions:
    - fade: the outgoing track drops quickly, then fades slowly; the next one starts at full
      volume on a beat as the old one disappears. Works across tempos and genres.
    - cut: on a beat near the end of the outgoing track, the next one takes over at once.
    - phrase: the next track starts silently on the beat, plays together with the outgoing
      one for a phrase (8 bars), then the outgoing one is mixed out.
    - bassSwap: a longer beatmix; the next track comes in without bass, after a phrase the
      basslines swap, and the outgoing track, now without bass, fades out over another.
    - drop: a build-up on the playing track, a beat of silence, and the next track lands on
      its first drop. */
enum class TransitionKind { fade, cut, phrase, bassSwap, drop };

/** Name for the panel, translated. */
juce::String transitionName (TransitionKind);

enum class GainCurve { linear, fadeOut };
enum class DeckRole { in, out };

/** One change on a player, when the outgoing track reaches `at` (its own seconds). */
struct Step
{
    double at = 0.0;
    DeckRole deck = DeckRole::out;

    struct Gain { double to = 0.0, sec = 0.0; GainCurve curve = GainCurve::linear; };
    struct HighPass { double hz = 0.0, sec = 0.0; };

    std::optional<Gain> gain;
    /** Bass removed (true) or restored (false), like a mixer's low EQ down or back to noon. */
    std::optional<bool> lowCut;
    /** High-pass filter cutoff moving to `hz` over `sec` (filterOpenHz lets all through). */
    std::optional<HighPass> highPass;
    /** A noise riser swelling for this many seconds, cut at its end. */
    std::optional<double> riserSec;
};

/** How a transition plays out. Every point is a position of the outgoing track, so a slow
    start, a pause or a change of speed never puts the steps out of place. */
struct Script
{
    TransitionKind kind = TransitionKind::fade;
    /** Where the incoming track starts playing, silent at first. */
    double beginAt = 0.0;
    /** Incoming position at that moment. */
    double inStart = 0.0;
    /** Incoming playback rate (the outgoing tempo for beatmixes, 1 otherwise). */
    double inRate = 1.0;
    /** The incoming track starts without bass. */
    bool inLowCut = false;
    /** Until here the incoming track is silent, so its position may still be corrected. */
    double audibleAt = 0.0;
    /** Where the outgoing track has gone and is released. */
    double endAt = 0.0;
    /** Beatmix: the incoming track is kept on the beat while both sound. */
    bool matched = false;
    /** Beatmix where a tempo varies: the incoming rate follows the beats instead of staying
        at inRate. */
    std::optional<BeatFollow> follow {};
    /** Ordered by `at`; incoming steps never come before beginAt. */
    std::vector<Step> steps;
};

struct TransitionContext
{
    struct Out
    {
        double position = 0.0;
        double rate = 1.0;
        /** Last clearly audible point. */
        double end = 0.0;
        std::optional<BeatGrid> grid;
        juce::StringArray styles;
    } out;

    struct In
    {
        /** First audible point. */
        double start = 0.0;
        /** First point at full level, when known. */
        std::optional<double> loud;
        /** Its first drop (first full kick after a build-up), when known. */
        std::optional<double> drop;
        /** End of its playable part. */
        double end = 0.0;
        std::optional<BeatGrid> grid;
        juce::StringArray styles;
    } in;

    /** How the incoming track lines up with the outgoing one, when tempos can be matched. */
    std::optional<BeatMatch> match;
    /** The session's crossfade, in seconds (more than 0). */
    double fadeSec = 8.0;
};

/** Steps are sent this far ahead, on the audio clock, so that they land on time. */
inline constexpr double lookaheadSec = 0.3;

/** The transitions that suit two tracks, best first; the fade, which always works, last.
    Beatmixes need tempos that match: between four-on-the-floor styles the bass swap comes
    first, otherwise the phrase beatmix. Songs with known beats are cut on the beat when the
    next one starts strong. Anything else, or with the analysis missing, fades. */
std::vector<TransitionKind> preferredTransitions (const TransitionContext&);

/** First point of a script, where it has to be under way. */
double firstAt (const Script&);

/** The best transition that still fits in what is left of the outgoing track. The fade
    always does: when even it no longer fits (a late decision), it is shortened. */
Script planTransition (const TransitionContext&);

/** The script of one kind of transition, or empty when the tracks do not allow it (the drop
    only comes from dropScript). */
std::optional<Script> buildScript (TransitionKind, const TransitionContext&);

//==============================================================================
/** Drops: a build-up of this many bars at most, from the next beat, ended by one beat of
    silence. */
inline constexpr int dropBars = 8;
/** Music a drop into the next track has to leave after its landing point. */
inline constexpr double dropRoomSec = 60.0;
/** High-pass cutoff with the filter open (inaudible), where the build-up's sweep ends. */
inline constexpr double filterOpenHz = 10.0;
inline constexpr double sweepTopHz = 1200.0;

/** When a drop pressed now builds up and lands; positions of the playing track. */
struct DropTiming
{
    double startAt = 0.0;   // build-up start: the next beat
    double silenceAt = 0.0; // one beat of silence before the drop
    double dropAt = 0.0;    // the next track (or this one, back in full) lands here
    int bars = 0;
};

struct DropOut
{
    double position = 0.0;
    double rate = 1.0;
    std::optional<BeatGrid> grid;
    double bpm = 0.0; // the catalogue tempo, used without a grid; 0 = unknown
};

/** Timing of a drop pressed at `out.position`: from the next beat, dropBars bars of build-up
    or as many whole bars as fit before `limit`; empty when not even one does. Without a beat
    grid the bars follow `bpm` from the press. */
std::optional<DropTiming> dropTiming (const DropOut& out, double limit);

/** Drop into the next track: it lands at full volume, at its own tempo, on its first drop
    (the first full kick after its first build-up). A track without one, or whose drop is too
    late to leave dropRoomSec to play, lands where it gets loud, as a cut would bring it in. */
Script dropScript (const TransitionContext&, const DropTiming&);

/** Drop inside the playing track: after the build-up and the silence it comes back in full. */
std::vector<Step> inTrackDropSteps (const DropTiming&, double rate);

/** Gain of a fade-out at `progress` (0..1): a bold 6 dB drop in the first tenth, so that
    everyone hears the track is going, then a slow fade to silence. */
double fadeOutCurve (double progress);

} // namespace bati::autodj
