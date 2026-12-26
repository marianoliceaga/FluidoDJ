#include "autodj/Transitions.h"

#include "genre/StyleCatalog.h"

#include <algorithm>
#include <cmath>
#include <set>

namespace bati::autodj
{

//==============================================================================
bool gridCovers (const BeatGrid& grid, double positionSec)
{
    return positionSec >= grid.fromSec - gridMarginSec && positionSec <= grid.toSec + gridMarginSec;
}

double wrapBeats (double beats)
{
    return beats - std::floor (beats + 0.5);
}

PatternAlignment alignPatterns (const std::vector<double>& a, const std::vector<double>& b)
{
    if (a.size() < 3 * patternSteps || b.size() < 3 * patternSteps)
        return {};

    const auto similarity = [&] (int band, int shift)
    {
        double sum = 0.0;
        for (int i = 0; i < patternSteps; ++i)
            sum += a[(size_t) (band * patternSteps + i)] * b[(size_t) (band * patternSteps + (i + shift) % patternSteps)];
        return sum;
    };

    double straight = 0.0, half = 0.0;
    for (int band = 0; band < 3; ++band)
    {
        straight += similarity (band, 0);
        half += similarity (band, patternSteps / 2);
    }

    const auto margin = std::abs (straight - half) / std::max ({ straight, half, 1e-9 });
    return { half > straight ? 0.5 : 0.0, margin };
}

std::optional<BeatMatch> matchBeats (const BeatGrid& out, double outRate, const BeatGrid& incoming)
{
    const auto outBpm = out.bpm * outRate;
    auto bestRate = 0.0, bestMultiple = 0.0;
    auto found = false;

    for (auto multiple : { 1.0, 2.0, 0.5 })
    {
        const auto rate = outBpm / (incoming.bpm * multiple);
        if (! found || std::abs (rate - 1.0) < std::abs (bestRate - 1.0))
        {
            bestRate = rate;
            bestMultiple = multiple;
            found = true;
        }
    }

    if (! found || std::abs (bestRate - 1.0) > maxRateChange)
        return {};

    const auto periodSec = 60.0 / (incoming.bpm * bestMultiple);
    auto shiftBeats = 0.0;
    if (juce::exactlyEqual (bestMultiple, 1.0) && ! out.pattern.empty() && ! incoming.pattern.empty())
    {
        const auto aligned = alignPatterns (out.pattern, incoming.pattern);
        if (aligned.margin >= 0.1)
            shiftBeats = aligned.shiftBeats;
    }

    return BeatMatch { bestRate, periodSec, incoming.beatSec + shiftBeats * periodSec, incoming.map, bestMultiple };
}

double phaseErrorSec (const BeatGrid& out, double outRate, double outPositionSec,
                      const BeatMatch& match, double inPositionSec)
{
    const auto outPeriod = 60.0 / out.bpm;
    const auto outPhase = out.beatAt (outPositionSec);
    const auto inPhase = match.beatAt (inPositionSec);
    return wrapBeats (inPhase - outPhase) * (outPeriod / outRate);
}

double alignedStart (const BeatGrid& out, double outPositionSec, const BeatMatch& match, double fromSec)
{
    const auto outPhase = out.beatAt (outPositionSec);
    const auto frac = outPhase - std::floor (outPhase);
    const auto k = std::ceil (match.beatAt (fromSec) - frac - 1e-9);
    return match.timeOf (k + frac);
}

//==============================================================================
juce::String transitionName (TransitionKind kind)
{
    switch (kind)
    {
        case TransitionKind::fade:     return TRANS ("Fade");
        case TransitionKind::cut:      return TRANS ("Cut");
        case TransitionKind::phrase:   return TRANS ("Phrase mix");
        case TransitionKind::bassSwap: return TRANS ("Bass swap");
        case TransitionKind::drop:     return TRANS ("Drop");
    }
    return {};
}

namespace
{
    /** Silent lead of an incoming track that comes in at once, to put it exactly in place. */
    constexpr double prerollSec = 1.5;
    /** Longest intro skipped to come in where a track gets going (radio edit). */
    constexpr double maxIntroSkipSec = 8.0;
    /** Ramp for instant switches: short enough to sound instant, long enough not to click. */
    constexpr double switchSec = 0.02;
    /** Point of a fade at which the next track comes in. */
    constexpr double fadeEntry = 0.75;
    /** Gain of each track while both play (equal power, a crossfader in the middle). */
    const double centre = std::sqrt (0.5);
    /** A beatmix may take at most this share of the incoming track. */
    constexpr double maxInShare = 0.5;

