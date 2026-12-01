#include "autodj/AutoDjSession.h"

namespace bati::autodj
{

LiveChanges AutoDjSession::excludingRemoved() const
{
    LiveChanges changes;
    changes.excludeIds = removed;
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
    plan = replanAfter (spec, pool, plan, keep);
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

bool AutoDjSession::extendIfNeeded (double positionSec)
{
    if (! started || ! plan.infinite || plan.entries.empty())
        return false;

    if (entrySlotEnd (plan.entries.back(), plan.crossfadeSec) - positionSec > extendWhenLeftSec)
        return false;

    plan = extendPlan (spec, pool, plan, extendBySec, excludingRemoved());
    return true;
}

TargetCurve AutoDjSession::getCurve() const
{
    return sessionCurve (spec, pool, plan.infinite ? std::optional<double> (plan.durationSec) : std::nullopt);
}

} // namespace bati::autodj
