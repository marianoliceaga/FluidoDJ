#include "autodj/Music.h"

#include "genre/StyleCatalog.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace bati::autodj
{

//==============================================================================
double Rng::next()
{
    state += 0x6d2b79f5u;
    auto t = state;
    t = (t ^ (t >> 15)) * (t | 1u);
    t ^= t + (t ^ (t >> 7)) * (t | 61u);
    return (double) (t ^ (t >> 14)) / 4294967296.0;
}

//==============================================================================
int camelotDistance (const MusicalKey& a, const MusicalKey& b)
{
    const auto diff = std::abs (a.number - b.number);
    return std::min (diff, 12 - diff) + (a.major == b.major ? 0 : 1);
}

double keyTransitionCost (const MusicalKey& a, const MusicalKey& b)
{
    static constexpr double costs[] { 0.0, 0.25, 0.6 };
    const auto d = camelotDistance (a, b);
    return d < 3 ? costs[d] : 1.0;
}

//==============================================================================
double bandDeviationPct (double bpm, const TargetPoint& target)
{
    if (bpm < target.min) return (target.min - bpm) / target.min * 100.0;
    if (bpm > target.max) return (bpm - target.max) / target.max * 100.0;
    return 0.0;
}

double idealDeviationPct (double bpm, const TargetPoint& target)
{
    return (bpm - target.ideal) / target.ideal * 100.0;
}

EffectiveBpm pickEffectiveBpm (double rawBpm, const TargetPoint& target, bool allowHalfDouble)
{
    static const std::vector<double> all { 1.0, 2.0, 0.5 }, native { 1.0 };
    EffectiveBpm best { rawBpm, 1.0 };
    auto bestScore = std::numeric_limits<double>::infinity();

    for (auto f : allowHalfDouble ? all : native)
    {
        const auto eff = rawBpm * f;
        const auto score = bandDeviationPct (eff, target) * 1000.0 + std::abs (idealDeviationPct (eff, target));
        if (score < bestScore - 1e-9)
        {
            best = { eff, f };
            bestScore = score;
        }
    }

    return best;
}

//==============================================================================
namespace
{
    TargetPoint point (double bpm) { return { bpm, bpm, bpm }; }

    TargetPoint segmentPoint (const SegmentSpec& segment, double fraction)
    {
        const auto& bpm = segment.bpm;
        switch (bpm.kind)
        {
            case BpmSpec::Kind::fixed: return point (bpm.from);
            case BpmSpec::Kind::ramp:  return point (bpm.from + (bpm.to - bpm.from) * fraction);
            case BpmSpec::Kind::range: return { (bpm.from + bpm.to) / 2.0, bpm.from, bpm.to };
        }
        return point (bpm.from);
    }

    double quantile (const std::vector<double>& sorted, double q)
    {
        const auto pos = (double) (sorted.size() - 1) * q;
        const auto lo = (size_t) std::floor (pos);
        const auto hi = (size_t) std::ceil (pos);
        return sorted[lo] + (sorted[hi] - sorted[lo]) * (pos - (double) lo);
    }
}

TargetCurve buildTargetCurve (const SessionSpec& spec, const std::vector<double>& poolBpms,
                              std::optional<double> horizonSec)
{
    TargetCurve curve;

    if (! spec.segments.empty())
    {
        double acc = 0.0;
        for (const auto& s : spec.segments)
            curve.boundariesSec.push_back (acc += s.durationSec);

        curve.durationSec = acc;
        curve.infinite = false;
        const auto segments = spec.segments;
        const auto boundaries = curve.boundariesSec;

        curve.pointAt = [segments, boundaries] (double t)
        {
            auto i = boundaries.size() - 1;
            for (size_t k = 0; k < boundaries.size(); ++k)
                if (t < boundaries[k]) { i = k; break; }

            const auto& segment = segments[i];
            const auto start = i == 0 ? 0.0 : boundaries[i - 1];
            const auto fraction = std::clamp ((t - start) / segment.durationSec, 0.0, 1.0);
            return segmentPoint (segment, fraction);
        };
        return curve;
    }

    const auto duration = ! spec.infinite && spec.durationSec.has_value() ? *spec.durationSec
                                                                          : horizonSec.value_or (defaultSessionSec);
    curve.durationSec = duration;
    curve.infinite = spec.infinite;
    curve.boundariesSec = { duration };

    if (spec.bpmRange.has_value())
    {
        const auto [min, max] = *spec.bpmRange;
        const auto mid = (min + max) / 2.0;
        const auto progress = [duration] (double t) { return std::clamp (t / (duration * shapeRampFraction), 0.0, 1.0); };

        switch (spec.shape)
        {
            case CurveShape::asc:  curve.pointAt = [=] (double t) { return point (min + (max - min) * progress (t)); }; break;
            case CurveShape::desc: curve.pointAt = [=] (double t) { return point (max - (max - min) * progress (t)); }; break;
            case CurveShape::flat: curve.pointAt = [=] (double)   { return TargetPoint { mid, min, max }; }; break;
            case CurveShape::wave:
                curve.pointAt = [=] (double t)
                {
                    return point (mid + (max - min) / 2.0 * std::sin (juce::MathConstants<double>::twoPi * t / wavePeriodSec));
                };
                break;
        }
        return curve;
    }

    // Styles only: a flat band around the typical tempo of the matching tracks.
    auto sorted = poolBpms;
    std::sort (sorted.begin(), sorted.end());
    const auto band = sorted.empty() ? TargetPoint { 120.0, 100.0, 140.0 }
                                     : TargetPoint { quantile (sorted, 0.5), quantile (sorted, 0.25), quantile (sorted, 0.75) };
    curve.pointAt = [band] (double) { return band; };
    return curve;
}

std::vector<BpmBand> bpmWindowsFor (const SessionSpec& spec)
{
    if (! spec.bpmRange.has_value() && spec.segments.empty())
        return {};

    constexpr int samplesPerSegment = 12;
    const auto curve = buildTargetCurve (spec);
    const auto tol = std::max (spec.bpmTolerancePct, maxRelaxedTolerancePct) / 100.0;
    std::vector<BpmBand> windows;

    for (size_t i = 0; i < curve.boundariesSec.size(); ++i)
    {
        const auto end = curve.boundariesSec[i];
        const auto start = i == 0 ? 0.0 : curve.boundariesSec[i - 1];
        auto min = std::numeric_limits<double>::infinity();
        auto max = -min;

        for (int k = 0; k <= samplesPerSegment; ++k)
        {
            const auto p = curve.at (std::min (start + (end - start) * k / samplesPerSegment, end - 1e-6));
            min = std::min (min, p.min);
            max = std::max (max, p.max);
        }

        auto lo = min * (1.0 - tol);
        auto hi = max * (1.0 + tol);
        if (spec.bpmRange.has_value())
        {
            lo = std::max (lo, spec.bpmRange->min);
            hi = std::min (hi, spec.bpmRange->max);
        }

        // Rounded to 6 decimals first so float noise (183.60000000000002) does not raise the ceiling.
        const auto clean = [] (double x) { return std::round (x * 1e6) / 1e6; };
        windows.push_back ({ std::floor (clean (lo * 10.0)) / 10.0, std::ceil (clean (hi * 10.0)) / 10.0 });
    }

    std::sort (windows.begin(), windows.end(), [] (const BpmBand& a, const BpmBand& b) { return a.min < b.min; });
    std::vector<BpmBand> merged;
    for (const auto& w : windows)
    {
        if (! merged.empty() && w.min <= merged.back().max)
            merged.back().max = std::max (merged.back().max, w.max);
        else
            merged.push_back (w);
    }
    return merged;
}

juce::StringArray stylesOf (const SessionSpec& spec)
{
    juce::StringArray out;
    for (const auto& s : spec.styles)
        out.addIfNotAlreadyThere (s);

    for (const auto& segment : spec.segments)
        for (const auto& s : segment.styles)
            out.addIfNotAlreadyThere (s);

    return out;
}

//==============================================================================
TrackPool applyOverrides (const TrackPool& tracks, const BpmOverrides& overrides, const juce::String& resolvedAt)
{
    TrackPool out;
    out.reserve (tracks.size());

    for (const auto& track : tracks)
    {
        const auto found = overrides.find (track->id);
        if (found == overrides.end())
        {
            out.push_back (track);
            continue;
        }

        auto copy = std::make_shared<CandidateTrack> (*track);
        BpmInfo info;
        info.bpm = found->second.bpm;
        info.key = found->second.key.isValid() ? found->second.key
                                               : (track->bpm.has_value() ? track->bpm->key : MusicalKey {});
        info.source = "manual";
        info.confidence = 1.0;
        info.resolvedAt = resolvedAt;
        copy->bpm = info;
        out.push_back (std::move (copy));
    }

    return out;
}

TrackPtr withAnalysis (const TrackPtr& track, const AnalysisSummary& analysis)
{
    const auto key = analysis.key.isValid() && analysis.keyConfidence >= minKeyConfidence ? analysis.key : MusicalKey {};

    if (track->bpm.has_value())
    {
        if (track->bpm->key.isValid() || ! key.isValid())
            return track;

        auto copy = std::make_shared<CandidateTrack> (*track);
        copy->bpm->key = key;
        return copy;
    }

    if (analysis.bpm <= 0.0)
        return track;

    const auto corrected = styles::correctOctave (analysis.bpm, track->styles);
    const auto confidence = (0.5 + 0.3 * analysis.bpmConfidence) * (corrected.adjusted ? 0.8 : 1.0);

    auto copy = std::make_shared<CandidateTrack> (*track);
    BpmInfo info;
    info.bpm = round2 (corrected.bpm);
    info.key = key;
    info.source = "analysis";
    info.confidence = round2 (confidence);
    info.octaveAdjusted = corrected.adjusted;
    info.resolvedAt = analysis.analyzedAt;
    copy->bpm = info;
    return copy;
}

//==============================================================================
double entrySlotEnd (const PlanEntry& entry, double crossfadeSec)
{
    return entry.startSec + entry.cueOutSec - entry.cueInSec - crossfadeSec;
}

std::vector<TimelineItem> playbackTimeline (const MixPlan& plan)
{
    std::vector<TimelineItem> items;
    auto start = plan.entries.empty() ? 0.0 : plan.entries.front().startSec;
    auto fadeIn = 0.0;

    for (size_t i = 0; i < plan.entries.size(); ++i)
    {
        const auto& entry = plan.entries[i];
        const auto length = entry.cueOutSec - entry.cueInSec;
        if (entry.resumed)
        {
            start = entry.startSec;
            fadeIn = 0.0;
        }

        const auto hasNext = i + 1 < plan.entries.size();
        auto fadeOut = std::min (plan.crossfadeSec, length / 2.0);
        if (hasNext)
        {
            const auto& next = plan.entries[i + 1];
            fadeOut = std::min (fadeOut, (next.cueOutSec - next.cueInSec) / 2.0);
        }

        items.push_back ({ (int) i, start, start + length, fadeIn, fadeOut });
        start = start + length - (hasNext ? fadeOut : 0.0);
        fadeIn = fadeOut;
    }

    return items;
}

Gains crossfadeGains (double progress)
{
    const auto p = std::clamp (progress, 0.0, 1.0);
    return { std::cos (p * juce::MathConstants<double>::halfPi), std::sin (p * juce::MathConstants<double>::halfPi) };
}

juce::String formatClock (double totalSec)
{
    jassert (std::isfinite (totalSec) && totalSec >= 0.0);
    const auto whole = (juce::int64) std::floor (juce::jmax (0.0, totalSec));
    const auto h = whole / 3600, m = (whole % 3600) / 60, s = whole % 60;
    const auto ss = juce::String (s).paddedLeft ('0', 2);
    return h > 0 ? juce::String (h) + ":" + juce::String (m).paddedLeft ('0', 2) + ":" + ss
                 : juce::String (m) + ":" + ss;
}

} // namespace bati::autodj