    /** Styles built on a steady four-on-the-floor kick, where swapping basslines is the
        go-to mix. */
    const std::set<juce::String>& fourOnTheFloor()
    {
        static const std::set<juce::String> set {
            "house", "deep house", "tech house", "progressive house", "tribal house", "acid house",
            "afro house", "future house", "tropical house", "techno", "melodic techno", "minimal techno",
            "hypnotic techno", "acid techno", "minimal", "trance", "disco", "nu disco", "electro",
            "electronic", "hardstyle",
        };
        return set;
    }

    /** Styles of songs (verses, choruses, short intros) that take cuts well. */
    const std::set<juce::String>& songs()
    {
        static const std::set<juce::String> set {
            "hip hop", "hip hop rap", "rap", "trap", "trap latino", "reggaeton", "dembow", "latin",
            "cumbia", "cumbia villera", "cumbia argentina", "cumbia colombiana", "salsa", "merengue",
            "bachata", "vallenato", "pop", "rock", "alternative", "punk", "metal", "funk", "disco",
            "r and b", "r and b soul", "soul", "reggae", "dancehall", "moombahton",
        };
        return set;
    }

    /** Families of the style catalogue counted as four-on-the-floor, or as songs. */
    const std::set<juce::String>& danceFamilies()
    {
        static const std::set<juce::String> set { "House", "Minimal", "Disco y afines", "Techno", "Trance", "Hard Dance" };
        return set;
    }

    const std::set<juce::String>& songFamilies()
    {
        static const std::set<juce::String> set { "Latino y urbano", "Afro y global", "Hip-hop y R&B" };
        return set;
    }

    bool inGroup (const juce::StringArray& list, const std::set<juce::String>& names, const std::set<juce::String>& families)
    {
        return std::any_of (list.begin(), list.end(), [&] (const juce::String& s)
        {
            return names.count (styles::normalise (s)) > 0 || families.count (styles::familyOf (s)) > 0;
        });
    }

    const BeatGrid* usable (const std::optional<BeatGrid>& grid, double at)
    {
        return grid.has_value() && gridCovers (*grid, at) ? &*grid : nullptr;
    }

    double period (const BeatGrid& grid) { return 60.0 / grid.bpm; }

    double beatAtOrBefore (const BeatGrid& grid, double x)
    {
        return grid.timeOf (std::floor (grid.beatAt (x) + 1e-6));
    }

    double nearestBeat (const BeatGrid& grid, double x)
    {
        return grid.timeOf (std::floor (grid.beatAt (x) + 0.5));
    }

    bool startsStrong (const TransitionContext& ctx)
    {
        return ctx.in.loud.has_value() && *ctx.in.loud - ctx.in.start <= maxIntroSkipSec;
    }

    void sortSteps (std::vector<Step>& steps)
    {
        std::stable_sort (steps.begin(), steps.end(), [] (const Step& a, const Step& b) { return a.at < b.at; });
    }

    Step gainStep (double at, DeckRole deck, double to, double sec, GainCurve curve = GainCurve::linear)
    {
        Step s;
        s.at = at;
        s.deck = deck;
        s.gain = Step::Gain { to, sec, curve };
        return s;
    }

    /** Where the incoming track comes in: on its first beat or (`skipIntro`) on its first beat
        at full level when that is a short way in, as a radio edit would. */
    double entryPoint (const TransitionContext& ctx, bool skipIntro)
    {
        const auto start = ctx.in.start;
        const auto target = skipIntro && ctx.in.loud.has_value() && startsStrong (ctx) ? *ctx.in.loud : start;
        const auto* grid = usable (ctx.in.grid, target);
        if (grid == nullptr)
            return target;

        const auto beat = nearestBeat (*grid, target);
        return beat >= start - 1e-6 ? beat : grid->timeOf (std::round (grid->beatAt (beat)) + 1.0);
    }

    /** Brings the incoming track in at its own tempo so that it is at `entry` when the
        outgoing one reaches `at`, after a short silent lead. */
    Script comeIn (const TransitionContext& ctx, TransitionKind kind, double at, double entry)
    {
        const auto lead = std::min (prerollSec, entry);
        Script s;
        s.kind = kind;
        s.beginAt = at - lead * ctx.out.rate;
        s.inStart = entry - lead;
        s.inRate = 1.0;
        s.inLowCut = false;
        s.audibleAt = at;
        s.matched = false;
        return s;
    }

