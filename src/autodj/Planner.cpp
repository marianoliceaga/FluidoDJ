#include "autodj/Planner.h"

#include "autodj/Music.h"
#include "genre/StyleCatalog.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <set>
#include <stdexcept>

namespace bati::autodj
{

namespace
{
    /** A number as people write it: "140", "123.5". */
    juce::String number (double x)
    {
        auto text = juce::String (x, 2);
        if (text.containsChar ('.'))
            text = text.trimCharactersAtEnd ("0").trimCharactersAtEnd (".");
        return text;
    }
}

//==============================================================================
Validation validateSpec (const SessionSpec& spec)
{
    Validation v;
    const auto& segments = spec.segments;
    const auto hasSegmentStyles = std::any_of (segments.begin(), segments.end(),
                                               [] (const SegmentSpec& s) { return ! s.styles.isEmpty(); });

    // A playlist session needs neither: its curve follows the playlist's tempos.
    if (spec.styles.isEmpty() && ! hasSegmentStyles && ! spec.bpmRange.has_value() && segments.empty() && ! spec.playlist)
        v.errors.push_back ({ "spec", TRANS ("Choose at least one style, a BPM range or a plan by segments.") });

    if (! segments.empty())
    {
        double total = 0.0;
        for (const auto& s : segments)
            total += s.durationSec;

        if (spec.durationSec.has_value() || spec.infinite)
            v.errors.push_back ({ "duration", TRANS ("A plan by segments lasts as long as its segments together ({length}): leave the length empty.")
                                                  .replace ("{length}", formatClock (total)) });

        if (total > maxSessionSec)
            v.errors.push_back ({ "plan", TRANS ("A session can last 12 hours at most.") });

        for (size_t i = 0; i < segments.size(); ++i)
        {
            const auto& segment = segments[i];
            const auto label = juce::String ((int) i + 1);

            if (spec.bpmRange.has_value())
            {
                const auto& range = *spec.bpmRange;
                std::vector<double> values { segment.bpm.from };
                if (segment.bpm.kind != BpmSpec::Kind::fixed)
                    values.push_back (segment.bpm.to);

                juce::StringArray outside;
                for (auto b : values)
                    if (b < range.min || b > range.max)
                        outside.add (number (b));

                if (! outside.isEmpty())
                    v.errors.push_back ({ "plan", TRANS ("Segment {n}: {bpm} BPM is outside the overall range {min}-{max}.")
                                                      .replace ("{n}", label)
                                                      .replace ("{bpm}", outside.joinIntoString (" / "))
                                                      .replace ("{min}", number (range.min))
                                                      .replace ("{max}", number (range.max)) });
            }

            if (segment.durationSec < shortSegmentSec)
                v.warnings.push_back ({ PlanWarning::Code::shortSegment,
                                        TRANS ("Segment {n} lasts less than 2 minutes: with 3 to 8 minute tracks its end can only be approximate.")
                                            .replace ("{n}", label),
                                        (int) i });
        }
    }
    else if (! spec.infinite && spec.durationSec.has_value() && *spec.durationSec > maxSessionSec)
    {
        v.errors.push_back ({ "duration", TRANS ("A session can last 12 hours at most.") });
    }

    if (spec.crossfadeSec > maxCrossfadeSec)
        v.errors.push_back ({ "crossfade", TRANS ("The transition between tracks can last 30 seconds at most.") });

    if (spec.maxTrimSec > maxTrimSec)
        v.errors.push_back ({ "trim", TRANS ("A track can be cut short by 3 minutes at most.") });

    return v;
}

//==============================================================================
RelaxationLevel baseLevel (const SessionSpec& spec)
{
    return { spec.bpmTolerancePct, spec.allowHalfDouble, false, defaultArtistGap };
}

std::vector<RelaxationStep> relaxationSteps (const SessionSpec& spec)
{
    std::vector<RelaxationStep> steps;
    auto level = baseLevel (spec);

    for (auto pct : { 5, 8 })
    {
        if (pct > level.tolerancePct)
        {
            level.tolerancePct = pct;
            steps.push_back ({ "tolerance-" + juce::String (pct),
                               TRANS ("There were not enough tracks: the BPM tolerance was widened to {pct} %.").replace ("{pct}", juce::String (pct)),
                               level });
        }
    }

    if (! level.allowHalfDouble)
    {
        level.allowHalfDouble = true;
        steps.push_back ({ "halftime", TRANS ("Tracks may now be heard at half or double tempo."), level });
    }

    const auto hasStyles = ! spec.styles.isEmpty()
        || std::any_of (spec.segments.begin(), spec.segments.end(), [] (const SegmentSpec& s) { return ! s.styles.isEmpty(); });
    if (hasStyles)
    {
        level.neighbourStyles = true;
        steps.push_back ({ "neighbor-styles", TRANS ("Styles close to the requested ones were allowed."), level });
    }

    level.artistGap = relaxedArtistGap;
    steps.push_back ({ "artist-gap-" + juce::String (relaxedArtistGap),
                       TRANS ("An artist may now come back after only {n} tracks.").replace ("{n}", juce::String (relaxedArtistGap)),
                       level });
    return steps;
}

//==============================================================================
std::function<double (double)> boundaryErrorEstimator (const std::vector<double>& durationsSec,
                                                       double maxGapSec, double maxTrim)
{
    constexpr double gridSec = 5.0;
    std::set<int> unitSet;
    for (auto d : durationsSec)
        unitSet.insert (std::max (1, (int) roundHalfUp (d / gridSec)));

    const std::vector<int> units (unitSet.begin(), unitSet.end());
    const auto n = std::max (1, (int) std::ceil (maxGapSec / gridSec));
    const auto trim = maxTrim / gridSec;
    std::vector<double> best ((size_t) n + 1, 0.0);

    for (int r = 1; r <= n; ++r)
    {
        double value = r; // end the segment here: the next track starts the following one
        for (auto d : units)
        {
            if (d <= r)          value = std::min (value, best[(size_t) (r - d)]);
            else if (d < 2 * r)  value = std::min (value, std::max (0.0, d - r - trim));
            else break;
        }
        best[(size_t) r] = value;
    }

    return [best = std::move (best), n] (double gapSec)
    {
        const auto r = std::clamp ((int) roundHalfUp (gapSec / gridSec), 0, n);
        return best[(size_t) r] * gridSec;
    };
}

//==============================================================================
namespace
{
    struct TrackOption
    {
        TrackPtr track;
        double effectiveBpm = 0.0;
        double tempoFactor = 1.0;
        juce::StringArray artists; // lowercase
        juce::StringArray styles;  // normalised
    };

