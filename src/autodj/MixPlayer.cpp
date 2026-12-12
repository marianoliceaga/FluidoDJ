#include "autodj/MixPlayer.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace bati::autodj
{

namespace
{
    constexpr double infinity = std::numeric_limits<double>::infinity();

    /** A level that arrives once a track is already playing is reached this gently. */
    constexpr double levelRampSec = 2.0;
    /** Level changes smaller than this are not worth applying. */
    constexpr double levelStepDb = 0.1;
    /** Tracks that may be tried in one slot before giving up and skipping it. */
    constexpr int maxReplacements = 3;

    constexpr double tickSec = 0.1;
    /** Fade used when the user skips: quick, whatever the planned crossfade. */
    constexpr double skipFadeSec = 2.0;
    /** Keeping the incoming track in place. While it is still silent an error is fixed by
        jumping; after that, in beatmixes, only by nudging its speed, like a DJ touching the
        jog wheel. */
    constexpr double seekErrorSec = 0.03;
    constexpr int maxSeeks = 3;
    constexpr double maxLeadSec = 0.5;
    /** Speed nudge: removes the error over about this long, within these limits. Errors under
        the dead band are left alone, so that clock jitter does not make the tempo wobble. */
    constexpr double quietLockSec = 1.0;
    constexpr double audibleLockSec = 2.0;
    constexpr double quietNudge = 0.04;
    constexpr double audibleNudge = 0.01;
    constexpr double deadBandSec = 0.004;
    /** After the fade the new track eases back to its own tempo at this much per second. */
    constexpr double returnPerSec = 0.0025;

    const PlayerState::CanDrop noDrop {};
}

std::vector<MixItem> mixItems (const MixPlan& plan)
{
    std::vector<MixItem> items;
    const auto timeline = playbackTimeline (plan);
    items.reserve (timeline.size());

    for (const auto& t : timeline)
        items.push_back ({ t, plan.entries[(size_t) t.index] });

    return items;
}

double levelGain (double lufs)
{
    return std::pow (10.0, std::min (maxBoostDb, targetLufs - lufs) / 20.0);
}

//==============================================================================
MixPlayer::MixPlayer (DeckFactory createDeck, std::function<void (const PlayerState&)> changed,
                      BeatSource* beatSource, Effects* fx)
    : onChange (std::move (changed)), beats (beatSource), effects (fx)
{
    for (auto& deck : decks)
    {
        deck = createDeck();
        auto* d = deck.get();
        d->onError = [this, d] { failed (d); };
    }
}

void MixPlayer::setNormalize (bool on)
{
    normalize = on;
    level();
}

void MixPlayer::load (const MixPlan& plan)
{
    stop();
    items = mixItems (plan);
    replacements.clear();
    fixedLevels.clear();
    emit ([this] (PlayerState& s)
    {
        s.status = PlayerState::Status::idle;
        s.index = 0;
        s.sessionSec = items.empty() ? 0.0 : items.front().timing.startSec;
        s.beatMatched = false;
        s.tempoPct = 0.0;
        s.transition.reset();
        s.nextTransition.reset();
        s.canDrop = noDrop;
        s.drop.reset();
    });
}

void MixPlayer::update (const MixPlan& plan)
{
    auto next = mixItems (plan);
    const auto same = [&next] (const std::optional<Active>& active)
    {
        if (! active)
            return true;

        const auto i = (size_t) active->item.index();
        return i < next.size() && next[i].track().id == active->item.track().id;
    };

    if (! same (current) || ! same (outgoing))
    {
        load (plan);
        return;
    }

    items = std::move (next);

    if (current)
    {
        current->item = items[(size_t) current->item.index()];
        prepareAfter (current->item);
    }

    if (outgoing)
        outgoing->item = items[(size_t) outgoing->item.index()];
}

void MixPlayer::play (std::optional<int> index)
{
    if (! index && state.status == PlayerState::Status::paused)
    {
        if (current)  current->deck->resume();
        if (outgoing) outgoing->deck->resume();
        emit ([] (PlayerState& s) { s.status = PlayerState::Status::playing; });
        return;
    }

    stopDecks();
    const auto start = nextPlayable (index.value_or (0));

    if (! start)
    {
        emit ([] (PlayerState& s) { s.status = PlayerState::Status::ended; },
              TRANS ("No track in the session has audio."));
        return;
    }

    emit ([] (PlayerState& s) { s.status = PlayerState::Status::playing; });
    begin (*start, 1.0, 0.0);
}

void MixPlayer::resumeAt (int index, double atSec, double rate, std::optional<double> fixedLevel, std::optional<int> adoptDeck)
{
    if (index < 0 || index >= (int) items.size())
        return;

    if (adoptDeck)
    {
        // The track plays already: nothing may stop it.
        for (auto& deck : decks)
            deck->forget();
        clearActive();
        freeDeck = juce::jlimit (0, 1, *adoptDeck);
    }
    else
    {
        stopDecks();
    }

    if (fixedLevel)
        fixedLevels[index] = *fixedLevel;
    else
        fixedLevels.erase (index);

    emit ([] (PlayerState& s) { s.status = PlayerState::Status::playing; });
    begin (index, 1.0, 0.0, StartAt { atSec, rate, false, adoptDeck.has_value() });
}

void MixPlayer::detach()
{
    for (auto& deck : decks)
        deck->forget();

    clearActive();

    if (state.status != PlayerState::Status::idle)
        emit ([] (PlayerState& s)
        {
            s.status = PlayerState::Status::idle;
            s.beatMatched = false;
            s.tempoPct = 0.0;
            s.transition.reset();
            s.nextTransition.reset();
            s.canDrop = noDrop;
            s.drop.reset();
        });
}

void MixPlayer::pause()
{
    if (state.status != PlayerState::Status::playing)
        return;

    cancelDrop();
    if (current)  current->deck->pause();
    if (outgoing) outgoing->deck->pause();
    emit ([] (PlayerState& s) { s.status = PlayerState::Status::paused; s.canDrop = noDrop; });
}

void MixPlayer::skip()
{
    if (! current || state.status != PlayerState::Status::playing)
        return;

    const auto active = *current;
    const auto silent = mix && mix->to && mix->from.deck->position() < mix->script.audibleAt;
    cancelDrop();
    abandonMix();

    if (silent && outgoing)
    {
        outgoing->deck->fade (false, skipFadeSec);
        active.deck->fade (true, skipFadeSec);
        return;
    }

    finishOutgoing();
    const auto planned = active.item.timing.fadeOutSec;
    handOver (active, planned > 0.0 ? std::min (skipFadeSec, planned) : 0.0);
}

void MixPlayer::stop()
{
    stopDecks();

    if (state.status != PlayerState::Status::idle)
        emit ([] (PlayerState& s)
        {
            s.status = PlayerState::Status::idle;
            s.index = 0;
            s.beatMatched = false;
            s.tempoPct = 0.0;
            s.transition.reset();
            s.nextTransition.reset();
            s.canDrop = noDrop;
            s.drop.reset();
        });
}

void MixPlayer::tick()
{
    if (state.status != PlayerState::Status::playing)
        return;

    if (mix && mix->startedAt && ! mix->started)
    {
        mix->started = true;
        mix->jump = Mix::Jump { mix->ticks, *mix->startedAt };
    }

    if (outgoing && reachedEnd (*outgoing))
        finishOutgoing();

    if (mix)
        drive();

    if (inTrack)
        driveInTrack();

    if (! current)
    {
        if (! outgoing)
            finish();
        return;
    }

    steer();
    level();
    replaceUnplayableNext (*current);

    if (! current)
        return;

    const auto& item = current->item;
    auto* deck = current->deck;
    const auto played = deck->position() - item.entry.cueInSec;
    const auto sessionSec = item.timing.startSec + played;
    const auto matched = mix && mix->to && mix->started && mix->script.matched;
    const auto tempoPct = roundHalfUp ((deck->rate() - 1.0) * 1000.0) / 10.0;
    const auto kind = mix ? std::optional<TransitionKind> (mix->script.kind) : std::nullopt;
    const auto dropping = mix && mix->script.kind == TransitionKind::drop ? std::optional<DropMode> (DropMode::next)
                        : inTrack ? std::optional<DropMode> (DropMode::here)
                                  : std::nullopt;

    emit ([&] (PlayerState& s)
    {
        s.sessionSec = sessionSec;
        s.beatMatched = matched;
        s.tempoPct = tempoPct;
        s.transition = kind;
        s.drop = dropping;
    });

    if (! mix && ! inTrack)
        advance (*current);

    emitCanDrop();
}

bool MixPlayer::drop (DropMode mode)
{
    if (! current)
        return false;

    const auto options = dropOptions();
    if (! (mode == DropMode::next ? options.next : options.here))
        return false;

    const auto active = *current;
    const auto timing = dropTimingFor (active, mode);
    if (! timing)
        return false;

    if (mode == DropMode::here)
    {
        inTrack = InTrackDrop { active.deck, inTrackDropSteps (*timing, active.deck->rate()), 0, timing->dropAt };
        emit ([] (PlayerState& s) { s.drop = DropMode::here; s.nextTransition.reset(); });
        driveInTrack();
    }
    else
    {
        const auto next = *nextPlayable (active.item.index() + 1);
        const auto incoming = items[(size_t) next];
        startMix (active, next, incoming, dropScript (contextFor (active, incoming), *timing));
        emit ([] (PlayerState& s) { s.drop = DropMode::next; });
    }

    emitCanDrop();
    return true;
}

PlayerState::CanDrop MixPlayer::dropOptions() const
{
    if (state.status != PlayerState::Status::playing || ! current || mix || inTrack || outgoing)
        return noDrop;

    const auto hasNext = nextPlayable (current->item.index() + 1).has_value();
    return { hasNext && dropTimingFor (*current, DropMode::next).has_value(),
             dropTimingFor (*current, DropMode::here).has_value() };
}

std::optional<DropTiming> MixPlayer::dropTimingFor (const Active& active, DropMode mode) const
{
    const auto end = endOf (active);
    const auto limit = mode == DropMode::here ? std::min (end, plannedAt.value_or (end)) : end;
    const auto position = active.deck->position();

    DropOut out;
    out.position = position;
    out.rate = active.deck->rate();

    if (beats != nullptr)
        for (const auto part : { false, true })
            if (auto g = beats->grid (active.item, part); g && gridCovers (*g, position))
            {
                out.grid = std::move (g);
                break;
            }

    const auto& track = active.item.track();
    out.bpm = track.bpm ? track.bpm->bpm : active.item.entry.effectiveBpm;
    return dropTiming (out, limit);
}

void MixPlayer::emitCanDrop()
{
    const auto options = dropOptions();
    if (! (options == state.canDrop))
        emit ([&options] (PlayerState& s) { s.canDrop = options; });
}

void MixPlayer::driveInTrack()
{
    auto& d = *inTrack;
    if (! current || current->deck != d.deck)
    {
        cancelDrop();
        return;
    }

    const auto position = d.deck->position();
    const auto rate = d.deck->rate();
    const auto horizon = position + lookaheadSec * rate;

    while (d.applied < d.steps.size())
    {
        const auto& step = d.steps[d.applied];
        if (step.at > horizon)
            break;

        apply (step, *d.deck, std::max (0.0, (step.at - position) / rate));
        ++d.applied;
    }

    if (d.applied == d.steps.size() && position >= d.dropAt)
    {
        inTrack.reset();
        emit ([] (PlayerState& s) { s.drop.reset(); });
    }
}

void MixPlayer::cancelDrop()
{
    if (! inTrack)
        return;

    auto* deck = inTrack->deck;
    inTrack.reset();

    if (effects != nullptr)
        effects->cancel();

    deck->sweepHighPass (filterOpenHz, 0.0, 0.0);
    deck->ramp (1.0, 0.05, 0.0, GainCurve::linear);
    emit ([] (PlayerState& s) { s.drop.reset(); });
}

void MixPlayer::advance (const Active& active)
{
    const auto& item = active.item;
    auto* deck = active.deck;
    const auto next = nextPlayable (item.index() + 1);
    // Remaining wall-clock time: a track sped up to match the previous one ends sooner.
    const auto remaining = (endOf (active) - deck->position()) / deck->rate();

    if (! next || item.timing.fadeOutSec <= 0.0)
    {
        plannedAt.reset();
        // No transition: the next track simply starts when this one ends.
        announce (std::nullopt);
        if (deck->ended() || remaining <= item.timing.fadeOutSec)
            handOver (active, item.timing.fadeOutSec);
        return;
    }

    if (deck->ended())
    {
        handOver (active, 0.0);
        return;
    }

    const auto incoming = items[(size_t) *next];
    auto script = planTransition (contextFor (active, incoming));
    plannedAt = firstAt (script);

    if (deck->position() < firstAt (script) - lookaheadSec * deck->rate())
    {
        announce (script.kind);
        return;
    }

    startMix (active, *next, incoming, std::move (script));
}

void MixPlayer::startMix (const Active& active, int next, const MixItem& incoming, Script script)
{
    returning = nullptr;
    plannedAt.reset();

    Mix m;
    m.id = ++mixCount;
    m.script = std::move (script);
    m.next = next;
    m.trackId = incoming.track().id;
    m.from = active;
    mix = std::move (m);

    const auto kind = mix->script.kind;
    emit ([kind] (PlayerState& s) { s.transition = kind; s.nextTransition.reset(); });
    drive();
}

void MixPlayer::announce (std::optional<TransitionKind> kind)
{
    if (state.nextTransition != kind)
        emit ([kind] (PlayerState& s) { s.nextTransition = kind; });
}

TransitionContext MixPlayer::contextFor (const Active& from, const MixItem& item) const
{
    const auto inCues = beats != nullptr ? beats->cues (item) : std::nullopt;
    const auto rate = from.deck->rate();
    const auto end = endOf (from);

    std::optional<BeatGrid> outGrid, inGrid;

    if (beats != nullptr)
    {
        for (const auto part : { true, false })
            if (auto g = beats->grid (from.item, part); g && gridCovers (*g, end))
            {
                outGrid = std::move (g);
                break;
            }

        inGrid = beats->grid (item, false);
    }

    TransitionContext c;
    c.out.position = from.deck->position();
    c.out.rate = rate;
    c.out.end = end;
    c.out.grid = outGrid;
    c.out.styles = from.item.track().styles;

    c.in.start = startOf (item);
    if (inCues)
        c.in.loud = inCues->loudSec;
    if (beats != nullptr)
        c.in.drop = beats->firstDrop (item);
    c.in.end = std::min (item.entry.cueOutSec, inCues ? inCues->outSec : infinity);
    c.in.grid = inGrid;
    c.in.styles = item.track().styles;

    if (beatSync && outGrid && inGrid)
        c.match = matchBeats (*outGrid, rate, *inGrid);

    c.fadeSec = from.item.timing.fadeOutSec;
    return c;
}

void MixPlayer::drive()
{
    const auto id = mix->id;
    auto* out = mix->from.deck;
    const auto position = out->position();
    const auto rate = out->rate();
    const auto over = out->ended();

    if (! mix->to && (over || position >= mix->script.beginAt))
        beginMix (position);

    if (! mix || mix->id != id)
        return;

    const auto horizon = position + lookaheadSec * rate;
    const auto& steps = mix->script.steps;

    while (mix->applied < steps.size())
    {
        const auto& step = steps[mix->applied];
        if (! over && step.at > horizon)
            break;

        auto* deck = step.deck == DeckRole::out ? out : (mix->to ? mix->to->deck : nullptr);
        if (deck == nullptr)
            break;

        apply (step, *deck, over ? 0.0 : std::max (0.0, (step.at - position) / rate));
        ++mix->applied;
    }
}

void MixPlayer::apply (const Step& step, MixDeck& deck, double delaySec)
{
    if (step.gain)
        deck.ramp (step.gain->to, step.gain->sec, delaySec, step.gain->curve);

    if (step.lowCut)
        deck.setLowCut (*step.lowCut, delaySec);

    if (step.highPass)
        deck.sweepHighPass (step.highPass->hz, step.highPass->sec, delaySec);

    if (step.riserSec && effects != nullptr)
        effects->riser (*step.riserSec, delaySec);
}

void MixPlayer::beginMix (double position)
{
    const auto script = mix->script;
    const auto from = mix->from;

    if (! current || current->deck != from.deck)
    {
        mix.reset();
        return;
    }

    const auto next = mix->next;
    const auto* item = (size_t) next < items.size() ? &items[(size_t) next] : nullptr;

    if (item == nullptr || item->track().id != mix->trackId || ! item->track().playable)
    {
        // The plan changed under the transition (a replacement, a replan): crossfade into
        // what is next.
        const auto left = (script.endAt - position) / from.deck->rate();
        abandonMix();
        handOver (from, std::max (1.0, std::min (from.item.timing.fadeOutSec, left)));
        return;
    }

    finishOutgoing();
    outgoing = from;
    current.reset();
    const auto late = (std::max (0.0, position - script.beginAt) / from.deck->rate()) * script.inRate;
    begin (next, 0.0, 0.0, StartAt { script.inStart + late, script.inRate, script.inLowCut });
}

void MixPlayer::abandonMix()
{
    if (! mix)
        return;

    const auto m = std::move (*mix);
    mix.reset();
    m.from.deck->setLowCut (false, 0.0);
    if (m.to)
        m.to->deck->setLowCut (false, 0.0);

    if (m.script.kind == TransitionKind::drop)
    {
        if (effects != nullptr)
            effects->cancel();
        m.from.deck->sweepHighPass (filterOpenHz, 0.0, 0.0);
    }
}

double MixPlayer::endOf (const Active& active) const
{
    const auto cues = beats != nullptr ? beats->cues (active.item) : std::nullopt;
    return std::min ({ active.item.entry.cueOutSec,
                       active.deck->duration().value_or (infinity),
                       cues ? cues->outSec : infinity });
}

double MixPlayer::startOf (const MixItem& item) const
{
    const auto cues = beats != nullptr ? beats->cues (item) : std::nullopt;
    return std::max (item.entry.cueInSec, cues ? cues->inSec : 0.0);
}

bool MixPlayer::reachedEnd (const Active& active) const
{
    if (active.deck->ended())
        return true;

    const auto end = mix && mix->from.deck == active.deck ? mix->script.endAt : endOf (active);
    return active.deck->position() >= end;
}

void MixPlayer::handOver (Active from, double fadeSec)
{
    abandonMix();
    current.reset();
    returning = nullptr;

    if (fadeSec > 0.0)
    {
        finishOutgoing();
        from.deck->fade (false, fadeSec);
        outgoing = from;
    }
    else
    {
        release (from);
    }

    const auto next = nextPlayable (from.item.index() + 1);
    if (next)
        begin (*next, fadeSec > 0.0 ? 0.0 : 1.0, fadeSec);
    else if (! outgoing)
        finish();
}

void MixPlayer::begin (int index, double gain, double fadeInSec, std::optional<StartAt> start)
{
    const auto item = items[(size_t) index];
    auto* deck = decks[(size_t) freeDeck].get();
    freeDeck = 1 - freeDeck;

    if (start && start->adopt && deck->adopt (item.track()))
    {
        // Taken as it plays: its controls, tempo and level stay as the DJ left them.
        const auto lvl = levelFor (item);
        levels[deck] = lvl;
        current = Active { item, deck };
        prepareAfter (item);
        const auto played = deck->position() - item.entry.cueInSec;
        const auto sessionSec = item.timing.startSec + played;
        emit ([index, sessionSec] (PlayerState& s) { s.index = index; s.sessionSec = sessionSec; });
        return;
    }

    deck->stop();
    deck->load (item.track());
    deck->setGain (gain);
    deck->setLowCut (start ? start->lowCut : false, 0.0);
    deck->setRate (start ? start->rate : 1.0);
    const auto lvl = levelFor (item);
    deck->setLevel (lvl, 0.0);
    levels[deck] = lvl;
    current = Active { item, deck };

    // The transition's incoming side is known before playback starts, so that a failure
    // while starting finds it.
    if (start && mix)
        mix->to = current;

    prepareAfter (item);
    const auto startSec = item.timing.startSec;
    emit ([index, startSec] (PlayerState& s) { s.index = index; s.sessionSec = startSec; });

    const auto at = start ? start->sec : startOf (item);

    if (deck->play (at))
    {
        // Counted as started from the next tick, like the old player, whose start was
        // only confirmed after the tick that asked for it.
        if (mix && mix->to && mix->to->deck == deck)
            mix->startedAt = at;

        if (fadeInSec > 0.0 && current && current->deck == deck)
            deck->fade (true, fadeInSec);
    }
    else
    {
        // A failure may also have been reported through onError, which may already have
        // moved this deck on to another track: only a failure of what it still plays counts.
        if (current && current->deck == deck && current->item.track().id == item.track().id)
            failed (deck);
    }
}

double MixPlayer::levelFor (const MixItem& item) const
{
    if (const auto fixed = fixedLevels.find (item.index()); fixed != fixedLevels.end())
        return fixed->second;

    const auto lufs = normalize && beats != nullptr ? beats->loudness (item) : std::nullopt;
    return lufs ? levelGain (*lufs) : 1.0;
}

void MixPlayer::level()
{
    for (auto* active : { &current, &outgoing })
    {
        if (! *active)
            continue;

        const auto want = levelFor ((*active)->item);
        auto* deck = (*active)->deck;
        const auto it = levels.find (deck);
        const auto have = it != levels.end() ? it->second : 1.0;

        if (std::abs (20.0 * std::log10 (want / have)) < levelStepDb)
            continue;

        deck->setLevel (want, levelRampSec);
        levels[deck] = want;
    }
}

void MixPlayer::prepareAfter (const MixItem& item)
{
    if (beats == nullptr)
        return;

    beats->prepare (item);
    if (const auto next = nextPlayable (item.index() + 1))
        beats->prepare (items[(size_t) *next]);
}

void MixPlayer::steer()
{
    if (mix)
    {
        auto& m = *mix;
        if (! m.to || ! m.started)
            return;

        if (! current || current->deck != m.to->deck || ! outgoing || outgoing->deck != m.from.deck)
            return;

        const auto& script = m.script;
        auto* inDeck = m.to->deck;
        ++m.ticks;
        const auto position = inDeck->position();
        const auto moving = m.lastPosition && position - *m.lastPosition > 0.5 * tickSec * inDeck->rate();
        m.lastPosition = position;

        if (! moving)
            return;

        if (m.jump)
        {
            // Audio that took a while to sound after a start or jump is behind by that long:
            // the next jump aims that much further ahead.
            const auto elapsed = (m.ticks - m.jump->tick) * tickSec;
            const auto stall = elapsed - (position - m.jump->target) / inDeck->rate();
            m.leadSec = std::clamp (stall, 0.0, maxLeadSec);
            m.jump.reset();
        }

        const auto outPosition = m.from.deck->position();
        const auto expected = script.inStart + ((outPosition - script.beginAt) / m.from.deck->rate()) * script.inRate;
        // Positive when the incoming track is ahead, in wall-clock seconds.
        const auto error = (position - expected) / script.inRate;
        const auto quiet = outPosition < script.audibleAt;

        if (quiet && std::abs (error) > seekErrorSec && m.seeks < maxSeeks)
        {
            const auto target = position + (m.leadSec - error) * inDeck->rate();
            ++m.seeks;
            m.jump = Mix::Jump { m.ticks, target };
            m.lastPosition.reset();
            inDeck->seek (target);
            inDeck->setRate (script.inRate);
            return;
        }

        if (! script.matched)
            return;

        const auto limit = quiet ? quietNudge : audibleNudge;
        const auto lockSec = quiet ? quietLockSec : audibleLockSec;
        const auto nudge = std::abs (error) < deadBandSec ? 0.0 : std::clamp (-error / lockSec, -limit, limit);
        inDeck->setRate (script.inRate * (1.0 + nudge));
        return;
    }

    auto* deck = returning;
    if (deck == nullptr)
        return;

    if (! current || current->deck != deck)
    {
        returning = nullptr;
        return;
    }

    const auto rate = deck->rate();
    const auto step = returnPerSec * tickSec;

    if (std::abs (rate - 1.0) <= step)
    {
        deck->setRate (1.0);
        returning = nullptr;
    }
    else
    {
        deck->setRate (rate + (rate < 1.0 ? step : -step));
    }
}

void MixPlayer::failed (MixDeck* deck)
{
    if (! current || current->deck != deck)
        return;

    const auto active = *current;
    cancelDrop();
    const auto index = active.item.index();
    const auto title = active.item.track().title;
    const auto from = outgoing;
    const auto left = from ? (endOf (*from) - from->deck->position()) / from->deck->rate() : 0.0;
    // A scripted transition gave the outgoing track no fade of its own: give it one now.
    const auto scripted = mix.has_value();
    abandonMix();

    if (scripted && from)
        from->deck->fade (false, std::max (1.0, left));

    const auto replacement = replace (index);

    if (! replacement)
    {
        emit ({}, TRANS ("Could not play '{title}'; it is skipped.").replace ("{title}", title));
        handOver (active, 0.0);
        return;
    }

    emit ({}, TRANS ("Could not play '{title}'; '{other}' plays instead.")
                  .replace ("{title}", title)
                  .replace ("{other}", replacement->track().title));
    current.reset();
    release (active);

    if (from)
        begin (index, 0.0, std::max (1.0, left));
    else
        begin (index, 1.0, 0.0);
}

void MixPlayer::replaceUnplayableNext (const Active& active)
{
    if (beats == nullptr)
        return;

    const auto next = nextPlayable (active.item.index() + 1);
    if (! next)
        return;

    const auto item = items[(size_t) *next];
    if (! beats->unplayable (item))
        return;

    const auto replacement = replace (item.index());
    if (! replacement)
        return;

    emit ({}, TRANS ("'{title}' cannot be played; it is replaced by '{other}'.")
                  .replace ("{title}", item.track().title)
                  .replace ("{other}", replacement->track().title));

    if (current)
        prepareAfter (current->item);
}

std::optional<MixItem> MixPlayer::replace (int index)
{
    const auto tried = replacements[index];
    if (! replacer || tried >= maxReplacements)
        return std::nullopt;

    replacements[index] = tried + 1;
    const auto failedId = (size_t) index < items.size() ? items[(size_t) index].track().id : juce::String();
    const auto plan = replacer (index);
    if (! plan)
        return std::nullopt;

    auto next = mixItems (*plan);
    if ((size_t) index >= next.size())
        return std::nullopt;

    const auto item = next[(size_t) index];
    if (! item.track().playable || item.track().id == failedId)
        return std::nullopt;

    items = std::move (next);

    for (auto* active : { &current, &outgoing })
        if (*active && (size_t) (*active)->item.index() < items.size())
            (*active)->item = items[(size_t) (*active)->item.index()];

    return item;
}

void MixPlayer::release (const Active& active)
{
    active.deck->stop();
    freeDeck = active.deck == decks[0].get() ? 0 : 1;
}

void MixPlayer::finishOutgoing()
{
    if (! outgoing)
        return;

    if (mix && mix->from.deck == outgoing->deck)
    {
        auto& m = *mix;
        for (; m.applied < m.script.steps.size(); ++m.applied)
        {
            const auto& step = m.script.steps[m.applied];
            if (step.deck == DeckRole::in && m.to)
                apply (step, *m.to->deck, 0.0);
        }

        if (m.script.matched && m.to && current && current->deck == m.to->deck)
            returning = m.to->deck;

        mix.reset();
    }

    const auto out = *outgoing;
    outgoing.reset();
    release (out);
}

void MixPlayer::finish()
{
    current.reset();
    emit ([] (PlayerState& s)
    {
        s.status = PlayerState::Status::ended;
        s.transition.reset();
        s.nextTransition.reset();
        s.canDrop = noDrop;
        s.drop.reset();
    });
}

std::optional<int> MixPlayer::nextPlayable (int from) const
{
    for (auto i = std::max (0, from); i < (int) items.size(); ++i)
        if (items[(size_t) i].track().playable)
            return i;

    return std::nullopt;
}

void MixPlayer::stopDecks()
{
    for (auto& deck : decks)
        deck->stop();

    clearActive();
}

void MixPlayer::clearActive()
{
    if (effects != nullptr)
        effects->cancel();

    inTrack.reset();
    plannedAt.reset();
    current.reset();
    outgoing.reset();
    mix.reset();
    returning = nullptr;
    freeDeck = 0;
}

void MixPlayer::emit (const std::function<void (PlayerState&)>& change, const juce::String& notice)
{
    if (change)
        change (state);

    state.notice = notice;

    if (onChange)
        onChange (state);
}

} // namespace bati::autodj