    /** Fade: a bold drop then a slow fade; the next track starts at full volume near the end. */
    Script fade (const TransitionContext& ctx, double fadeSec)
    {
        const auto& out = ctx.out;
        const auto* grid = usable (out.grid, out.end);
        const auto endAt = grid != nullptr ? beatAtOrBefore (*grid, out.end) : out.end;
        const auto fadeStart = endAt - fadeSec * out.rate;
        auto at = fadeStart + fadeEntry * fadeSec * out.rate;
        if (grid != nullptr)
            at = std::min (endAt, std::max (fadeStart, nearestBeat (*grid, at)));

        auto s = comeIn (ctx, TransitionKind::fade, at, entryPoint (ctx, false));
        s.endAt = endAt;
        s.steps = { gainStep (fadeStart, DeckRole::out, 0.0, fadeSec, GainCurve::fadeOut),
                    gainStep (at, DeckRole::in, 1.0, switchSec) };
        sortSteps (s.steps);
        return s;
    }

    /** Cut: an instant switch on the last beat before the outgoing track starts to fade. */
    std::optional<Script> cut (const TransitionContext& ctx)
    {
        const auto* grid = usable (ctx.out.grid, ctx.out.end);
        if (grid == nullptr)
            return {};

        const auto at = beatAtOrBefore (*grid, ctx.out.end);
        auto s = comeIn (ctx, TransitionKind::cut, at, entryPoint (ctx, true));
        s.endAt = at;
        s.steps = { gainStep (at, DeckRole::out, 0.0, switchSec), gainStep (at, DeckRole::in, 1.0, switchSec) };
        return s;
    }

    /** Phrase beatmix and bass swap, counted in beats back from the outgoing track's last
        loud beat. Phrase: 4 silent bars to lock on, 8 bars together, 1 bar to mix out. Bass
        swap: 4 silent bars, 8 bars with the incoming bass removed, swap, then 8 bars where the
        outgoing track, without bass, fades out (its last 4 bars). */
    std::optional<Script> beatmix (const TransitionContext& ctx, bool swap)
    {
        const auto& out = ctx.out;
        const auto* grid = usable (out.grid, out.end);
        if (! ctx.match.has_value() || grid == nullptr || ! ctx.in.grid.has_value())
            return {};

        const auto& match = *ctx.match;
        const auto p = period (*grid);
        const auto beat = p / out.rate;
        const auto x = beatAtOrBefore (*grid, out.end);
        const auto before = [&] (int beats) { return grid->timeOf (grid->beatAt (x) - beats); };
        const auto beginAt = before (swap ? 80 : 52);
        const auto audibleAt = before (swap ? 64 : 36);
        const auto mixOut = before (swap ? 16 : 4);
        if (! gridCovers (*grid, beginAt))
            return {};

        const auto inStart = alignedStart (*grid, beginAt, match, ctx.in.start);
        const auto inLength = (x - beginAt) / out.rate * match.rate;
        if (! gridCovers (*ctx.in.grid, inStart))
            return {};
        if (inStart + inLength > ctx.in.start + (ctx.in.end - ctx.in.start) * maxInShare)
            return {};

        const auto bringIn = (swap ? 4 : 1) * beat;
        Script s;
        s.kind = swap ? TransitionKind::bassSwap : TransitionKind::phrase;
        s.beginAt = beginAt;
        s.inStart = inStart;
        s.inRate = match.rate;
        s.inLowCut = swap;
        s.audibleAt = audibleAt;
        s.endAt = x;
        s.matched = true;
        if (! grid->map.isEmpty() || ! match.map.isEmpty())
            s.follow = BeatFollow { *grid, match };
        s.steps = { gainStep (audibleAt, DeckRole::out, centre, bringIn), gainStep (audibleAt, DeckRole::in, centre, bringIn) };

        if (swap)
        {
            const auto swapAt = before (32);
            Step outBass, inBass;
            outBass.at = inBass.at = swapAt;
            outBass.deck = DeckRole::out;
            outBass.lowCut = true;
            inBass.deck = DeckRole::in;
            inBass.lowCut = false;
            s.steps.push_back (outBass);
            s.steps.push_back (inBass);
        }

        const auto outSec = (x - mixOut) / out.rate;
        s.steps.push_back (gainStep (mixOut, DeckRole::out, 0.0, outSec));
        s.steps.push_back (gainStep (mixOut, DeckRole::in, 1.0, outSec));
        return s;
    }