    /** Largest tempo step between tracks on the way back to the curve after mixing by hand,
        as a DJ would ride the pitch fader (the tolerance, when wider). */
    constexpr double approachStepPct = 6.0;

    struct Node
    {
        std::shared_ptr<const Node> parent;
        std::optional<PlanEntry> entry;
        double endSec = 0.0;
        double cost = 0.0;
    };

    using NodePtr = std::shared_ptr<const Node>;

    struct SearchSetup
    {
        const SessionSpec* spec = nullptr;
        const TargetCurve* curve = nullptr;
        CostWeights weights;
        /** Tracks with a BPM, minus exclusions. */
        const TrackPool* pool = nullptr;
        std::vector<PlanEntry> prefix;
        int beamWidth = defaultBeamWidth;
        int childrenPerState = defaultChildrenPerState;
        /** Plan only up to here, treated as a segment end (to fill the gap before an
            anchored track). Unset plans to the end of the curve. */
        std::optional<double> stopAtSec;
    };

    struct SearchResult
    {
        std::vector<PlanEntry> entries;
        /** The plan ends earlier than the boundary tolerance allows: tracks ran out, so a
            relaxation step may help. */
        bool stuck = false;
        double endSec = 0.0;
    };

    constexpr int windowSamples = 6;

    /** Beam search for one relaxation level. */
    class LevelSearch
    {
    public:
        LevelSearch (const SearchSetup& s, const RelaxationLevel& l)
            : setup (s), level (l), rng (s.spec->seed)
        {
            const auto& spec = *setup.spec;
            const auto& curve = *setup.curve;
            total = std::min (setup.stopAtSec.value_or (curve.durationSec), curve.durationSec);
            for (auto b : curve.boundariesSec)
                if (b < total - 1e-6)
                    boundaries.push_back (b);
            boundaries.push_back (total);

            boundaryScaleSec = spec.maxTrimSec > 0.0 ? trimmedBoundaryToleranceSec : boundaryToleranceSec;
            buildOptions();

            for (size_t i = 0; i < curve.boundariesSec.size(); ++i)
            {
                const auto& source = i < spec.segments.size() && ! spec.segments[i].styles.isEmpty() ? spec.segments[i].styles
                                                                                                    : spec.styles;
                std::set<juce::String> requested;
                for (const auto& st : source)
                    requested.insert (styles::normalise (st));

                std::set<juce::String> neighbours;
                for (const auto& st : requested)
                    for (const auto& nb : styles::neighbours (st))
                        if (requested.count (nb) == 0)
                            neighbours.insert (nb);

                segmentStyles.push_back (std::move (requested));
                segmentNeighbours.push_back (std::move (neighbours));
            }

            const auto overlap = spec.crossfadeSec;
            if (! options.empty())
            {
                auto lo = std::numeric_limits<double>::infinity(), hi = -lo;
                for (const auto& o : options)
                {
                    lo = std::min (lo, o.track->durationSec - overlap);
                    hi = std::max (hi, o.track->durationSec - overlap);
                }
                minHalfSec = lo / 2.0;
                maxHalfSec = hi / 2.0;
            }

            for (size_t i = 0; i < curve.boundariesSec.size(); ++i)
            {
                const auto end = curve.boundariesSec[i];
                const auto start = i == 0 ? 0.0 : curve.boundariesSec[i - 1];
                const auto [lo, hi] = bandHull (start, end);
                std::vector<double> durations;
                for (const auto& o : options)
                    if (o.effectiveBpm >= lo && o.effectiveBpm <= hi && styleCost (o, (int) i) >= 0)
                        durations.push_back (o.track->durationSec - overlap);

                estimators.push_back (boundaryErrorEstimator (durations, end - start, spec.maxTrimSec));
            }
        }

