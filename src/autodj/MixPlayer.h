#pragma once

#include "autodj/Music.h"
#include "autodj/Transitions.h"

#include <map>

/** Plays an AlbumWall plan on two alternating players, with the transitions of
    Transitions.h. Ported from AlbumWall-DJ apps/web/src/player/engine.ts.

    Everything here runs on the message thread and is driven by tick(), called about ten
    times a second. The players themselves (MixDeck) schedule their changes on the audio
    clock, `delaySec` ahead, so steps land on time even though ticks are coarse. */
namespace bati::autodj
{

/** Where a track can take part in a transition: from where it starts sounding to where it
    stops. */
struct MixPoints
{
    double inSec = 0.0;   // first audible moment (leading silence skipped)
    double outSec = 0.0;  // last clearly audible moment (fade-outs and silence come after)
    double loudSec = 0.0; // first moment at full level
    double endSec = 0.0;  // where the sound really stops
};

/** One planned entry with its playback timing. */
struct MixItem
{
    TimelineItem timing;
    PlanEntry entry;

    int index() const              { return timing.index; }
    const CandidateTrack& track() const { return *entry.track; }
};

std::vector<MixItem> mixItems (const MixPlan&);

//==============================================================================
/** One of the channel's two players. */
class MixDeck
{
public:
    virtual ~MixDeck() = default;

    /** Gets a track ready so that it can start without a gap. */
    virtual void load (const CandidateTrack&) = 0;
    /** Plays from `atSec` (seconds into the track). False when it cannot play; a player may
        also report a failure later through onError. A track still loading starts as soon
        as it is ready. */
    virtual bool play (double atSec) = 0;
    virtual void pause() = 0;
    virtual void resume() = 0;
    /** Stops and lets go of the track. */
    virtual void stop() = 0;
    /** Position in the track, in seconds. */
    virtual double position() const = 0;
    /** Real length of the audio once known (it may differ a little from the catalogue's). */
    virtual std::optional<double> duration() const = 0;
    /** True once the track played to its end. */
    virtual bool ended() const = 0;
    /** Gain at once (0..1). */
    virtual void setGain (double value) = 0;
    /** Equal-power fade from the current gain; in rises to 1, out falls to 0. */
    virtual void fade (bool in, double durationSec) = 0;
    /** Gain to `to` over `durationSec` along `curve`, starting `delaySec` from now. */
    virtual void ramp (double to, double durationSec, double delaySec, GainCurve curve) = 0;
    /** Removes or restores the bass `delaySec` from now (the low EQ all the way down). */
    virtual void setLowCut (bool on, double delaySec) = 0;
    /** The track's levelling gain (apart from fades), reached over `rampSec`. */
    virtual void setLevel (double gain, double rampSec) = 0;
    /** High-pass cutoff to `hz` over `durationSec`, starting `delaySec` from now. */
    virtual void sweepHighPass (double hz, double durationSec, double delaySec) = 0;
    /** Playback speed (1 = as recorded); the pitch is kept. */
    virtual void setRate (double rate) = 0;
    virtual double rate() const = 0;
    /** Jumps to `atSec` without stopping. */
    virtual void seek (double atSec) = 0;

    /** Back to AlbumWall on decks A/B: the player already plays this track (the DJ
        played it); take it as loaded and playing, without touching it. False when it
        cannot (the default). */
    virtual bool adopt (const CandidateTrack&) { return false; }

    /** Take Over: lets go of the player without touching it (it keeps playing). */
    virtual void forget() {}

    /** Called (on the message thread) when the track fails to load or play. */
    std::function<void()> onError;
};

/** What is known about the planned tracks' audio, analysed ahead of time. */
class BeatSource
{
public:
    virtual ~BeatSource() = default;

    /** Grid near the start (out = false) or the end (out = true) of an entry, once analysed. */
    virtual std::optional<BeatGrid> grid (const MixItem&, bool out) const = 0;
    /** Where the entry is audible, once analysed. */
    virtual std::optional<MixPoints> cues (const MixItem&) const { return {}; }
    /** True once the entry's audio could not be read: it can be replaced early. */
    virtual bool unplayable (const MixItem&) const { return false; }
    /** Integrated loudness (LUFS), once analysed. */
    virtual std::optional<double> loudness (const MixItem&) const { return {}; }
    /** Where the entry's first drop lands (its first full kick after a build-up), once
        analysed and when it has one. */
    virtual std::optional<double> firstDrop (const MixItem&) const { return {}; }
    /** Starts analysing an entry, ahead of its transitions. */
    virtual void prepare (const MixItem&) = 0;
};

/** Sounds that are not tracks, mixed into the channel. */
class Effects
{
public:
    virtual ~Effects() = default;
    /** A noise riser swelling for `durationSec` from `delaySec` from now, cut at its end. */
    virtual void riser (double durationSec, double delaySec) = 0;
    /** Silences any riser at once. */
    virtual void cancel() = 0;
};

/** Asked when entry `index` cannot be played: a new plan with another track in that slot,
    or nothing (the entry is then skipped). */
using Replacer = std::function<std::optional<MixPlan> (int index)>;

/** Loudness every track is levelled to, and the most a quiet track is turned up. */
inline constexpr double targetLufs = -14.0;
inline constexpr double maxBoostDb = 6.0;

/** Gain that brings a track of `lufs` to targetLufs, boosting by maxBoostDb at most. */
double levelGain (double lufs);

enum class DropMode { next, here };

struct PlayerState
{
    enum class Status { idle, playing, paused, ended };