    /** Build-up on the playing track: high-pass sweep and noise riser, then a beat of silence. */
    std::vector<Step> buildUp (const DropTiming& t, double rate)
    {
        const auto sec = (t.silenceAt - t.startAt) / rate;
        Step sweep;
        sweep.at = t.startAt;
        sweep.deck = DeckRole::out;
        sweep.highPass = Step::HighPass { sweepTopHz, sec };
        sweep.riserSec = sec;
        return { sweep, gainStep (t.silenceAt, DeckRole::out, 0.0, switchSec) };
    }
}

std::vector<TransitionKind> preferredTransitions (const TransitionContext& ctx)
{
    std::vector<TransitionKind> prefs;
    const auto strong = startsStrong (ctx);
    const auto dance = inGroup (ctx.out.styles, fourOnTheFloor(), danceFamilies())
                    && inGroup (ctx.in.styles, fourOnTheFloor(), danceFamilies());

    if (ctx.match.has_value() && dance)
        prefs.insert (prefs.end(), { TransitionKind::bassSwap, TransitionKind::phrase });
    if (ctx.match.has_value() && ! dance)
        prefs.push_back (TransitionKind::phrase);

    const auto bothSongs = inGroup (ctx.out.styles, songs(), songFamilies()) && inGroup (ctx.in.styles, songs(), songFamilies());
    if (ctx.out.grid.has_value() && ctx.in.grid.has_value() && strong && bothSongs)
        prefs.push_back (TransitionKind::cut);

    prefs.push_back (TransitionKind::fade);
    return prefs;
}

double firstAt (const Script& script)
{
    auto first = script.beginAt;
    for (const auto& s : script.steps)
        first = std::min (first, s.at);
    return first;
}

std::optional<Script> buildScript (TransitionKind kind, const TransitionContext& ctx)
{
    switch (kind)
    {
        case TransitionKind::fade:     return fade (ctx, ctx.fadeSec);
        case TransitionKind::cut:      return cut (ctx);
        case TransitionKind::phrase:   return beatmix (ctx, false);
        case TransitionKind::bassSwap: return beatmix (ctx, true);
        case TransitionKind::drop:     return {}; // only on demand: see dropScript()
    }
    return {};
}

Script planTransition (const TransitionContext& ctx)
{
    for (auto kind : preferredTransitions (ctx))
        if (auto script = buildScript (kind, ctx); script.has_value() && firstAt (*script) >= ctx.out.position)
            return *script;

    const auto room = (ctx.out.end - ctx.out.position) / ctx.out.rate;
    return fade (ctx, std::max (0.0, std::min (ctx.fadeSec, room)));
}

//==============================================================================
std::optional<DropTiming> dropTiming (const DropOut& out, double limit)
{
    const auto* grid = usable (out.grid, out.position);
    const auto p = grid != nullptr ? 60.0 / grid->bpmAt (out.position) : (out.bpm > 0.0 ? 60.0 / out.bpm : 0.0);
    if (p <= 0.0)
        return {};

    const auto earliest = out.position + lookaheadSec * out.rate;
    const auto startAt = grid != nullptr ? grid->timeOf (std::floor (grid->beatAt (earliest - 1e-6) + 1e-6) + 1.0) : earliest;
    const auto bars = std::min (dropBars, (int) std::floor ((limit - startAt) / (4.0 * p) + 1e-9));
    if (bars < 1)
        return {};

    if (grid == nullptr)
    {
        const auto dropAt = startAt + bars * 4 * p;
        return DropTiming { startAt, dropAt - p, dropAt, bars };
    }

    const auto first = grid->beatAt (startAt);
    return DropTiming { startAt, grid->timeOf (first + bars * 4 - 1), grid->timeOf (first + bars * 4), bars };
}

Script dropScript (const TransitionContext& ctx, const DropTiming& t)
{
    const auto& drop = ctx.in.drop;
    const auto onDrop = drop.has_value() && *drop >= ctx.in.start && *drop + dropRoomSec <= ctx.in.end;
    auto s = comeIn (ctx, TransitionKind::drop, t.dropAt, onDrop ? *drop : entryPoint (ctx, true));
    s.endAt = t.dropAt;
    s.steps = buildUp (t, ctx.out.rate);
    s.steps.push_back (gainStep (t.dropAt, DeckRole::in, 1.0, switchSec));
    sortSteps (s.steps);
    return s;
}

std::vector<Step> inTrackDropSteps (const DropTiming& t, double rate)
{
    auto steps = buildUp (t, rate);
    auto back = gainStep (t.dropAt, DeckRole::out, 1.0, switchSec);
    back.highPass = Step::HighPass { filterOpenHz, 0.0 };
    steps.push_back (back);
    return steps;
}

double fadeOutCurve (double progress)
{
    const auto p = std::clamp (progress, 0.0, 1.0);
    return p < 0.1 ? 1.0 - 5.0 * p : 0.5 * std::pow ((1.0 - p) / 0.9, 2.0);
}

} // namespace bati::autodj