        SearchResult run()
        {
            auto root = std::make_shared<Node>();
            for (const auto& entry : setup.prefix)
            {
                auto next = std::make_shared<Node>();
                next->parent = root;
                next->entry = entry;
                next->endSec = entrySlotEnd (entry, setup.spec->crossfadeSec);
                root = next;
            }

            NodePtr best = root->endSec >= total ? root : nullptr;
            const auto offer = [&best] (const NodePtr& node)
            {
                if (best == nullptr || node->cost < best->cost)
                    best = node;
            };

            std::vector<NodePtr> beam;
            if (best == nullptr)
                beam.push_back (root);

            while (! beam.empty())
            {
                std::vector<Scored> next;
                for (const auto& state : beam)
                {
                    auto [children, stop] = expand (state);
                    offer (stop);
                    for (auto& child : children)
                    {
                        if (child.node->endSec >= total - 1e-6)
                            offer (child.node);
                        else
                            next.push_back (std::move (child));
                    }
                }

                std::stable_sort (next.begin(), next.end(), [] (const Scored& a, const Scored& b) { return a.score < b.score; });
                beam.clear();
                for (size_t i = 0; i < next.size() && (int) i < setup.beamWidth; ++i)
                    beam.push_back (next[i].node);
            }

            SearchResult result;
            for (auto n = best; n != nullptr && n->entry.has_value(); n = n->parent)
                result.entries.push_back (*n->entry);

            std::reverse (result.entries.begin(), result.entries.end());
            result.endSec = best != nullptr ? best->endSec : 0.0;
            result.stuck = total - result.endSec > boundaryScaleSec;
            return result;
        }

    private:
        struct Scored
        {
            NodePtr node;
            double score = 0.0;
        };

        const SearchSetup& setup;
        const RelaxationLevel level;
        Rng rng;
        double total = 0.0;
        std::vector<double> boundaries;
        double boundaryScaleSec = boundaryToleranceSec;
        std::vector<TrackOption> options;
        std::vector<std::set<juce::String>> segmentStyles, segmentNeighbours;
        std::vector<std::function<double (double)>> estimators;
        double minHalfSec = 0.0, maxHalfSec = 0.0;