    Status status = Status::idle;
    /** Entry in charge (the one fading in during a transition). */
    int index = 0;
    /** Session time according to the current entry. */
    double sessionSec = 0.0;
    /** The incoming track is held on the beat of the outgoing one. */
    bool beatMatched = false;
    /** Tempo change on the current track, in percent (0 = as recorded). */
    double tempoPct = 0.0;
    std::optional<TransitionKind> transition;
    /** The transition planned into the next track (it may change as audio gets analysed). */
    std::optional<TransitionKind> nextTransition;
    struct CanDrop { bool next = false, here = false; bool operator== (const CanDrop&) const = default; } canDrop;
    std::optional<DropMode> drop;
    /** For the user, translated, raised by this change only (a skipped track...). */
    juce::String notice;
};

//==============================================================================
class MixPlayer
{
public:
    using DeckFactory = std::function<std::unique_ptr<MixDeck>()>;

    MixPlayer (DeckFactory, std::function<void (const PlayerState&)> onChange,
               BeatSource* beats = nullptr, Effects* effects = nullptr);

    const PlayerState& snapshot() const { return state; }

    void setReplacer (Replacer r) { replacer = std::move (r); }

    /** Beatmixes (tempo matched to the outgoing track) on or off, from the next transition. */
    void setBeatSync (bool on) { beatSync = on; }

    /** Levelling of every track to targetLufs on or off; what plays follows gently. */
    void setNormalize (bool on);

    void load (const MixPlan&);

    /** A replanned version of the same session, without interrupting what sounds. When the
        current entry is no longer in the same place, the plan is loaded from scratch. */
    void update (const MixPlan&);

    /** Starts at `index` (default: the beginning), or resumes when paused and no index is given. */
    void play (std::optional<int> index = {});
    void pause();

    /** Back to AlbumWall: plays entry `index` from `atSec` at `rate` (the tempo a deck had
        it at, kept until the next transition) and, when given, at a fixed levelling gain
        instead of the normalised one (the level it had on the deck). With `adoptDeck`,
        that player already plays the track and is taken as it is (MixDeck::adopt);
        the other one is left alone until the next track needs it. */
    void resumeAt (int index, double atSec, double rate, std::optional<double> fixedLevel = {},
                   std::optional<int> adoptDeck = {});

    /** Take Over: lets go of the players without touching them (what plays goes on
        playing) and becomes idle; the plan stays loaded. */
    void detach();

    /** Next track now, with a short fade. A next track that was getting ready (silent) is
        brought in instead of skipped. */
    void skip();
    void stop();

    /** One scheduler step. */
    void tick();

    /** A drop from the next beat: build-up, a beat of silence, then the next track (next) or
        this one again (here) in full. False when that drop is not possible now. */
    bool drop (DropMode);

    /** The player of the entry in charge (0 or 1), or -1 when none. */
    int currentDeck() const
    {
        if (! current)
            return -1;
        return current->deck == decks[0].get() ? 0 : 1;
    }

    /** The players, for the panel and the tests. */
    MixDeck& getDeck (int i) { return *decks[(size_t) i]; }

private:
    struct Active
    {
        MixItem item;
        MixDeck* deck = nullptr;
    };

    struct StartAt
    {
        double sec = 0.0, rate = 1.0;
        bool lowCut = false;
        bool adopt = false;
    };

    struct Mix
    {
        int id = 0;
        Script script;
        int next = 0;
        juce::String trackId;
        Active from;
        std::optional<Active> to;
        size_t applied = 0;
        bool started = false;
        std::optional<double> startedAt;
        int ticks = 0;
        int seeks = 0;
        std::optional<double> lastPosition;
        struct Jump { int tick; double target; };
        std::optional<Jump> jump;
        double leadSec = 0.0;
    };

    struct InTrackDrop
    {
        MixDeck* deck = nullptr;
        std::vector<Step> steps;
        size_t applied = 0;
        double dropAt = 0.0;
    };

    PlayerState::CanDrop dropOptions() const;
    std::optional<DropTiming> dropTimingFor (const Active&, DropMode) const;
    void emitCanDrop();
    void driveInTrack();
    void cancelDrop();
    void advance (const Active&);
    void startMix (const Active& current, int next, const MixItem& incoming, Script script);
    void announce (std::optional<TransitionKind>);
    TransitionContext contextFor (const Active& from, const MixItem& item) const;
    void drive();
    void apply (const Step&, MixDeck&, double delaySec);
    void beginMix (double position);
    void abandonMix();
    double endOf (const Active&) const;
    double startOf (const MixItem&) const;
    bool reachedEnd (const Active&) const;
    void handOver (Active from, double fadeSec);
    void begin (int index, double gain, double fadeInSec, std::optional<StartAt> start = {});
    double levelFor (const MixItem&) const;
    void level();
    void prepareAfter (const MixItem&);
    void steer();
    void failed (MixDeck*);
    void replaceUnplayableNext (const Active&);
    std::optional<MixItem> replace (int index);
    void release (const Active&);
    void finishOutgoing();
    void finish();
    std::optional<int> nextPlayable (int from) const;
    void stopDecks();
    void clearActive();
    void emit (const std::function<void (PlayerState&)>& change, const juce::String& notice = {});

    std::vector<MixItem> items;
    std::array<std::unique_ptr<MixDeck>, 2> decks;
    int freeDeck = 0;
    std::optional<Active> current, outgoing;
    std::optional<Mix> mix;
    int mixCount = 0;
    MixDeck* returning = nullptr;
    bool beatSync = true;
    bool normalize = true;
    std::map<MixDeck*, double> levels;
    std::map<int, double> fixedLevels; // by entry index
    std::optional<InTrackDrop> inTrack;
    std::optional<double> plannedAt;
    Replacer replacer;
    std::map<int, int> replacements;
    PlayerState state;

    std::function<void (const PlayerState&)> onChange;
    BeatSource* beats = nullptr;
    Effects* effects = nullptr;
};

} // namespace bati::autodj
