#pragma once

#include <set>

#include "autodj/Handoff.h"
#include "autodj/Music.h"
#include "autodj/Planner.h"

/** An AlbumWall session and every live change to it: the form's spec, the tracks found for
    it, the user's BPM and key corrections, the removed tracks and the plan. Ported from
    AlbumWall-DJ apps/web/src/session.ts, without the web parts.

    `keep` is the last entry that has started (the one playing), or -1 when nothing plays:
    everything up to it stays as it is. */
namespace bati::autodj
{

class AutoDjSession
{
public:
    /** How far a continuous session plans ahead each time, and when it extends. */
    static constexpr double extendBySec = 3600.0;
    static constexpr double extendWhenLeftSec = 900.0;

    /** "Generar sesión": a new plan from the form and the tracks found for it. Removed
        tracks are forgotten. Throws std::invalid_argument for a spec validateSpec() refuses. */
    void start (const SessionSpec& spec, const TrackPool& tracks);

    /** "Aplicar cambios": a new spec (and more tracks, if the sources changed) for what has
        not played yet. */
    void apply (const SessionSpec& spec, const TrackPool& moreTracks, int keep);

    /** "Fijar": a pinned upcoming track stays in place when the rest is planned again. */
    void togglePin (int index);

    /** "Quitar": the track never comes back in this session; what follows is planned again. */
    void remove (int index, int keep);

    /** "Otra": a similar track in its place; the rest stays. */
    void swap (int index, int keep);

    /** "Recuperar": the removed tracks may be planned again. */
    void restoreRemoved (int keep);

    /** Tracks taken out of the collection: they leave the pool and what has not played
        is planned again without them (the one playing goes on). */
    void dropTracks (const juce::StringArray& ids, int keep);

    /** A BPM (and key) set by hand for a track, or taken away; the plan follows. */
    void setOverride (const juce::String& trackId, const BpmOverride& value, int keep);
    void clearOverride (const juce::String& trackId, int keep);

    /** Results of analysing tracks without BPM; what has not played is planned again. */
    void addAnalyses (const std::map<juce::String, AnalysisSummary>& results, int keep);

    /** The entry at `index` cannot be played: puts a similar playable track in its slot and
        removes the failed one for good. False when nothing fits (the player skips it). */
    bool replaceUnplayable (int index);

    /** Back to AlbumWall: `track`, which a deck plays `atSec` into, becomes the entry after
        `keep`, starting so that it is at `clockSec` of the session now. A track that suits
        what is heard follows it, and the rest is planned again towards the curve. The
        tracks played by hand (ids) and this one are not planned again in this session.
        Returns the new entry's index, or -1 without a session. */
    int resume (const TrackPtr& track, double atSec, double clockSec, const Heard& heard, int keep,
                const juce::StringArray& playedByHand = {});

    /** Playlist only: every track of the pool whose id is not in `playlistIds` becomes a
        fallback one, and the others stop being one; with `playlistIds` unset no track is a
        fallback. Does not plan again (apply() after it does). */
    void markFallback (const std::set<juce::String>* playlistIds);

    /** Continuous sessions: plans another hour when the end of the plan is near
        `positionSec` (session time). True when it did. */
    bool extendIfNeeded (double positionSec);

    bool hasPlan() const                        { return started; }
    const SessionSpec& getSpec() const          { return spec; }
    const MixPlan& getPlan() const              { return plan; }
    const TrackPool& getPool() const            { return pool; }
    const juce::StringArray& getRemoved() const { return removed; }
    /** Tracks played on the decks during the session (Take Over). */
    const juce::StringArray& getPlayedByHand() const { return played; }
    const BpmOverrides& getOverrides() const    { return overrides; }

    /** The curve the plan aims at, for the panel's chart. */
    TargetCurve getCurve() const;

    /** Corrections loaded from the library, before start(). */
    void setOverrides (BpmOverrides all) { overrides = std::move (all); }

private:
    bool started = false;
    SessionSpec spec;
    TrackPool rawPool; // tracks with the sources' own values
    TrackPool pool;    // with the user's corrections: what the planner sees
    BpmOverrides overrides;
    MixPlan plan;
    juce::StringArray removed;
    juce::StringArray played;

    LiveChanges excludingRemoved() const;
    void refreshPool (int keep);
};

} // namespace bati::autodj