        void buildOptions()
        {
            const auto& spec = *setup.spec;
            static const std::vector<double> all { 1.0, 2.0, 0.5 }, native { 1.0 };

            for (const auto& track : *setup.pool)
            {
                // A track must outlast the transitions into and out of it.
                if (! track->bpm.has_value() || ! (track->durationSec > 2.0 * spec.crossfadeSec))
                    continue;

                juce::StringArray artists, trackStyles;
                for (const auto& a : track->artists)
                    artists.add (a.toLowerCase());
                for (const auto& st : track->styles)
                    trackStyles.add (styles::normalise (st));

                for (auto factor : level.allowHalfDouble ? all : native)
                {
                    const auto eff = track->bpm->bpm * factor;
                    const auto heldToRange = ! spec.playlist || track->fallback;
                    if (heldToRange && spec.bpmRange.has_value() && (eff < spec.bpmRange->min || eff > spec.bpmRange->max))
                        continue;

                    options.push_back ({ track, eff, factor, artists, trackStyles });
                }
            }

            std::stable_sort (options.begin(), options.end(),
                              [] (const TrackOption& a, const TrackOption& b) { return a.effectiveBpm < b.effectiveBpm; });
        }

        /** Lowest and highest acceptable BPM over [from, to], widened by the tolerance. */
        std::pair<double, double> bandHull (double from, double to) const
        {
            const auto& curve = *setup.curve;
            std::vector<double> times;
            for (int k = 0; k <= windowSamples; ++k)
                times.push_back (from + (to - from) * k / windowSamples);
            for (auto b : curve.boundariesSec)
                if (b > from && b < to)
                    times.push_back (b);

            auto lo = std::numeric_limits<double>::infinity(), hi = -lo;
            for (auto t : times)
            {
                const auto p = curve.at (std::min (t, curve.durationSec - 1e-6));
                lo = std::min (lo, p.min);
                hi = std::max (hi, p.max);
            }

            const auto tol = level.tolerancePct / 100.0;
            return { lo * (1.0 - tol), hi * (1.0 + tol) };
        }

        /** 0 for a requested style, 1 for a neighbour (when allowed), -1 when not eligible.
            A track without a genre is never left out by the styles: it counts as requested.
            In a playlist session the playlist's own tracks may always be neighbours, so that
            they come before any Collection stand-in. */
        int styleCost (const TrackOption& option, int segment) const
        {
            if (segment < 0 || segment >= (int) segmentStyles.size())
                return 0;

            const auto& requested = segmentStyles[(size_t) segment];
            if (requested.empty() || option.styles.isEmpty())
                return 0;

            for (const auto& st : option.styles)
                if (requested.count (st) > 0)
                    return 0;

            if (level.neighbourStyles || (setup.spec->playlist && ! option.track->fallback))
                for (const auto& st : option.styles)
                    if (segmentNeighbours[(size_t) segment].count (st) > 0)
                        return 1;

            return -1;
        }

        size_t lowerBound (double bpm) const
        {
            return (size_t) (std::lower_bound (options.begin(), options.end(), bpm,
                                               [] (const TrackOption& o, double v) { return o.effectiveBpm < v; })
                             - options.begin());
        }

        /** Estimated cost of the next segment end for a state ending at `endSec`. */
        double heuristic (double endSec) const
        {
            if (endSec >= total)
                return 0.0;

            const auto segment = setup.curve->segmentAt (endSec);
            auto next = total;
            for (auto b : boundaries)
                if (b > endSec) { next = b; break; }

            const auto estimate = segment < (int) estimators.size() ? estimators[(size_t) segment] (next - endSec) : 0.0;
            return setup.weights.boundary * std::pow (estimate / boundaryScaleSec, 2.0);
        }

        struct Expansion
        {
            std::vector<Scored> children;
            NodePtr stop;
        };

