#include "autodj/AutoDjSession.h"

#include <algorithm>

namespace bati::autodj
{

LiveChanges AutoDjSession::excludingRemoved() const
{
    LiveChanges changes;
    changes.excludeIds = removed;
    changes.excludeIds.addArray (played);
    return changes;
}

void AutoDjSession::start (const SessionSpec& newSpec, const TrackPool& tracks)
{
    auto newPool = applyOverrides (tracks, overrides);
    plan = planMix (newSpec, newPool);
    spec = newSpec;
    rawPool = tracks;
    pool = std::move (newPool);
    removed.clear();
    played.clear();
    started = true;
}

void AutoDjSession::apply (const SessionSpec& newSpec, const TrackPool& moreTracks, int keep)
{
    if (! started)
        return start (newSpec, moreTracks);

    // Newer copies of a track replace older ones, keeping the order.
    auto merged = rawPool;
    for (const auto& t : moreTracks)
    {
        auto same = std::find_if (merged.begin(), merged.end(), [&] (const TrackPtr& m) { return m->id == t->id; });
        if (same != merged.end()) *same = t;
        else merged.push_back (t);
    }

    auto newPool = applyOverrides (merged, overrides);
    plan = replanAfter (newSpec, newPool, plan, keep, excludingRemoved());
    spec = newSpec;
    rawPool = std::move (merged);
    pool = std::move (newPool);
}

void AutoDjSession::togglePin (int index)
{
    if (index >= 0 && index < (int) plan.entries.size())
        plan.entries[(size_t) index].pinned = ! plan.entries[(size_t) index].pinned;
}

void AutoDjSession::remove (int index, int keep)
{
    if (! started || index < 0 || index >= (int) plan.entries.size())
        return;

    removed.addIfNotAlreadyThere (plan.entries[(size_t) index].track->id);
    plan = replanAfter (spec, pool, plan, keep, excludingRemoved());
}

void AutoDjSession::swap (int index, int keep)
{
    if (! started || index < 0 || index >= (int) plan.entries.size() || index <= keep)
        return;

    const auto id = plan.entries[(size_t) index].track->id;
    plan = swapEntry (spec, pool, plan, index, keep, excludingRemoved());
    removed.addIfNotAlreadyThere (id);
}

void AutoDjSession::restoreRemoved (int keep)
{
    if (! started)
        return;

    removed.clear();
    plan = replanAfter (spec, pool, plan, keep, excludingRemoved());
}

void AutoDjSession::refreshPool (int keep)
{
    pool = applyOverrides (rawPool, overrides);
    if (! started)
        return;

    // Entries take the pool's copy of their track, so a corrected BPM shows everywhere.
    std::map<juce::String, TrackPtr> byId;
    for (const auto& t : pool)
        byId[t->id] = t;

    for (auto& e : plan.entries)
        if (auto found = byId.find (e.track->id); found != byId.end())
            e.track = found->second;

    plan = replanAfter (spec, pool, plan, keep, excludingRemoved());
}

void AutoDjSession::dropTracks (const juce::StringArray& ids, int keep)
{
    const auto isDropped = [&] (const TrackPtr& t) { return ids.contains (t->id); };
    rawPool.erase (std::remove_if (rawPool.begin(), rawPool.end(), isDropped), rawPool.end());
    pool.erase (std::remove_if (pool.begin(), pool.end(), isDropped), pool.end());

    if (! started)
        return;

    auto changes = excludingRemoved();
    changes.excludeIds.addArray (ids);
    plan = replanAfter (spec, pool, plan, keep, changes);
}

void AutoDjSession::setOverride (const juce::String& trackId, const BpmOverride& value, int keep)
{
    overrides[trackId] = value;
    refreshPool (keep);
}

void AutoDjSession::clearOverride (const juce::String& trackId, int keep)
{
    overrides.erase (trackId);
    refreshPool (keep);
}

void AutoDjSession::addAnalyses (const std::map<juce::String, AnalysisSummary>& results, int keep)
{
    for (auto& t : rawPool)
        if (auto found = results.find (t->id); found != results.end())
            t = withAnalysis (t, found->second);

    refreshPool (keep);
}

bool AutoDjSession::replaceUnplayable (int index)
{
    if (! started || index < 0 || index >= (int) plan.entries.size())
        return false;

    const auto failedId = plan.entries[(size_t) index].track->id;
    auto vetoed = removed;
    vetoed.addIfNotAlreadyThere (failedId);

    TrackPool playable;
    for (const auto& t : pool)
        if (t->playable)
            playable.push_back (t);

    LiveChanges changes;
    changes.excludeIds = vetoed;
    auto next = swapEntry (spec, playable, plan, index, index - 1, changes);
    if (index >= (int) next.entries.size())
        return false;

    const auto& replacement = *next.entries[(size_t) index].track;
    if (! replacement.playable)
        return false;

    // With nothing that fits, the planner pulls the next planned track forward: a skip.
    for (const auto& e : plan.entries)
        if (e.track->id == replacement.id)
            return false;

    removed = vetoed;
    plan = std::move (next);
    return true;
}

void AutoDjSession::markFallback (const std::set<juce::String>* playlistIds)
{
    const auto flag = [playlistIds] (TrackPool& tracks)
    {
        for (auto& t : tracks)
        {
            const auto fallback = playlistIds != nullptr && playlistIds->count (t->id) == 0;
            if (t->fallback != fallback)
            {
                auto copy = std::make_shared<CandidateTrack> (*t);
                copy->fallback = fallback;
                t = copy;
            }
        }
    };

    flag (rawPool);
    pool = applyOverrides (rawPool, overrides);
}

bool AutoDjSession::extendIfNeeded (double positionSec)
{
    if (! started || ! plan.infinite || plan.entries.empty())
        return false;

    if (entrySlotEnd (plan.entries.back(), plan.crossfadeSec) - positionSec > extendWhenLeftSec)
        return false;

    plan = extendPlan (spec, pool, plan, extendBySec, excludingRemoved());
    return true;
}

int AutoDjSession::resume (const TrackPtr& track, double atSec, double clockSec, const Heard& heard, int keep,
                          const juce::StringArray& playedByHand)
{
    if (! started || track == nullptr)
        return -1;

    for (const auto& id : playedByHand)
        played.addIfNotAlreadyThere (id);
    played.addIfNotAlreadyThere (track->id);

    auto next = plan;
    const auto split = (size_t) std::clamp (keep + 1, 0, (int) plan.entries.size());
    next.entries.resize (split);

    auto startSec = clockSec - atSec;
    if (! next.entries.empty())
        startSec = std::max (startSec, next.entries.back().startSec);

    const auto length = std::max (1.0, track->durationSec);
    const auto horizon = std::max (plan.durationSec, startSec + length + extendBySec);
    const auto curve = sessionCurve (spec, pool, spec.infinite ? std::optional<double> (horizon) : std::nullopt);
    const auto clamped = [&curve] (double t) { return std::clamp (t, 0.0, std::max (0.0, curve.durationSec - 1e-6)); };

    PlanEntry entry;
    entry.track = track;
    entry.startSec = startSec;
    entry.cueOutSec = length;
    entry.effectiveBpm = heard.bpm > 0.0 ? heard.bpm : track->bpm ? track->bpm->bpm : 0.0;
    const auto now = curve.at (clamped (clockSec));
    entry.targetBpm = round2 (now.ideal);
    entry.deviationPct = entry.effectiveBpm > 0.0 ? round2 (idealDeviationPct (entry.effectiveBpm, now)) : 0.0;
    entry.segmentIndex = curve.segmentAt (clamped (clockSec));
    entry.resumed = true;
    next.entries.push_back (entry);

    // The follower: what suits the track heard, chosen here rather than by the curve alone.
    std::set<juce::String> exclude (removed.begin(), removed.end());
    exclude.insert (played.begin(), played.end());
    for (const auto& e : next.entries)
        exclude.insert (e.track->id);

    const auto slotEnd = entrySlotEnd (entry, spec.crossfadeSec);
    const auto then = curve.at (clamped (slotEnd));
    const auto follower = chooseFollower (pool, heard, then, exclude, spec.allowHalfDouble);

    if (follower != nullptr)
    {
        PlanEntry f;
        f.track = follower;
        f.startSec = slotEnd;
        f.cueOutSec = follower->durationSec;
        f.tempoFactor = closestTempoFactor (follower->bpm->bpm, heard.bpm > 0.0 ? heard.bpm : then.ideal, spec.allowHalfDouble);
        f.effectiveBpm = follower->bpm->bpm * f.tempoFactor;
        f.pinned = true;
        next.entries.push_back (f);
    }

    auto changes = excludingRemoved();
    if (spec.infinite)
        changes.horizonSec = horizon;

    plan = replanAfter (spec, pool, next, (int) split, changes);

    // The follower stays in place as an anchor, but is not a pin the user made.
    if (follower != nullptr && plan.entries.size() > split + 1 && plan.entries[split + 1].track->id == follower->id)
        plan.entries[split + 1].pinned = false;

    return (int) split;
}

TargetCurve AutoDjSession::getCurve() const
{
    return sessionCurve (spec, pool, plan.infinite ? std::optional<double> (plan.durationSec) : std::nullopt);
}

} // namespace bati::autodj