        /** Children ranked by cost plus lookahead, so that pruning keeps tracks that set up
            the next segment end. */
        Expansion expand (const NodePtr& node)
        {
            const auto& spec = *setup.spec;
            const auto& curve = *setup.curve;
            const auto& w = setup.weights;
            const auto t = node->endSec;
            const auto tol = level.tolerancePct;

            std::set<juce::String> used, recentArtists;
            const PlanEntry* prev = nullptr;
            bool afterResume = false;
            int depth = 0;
            for (auto n = node.get(); n != nullptr && n->entry.has_value(); n = n->parent.get())
            {
                used.insert (n->entry->track->id);
                afterResume = afterResume || n->entry->resumed;
                if (prev == nullptr)
                    prev = &*n->entry;
                if (depth++ < level.artistGap)
                    for (const auto& a : n->entry->track->artists)
                        recentArtists.insert (a.toLowerCase());
            }

            struct Candidate
            {
                double cost, score, endSec;
                PlanEntry entry;
            };

            auto [windowLo, windowHi] = bandHull (t + minHalfSec, std::min (total, t + maxHalfSec));
            std::vector<Candidate> scored;

            // Back from mixing by hand (a resumed entry, "Back to AlbumWall"), the track
            // before may be off the curve: the plan walks back to it in steps a DJ would take,
            // or lands on it straight away when no track is on the way.
            const auto approachStep = std::max (tol, approachStepPct);
            const auto approaching = afterResume && prev != nullptr && prev->effectiveBpm > 0.0
                                  && bandDeviationPct (prev->effectiveBpm, curve.at (std::min (t, total - 1e-6))) > tol;
            if (approaching)
            {
                windowLo = std::min (windowLo, prev->effectiveBpm * (1.0 - approachStep / 100.0));
                windowHi = std::max (windowHi, prev->effectiveBpm * (1.0 + approachStep / 100.0));
            }

            for (auto i = lowerBound (windowLo); i < options.size(); ++i)
            {
                const auto& o = options[i];
                if (o.effectiveBpm > windowHi)
                    break;

                if (used.count (o.track->id) > 0
                    || std::any_of (o.artists.begin(), o.artists.end(), [&] (const juce::String& a) { return recentArtists.count (a) > 0; }))
                    continue;

                // The next track starts `crossfadeSec` before this one ends: plan with that shorter slot.
                const auto duration = o.track->durationSec - spec.crossfadeSec;
                const auto mid = t + duration / 2.0;
                if (mid >= total)
                    continue;

                const auto segment = curve.segmentAt (mid);
                const auto target = curve.at (mid);
                const auto style = styleCost (o, segment);
                if (style < 0)
                    continue;

                const auto bandDev = bandDeviationPct (o.effectiveBpm, target);
                const auto prevBandDev = approaching ? bandDeviationPct (prev->effectiveBpm, target) : 0.0;
                const auto stepPct = prev != nullptr && prev->effectiveBpm > 0.0
                                   ? std::abs (o.effectiveBpm - prev->effectiveBpm) / prev->effectiveBpm * 100.0 : 0.0;
                // On the way back to the curve: off it, but closer than the track before and
                // on the same side, one DJ's step away.
                const auto onTheWay = approaching && bandDev > tol && bandDev < prevBandDev && stepPct <= approachStep
                                   && (o.effectiveBpm - prev->effectiveBpm) * (target.ideal - prev->effectiveBpm) > 0.0;
                if (bandDev > tol && ! onTheWay)
                    continue;

                const auto idealDev = idealDeviationPct (o.effectiveBpm, target);
                auto cost = (onTheWay ? w.bpm * bandDev / tol : w.bpm * std::pow (bandDev / tol, 2.0))
                          + w.ideal * std::pow (idealDev / tol, 2.0)
                          + w.style * style
                          + w.confidence * (1.0 - o.track->bpm->confidence)
                          + (o.track->fallback ? w.fallback : 0.0);

                if (prev != nullptr && approaching)
                {
                    // Landing on the curve in one go is allowed (with no track on the way there is
                    // no other choice), but a jump bigger than a DJ's step costs four times more.
                    if (! onTheWay)
                        cost += w.jump * std::pow (stepPct / tol, 2.0) * (stepPct > approachStep ? 4.0 : 1.0);

                    const auto& prevBpmInfo = prev->track->bpm;
                    if (prevBpmInfo.has_value() && prevBpmInfo->key.isValid() && o.track->bpm->key.isValid())
                        cost += w.key * keyTransitionCost (prevBpmInfo->key, o.track->bpm->key);
                }
                else if (prev != nullptr && prev->effectiveBpm > 0.0)
                {
                    const auto prevBpm = prev->effectiveBpm;
                    const auto rawJumpPct = std::abs (o.effectiveBpm - prevBpm) / prevBpm * 100.0;
                    const auto curveJump = target.ideal - prev->targetBpm;
                    const auto jumpDevPct = std::abs (o.effectiveBpm - prevBpm - curveJump) / prevBpm * 100.0;

                    // Within a segment the BPM may not jump more than the tolerance; at a segment
                    // change it may follow the step the plan asks for.
                    if (rawJumpPct > tol && ! (segment != prev->segmentIndex && jumpDevPct <= tol))
                        continue;

                    cost += w.jump * std::pow (jumpDevPct / tol, 2.0);

                    const auto& prevBpmInfo = prev->track->bpm;
                    if (prevBpmInfo.has_value() && prevBpmInfo->key.isValid() && o.track->bpm->key.isValid())
                        cost += w.key * keyTransitionCost (prevBpmInfo->key, o.track->bpm->key);
                }

                const auto end = t + duration;
                auto nextBoundary = total;
                for (auto b : boundaries)
                    if (b > mid) { nextBoundary = b; break; }

                const auto endSec = spec.maxTrimSec > 0.0 && end > nextBoundary ? std::max (nextBoundary, end - spec.maxTrimSec)
                                                                                 : end;
                for (auto b : boundaries)
                {
                    if (b <= t) continue;
                    if (b > endSec) break;
                    const auto error = b <= mid ? b - t : endSec - b;
                    cost += w.boundary * std::pow (error / boundaryScaleSec, 2.0);
                }

                if (endSec < end)
                    cost += w.trim * (end - endSec) / spec.maxTrimSec;

                cost += w.noise * rng.next();

                PlanEntry entry;
                entry.track = o.track;
                entry.startSec = t;
                entry.cueInSec = 0.0;
                entry.cueOutSec = o.track->durationSec - (end - endSec);
                entry.effectiveBpm = o.effectiveBpm;
                entry.tempoFactor = o.tempoFactor;
                entry.targetBpm = round2 (target.ideal);
                entry.deviationPct = round2 (idealDev);
                entry.segmentIndex = segment;
                entry.pinned = false;

                scored.push_back ({ cost, node->cost + cost + heuristic (endSec), endSec, std::move (entry) });
            }

            std::stable_sort (scored.begin(), scored.end(), [] (const Candidate& a, const Candidate& b) { return a.score < b.score; });

            Expansion result;
            for (size_t i = 0; i < scored.size() && (int) i < setup.childrenPerState; ++i)
            {
                auto child = std::make_shared<Node>();
                child->parent = node;
                child->entry = std::move (scored[i].entry);
                child->endSec = scored[i].endSec;
                child->cost = node->cost + scored[i].cost;
                result.children.push_back ({ child, scored[i].score });
            }

            auto stopCost = node->cost;
            for (auto b : boundaries)
                if (b > t)
                    stopCost += w.boundary * std::pow ((b - t) / boundaryScaleSec, 2.0);

            auto stop = std::make_shared<Node>();
            stop->parent = node->parent;
            stop->entry = node->entry;
            stop->endSec = t;
            stop->cost = stopCost;
            result.stop = stop;
            return result;
        }
    };

    std::vector<SegmentSummary> summarize (const std::vector<PlanEntry>& entries, const TargetCurve& curve, double crossfadeSec)
    {
        std::vector<SegmentSummary> out;
        for (size_t i = 0; i < curve.boundariesSec.size(); ++i)
        {
            double sum = 0.0;
            int count = 0;
            const PlanEntry* last = nullptr;
            for (const auto& e : entries)
            {
                if (e.segmentIndex == (int) i) { sum += e.effectiveBpm; ++count; }
                if (e.segmentIndex <= (int) i) last = &e;
            }

            out.push_back ({ curve.boundariesSec[i],
                             last != nullptr ? entrySlotEnd (*last, crossfadeSec) : 0.0,
                             roundHalfUp (sum / std::max (1, count) * 10.0) / 10.0 });
        }
        return out;
    }

    bool stylesMatch (const CandidateTrack& track, const std::set<juce::String>& wanted)
    {
        if (wanted.empty() || track.styles.isEmpty())
            return true;

        for (const auto& st : track.styles)
            if (wanted.count (styles::normalise (st)) > 0)
                return true;

        return false;
    }

    /** Gaps shorter than this before an anchor are not worth a search: the anchor moves up. */
    constexpr double minAnchorGapSec = 30.0;

    /** Plans around anchors: fills the gap up to each anchor's start, places the anchor right
        after (re-targeted for its new position) and finally plans the rest. Only the last
        stretch decides whether the plan is stuck. */
    SearchResult searchAround (const SearchSetup& base, const RelaxationLevel& level, const std::vector<PlanEntry>& anchors)
    {
        const auto& curve = *base.curve;
        const auto crossfade = base.spec->crossfadeSec;
        auto prefix = base.prefix;
        const auto endOfPrefix = [&] { return prefix.empty() ? 0.0 : entrySlotEnd (prefix.back(), crossfade); };

        for (const auto& anchor : anchors)
        {
            if (anchor.startSec - endOfPrefix() >= minAnchorGapSec)
            {
                auto gap = base;
                gap.prefix = prefix;
                gap.stopAtSec = anchor.startSec;
                prefix = LevelSearch (gap, level).run().entries;
            }

            const auto startSec = endOfPrefix();
            const auto slot = anchor.cueOutSec - anchor.cueInSec - crossfade;
            const auto mid = std::min (startSec + slot / 2.0, curve.durationSec - 1e-6);
            const auto target = curve.at (mid);
            auto placed = anchor;
            placed.startSec = startSec;
            placed.segmentIndex = curve.segmentAt (mid);
            placed.targetBpm = round2 (target.ideal);
            placed.deviationPct = round2 (idealDeviationPct (anchor.effectiveBpm, target));
            prefix.push_back (placed);
        }

        auto rest = base;
        rest.prefix = prefix;
        return LevelSearch (rest, level).run();
    }
}

//==============================================================================
TargetCurve sessionCurve (const SessionSpec& spec, const TrackPool& pool, std::optional<double> horizonSec)
{
    std::set<juce::String> wanted;
    for (const auto& st : spec.styles)
        wanted.insert (styles::normalise (st));

    // Playlist only: the playlist's tempos set the curve, not the stand-ins around them.
    const auto playlistOnly = spec.playlist
        && std::any_of (pool.begin(), pool.end(), [] (const TrackPtr& t) { return t->bpm.has_value() && ! t->fallback; });

    std::vector<double> poolBpms;
    for (const auto& t : pool)
        if (t->bpm.has_value() && stylesMatch (*t, wanted) && ! (playlistOnly && t->fallback))
            poolBpms.push_back (t->bpm->bpm);

    return buildTargetCurve (spec, poolBpms, horizonSec);
}

MixPlan planMix (const SessionSpec& spec, const TrackPool& pool, const PlannerOptions& options)
{
    const auto validation = validateSpec (spec);
    if (! validation.errors.empty())
    {
        juce::StringArray messages;
        for (const auto& e : validation.errors)
            messages.add (e.message);
        throw std::invalid_argument ("Invalid session: " + messages.joinIntoString (" ").toStdString());
    }

    auto warnings = validation.warnings;
    auto anchors = options.anchors;
    std::stable_sort (anchors.begin(), anchors.end(), [] (const PlanEntry& a, const PlanEntry& b) { return a.startSec < b.startSec; });

    std::set<juce::String> excluded (options.excludeIds.begin(), options.excludeIds.end());
    for (const auto& a : anchors)
        excluded.insert (a.track->id);

    TrackPool usable;
    int missing = 0;
    for (const auto& t : pool)
    {
        if (excluded.count (t->id) > 0)
            continue;
        if (t->bpm.has_value()) usable.push_back (t);
        else ++missing;
    }

    if (missing > 0)
        warnings.push_back ({ PlanWarning::Code::missingBpm,
                              (missing == 1 ? TRANS ("1 track without a known BPM was left out.")
                                            : TRANS ("{n} tracks without a known BPM were left out.")).replace ("{n}", juce::String (missing)) });

    const auto curve = sessionCurve (spec, usable, options.horizonSec);
    if (curve.infinite)
        warnings.push_back ({ PlanWarning::Code::horizon,
                              TRANS ("Continuous session: the next {n} min are planned and the rest will be planned as it plays.")
                                  .replace ("{n}", juce::String ((int) roundHalfUp (curve.durationSec / 60.0))) });

    SearchSetup setup;
    setup.spec = &spec;
    setup.curve = &curve;
    setup.weights = options.weights;
    setup.pool = &usable;
    setup.prefix = options.prefix;
    setup.beamWidth = options.beamWidth;
    setup.childrenPerState = options.childrenPerState;

    juce::StringArray relaxations;
    auto result = searchAround (setup, baseLevel (spec), anchors);
    for (const auto& step : relaxationSteps (spec))
    {
        if (! result.stuck)
            break;

        relaxations.add (step.id);
        warnings.push_back ({ PlanWarning::Code::relaxed, step.message });
        result = searchAround (setup, step.level, anchors);
    }

    MixPlan plan;
    plan.segments = summarize (result.entries, curve, spec.crossfadeSec);
    const auto stuckSegment = result.stuck ? curve.segmentAt (result.endSec) : std::numeric_limits<int>::max();
    if (result.stuck)
        warnings.push_back ({ PlanWarning::Code::incomplete,
                              TRANS ("There are not enough tracks: the plan covers {done} of {total}.")
                                  .replace ("{done}", formatClock (result.endSec))
                                  .replace ("{total}", formatClock (curve.durationSec)),
                              stuckSegment });

    const auto tolerance = spec.maxTrimSec > 0.0 ? trimmedBoundaryToleranceSec : boundaryToleranceSec;
    for (size_t i = 0; i < plan.segments.size(); ++i)
    {
        const auto& s = plan.segments[i];
        const auto diff = s.actualEndSec - s.requestedEndSec;
        if ((int) i < stuckSegment && std::abs (diff) > tolerance)
        {
            const auto text = plan.segments.size() > 1 ? TRANS ("Segment {n} ends at {actual} instead of {requested} ({diff} s).")
                                                       : TRANS ("The session ends at {actual} instead of {requested} ({diff} s).");
            warnings.push_back ({ PlanWarning::Code::boundaryOff,
                                  text.replace ("{n}", juce::String ((int) i + 1))
                                      .replace ("{actual}", formatClock (s.actualEndSec))
                                      .replace ("{requested}", formatClock (s.requestedEndSec))
                                      .replace ("{diff}", (diff > 0 ? "+" : "-") + juce::String ((int) roundHalfUp (std::abs (diff)))),
                                  (int) i });
        }
    }

    plan.durationSec = curve.durationSec;
    plan.infinite = curve.infinite;
    plan.crossfadeSec = spec.crossfadeSec;
    plan.entries = std::move (result.entries);
    plan.warnings = std::move (warnings);
    plan.relaxations = relaxations;
    plan.seed = spec.seed;
    return plan;
}

namespace
{
    PlannerOptions optionsFrom (const LiveChanges& changes)
    {
        PlannerOptions o;
        o.weights = changes.weights;
        o.beamWidth = changes.beamWidth;
        o.childrenPerState = changes.childrenPerState;
        o.horizonSec = changes.horizonSec;
        o.excludeIds = changes.excludeIds;
        return o;
    }
}

MixPlan replanAfter (const SessionSpec& spec, const TrackPool& pool, const MixPlan& previous,
                     int keepThroughIndex, const LiveChanges& changes)
{
    auto options = optionsFrom (changes);
    const auto split = (size_t) std::clamp (keepThroughIndex + 1, 0, (int) previous.entries.size());
    options.prefix.assign (previous.entries.begin(), previous.entries.begin() + (std::ptrdiff_t) split);

    for (auto i = split; i < previous.entries.size(); ++i)
    {
        const auto& e = previous.entries[i];
        if ((e.pinned || changes.keepIds.contains (e.track->id)) && ! changes.excludeIds.contains (e.track->id))
            options.anchors.push_back (e);
    }

    return planMix (spec, pool, options);
}

MixPlan replanMix (const SessionSpec& spec, const TrackPool& pool, const MixPlan& previous,
                   double fromSec, const LiveChanges& changes)
{
    int started = 0;
    for (const auto& e : previous.entries)
        if (e.startSec < fromSec)
            ++started;

    return replanAfter (spec, pool, previous, started - 1, changes);
}

MixPlan swapEntry (const SessionSpec& spec, const TrackPool& pool, const MixPlan& previous,
                   int index, int keepThroughIndex, const LiveChanges& changes)
{
    if (index < 0 || index >= (int) previous.entries.size() || index <= keepThroughIndex)
        return previous;

    auto next = changes;
    next.excludeIds.add (previous.entries[(size_t) index].track->id);
    for (auto i = std::max (0, keepThroughIndex + 1); i < (int) previous.entries.size(); ++i)
        if (i != index)
            next.keepIds.add (previous.entries[(size_t) i].track->id);

    return replanAfter (spec, pool, previous, keepThroughIndex, next);
}

MixPlan extendPlan (const SessionSpec& spec, const TrackPool& pool, const MixPlan& previous,
                    double moreSec, const LiveChanges& changes)
{
    auto options = optionsFrom (changes);
    options.prefix = previous.entries;
    options.horizonSec = previous.durationSec + moreSec;
    return planMix (spec, pool, options);
}

} // namespace bati::autodj
