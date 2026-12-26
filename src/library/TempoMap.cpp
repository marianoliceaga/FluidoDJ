#include "library/TempoMap.h"

#include <algorithm>
#include <cmath>

namespace bati
{

namespace
{
    int wrapBar (juce::int64 beat) { return (int) ((beat % 4 + 4) % 4); }

    bool isUsable (const TempoMap::Marker& m)
    {
        return std::isfinite (m.seconds) && std::isfinite (m.bpm) && m.bpm >= TempoMap::minBpm && m.bpm <= TempoMap::maxBpm;
    }
}

TempoMap::TempoMap (std::vector<Marker> list)
{
    list.erase (std::remove_if (list.begin(), list.end(), [] (const Marker& m) { return ! isUsable (m); }), list.end());
    std::stable_sort (list.begin(), list.end(), [] (const Marker& a, const Marker& b) { return a.seconds < b.seconds; });

    for (auto m : list)
    {
        m.beatInBar = wrapBar (m.beatInBar);
        m.beat = 0;

        if (! markers.empty())
        {
            auto& previous = markers.back();
            const auto length = m.seconds - previous.seconds;
            const auto beats = (juce::int64) std::llround (length * previous.bpm / 60.0);
            if (beats < 1)
                continue;

            const auto fitted = (double) beats * 60.0 / length;
            if (fitted < minBpm || fitted > maxBpm)
                continue;

            previous.bpm = fitted;
            m.beat = previous.beat + beats;
        }

        markers.push_back (m);
    }
}

TempoMap TempoMap::fixed (double bpm, double firstDownbeat)
{
    if (bpm <= 0.0 || firstDownbeat < 0.0)
        return {};

    // Not checked against the range above: a fixed grid is whatever the library holds.
    TempoMap map;
    map.markers.push_back ({ firstDownbeat, bpm, 0, 0 });
    return map;
}

int TempoMap::markerAt (double seconds) const noexcept
{
    if (markers.empty())
        return -1;

    const auto next = std::upper_bound (markers.begin(), markers.end(), seconds,
                                        [] (double t, const Marker& m) { return t < m.seconds; });
    return juce::jmax (0, (int) (next - markers.begin()) - 1);
}

int TempoMap::markerOfBeat (double beat) const noexcept
{
    if (markers.empty())
        return -1;

    const auto next = std::upper_bound (markers.begin(), markers.end(), beat,
                                        [] (double b, const Marker& m) { return b < (double) m.beat; });
    return juce::jmax (0, (int) (next - markers.begin()) - 1);
}

double TempoMap::bpmAt (double seconds) const noexcept
{
    const auto i = markerAt (seconds);
    return i >= 0 ? markers[(size_t) i].bpm : 0.0;
}

double TempoMap::beatAt (double seconds) const noexcept
{
    const auto i = markerAt (seconds);
    if (i < 0)
        return 0.0;

    const auto& m = markers[(size_t) i];
    return (double) m.beat + (seconds - m.seconds) * m.bpm / 60.0;
}

double TempoMap::timeOfBeat (double beat) const noexcept
{
    const auto i = markerOfBeat (beat);
    if (i < 0)
        return 0.0;

    const auto& m = markers[(size_t) i];
    return m.seconds + (beat - (double) m.beat) * 60.0 / m.bpm;
}

int TempoMap::beatInBar (juce::int64 beat) const noexcept
{
    const auto i = markerOfBeat ((double) beat);
    if (i < 0)
        return 0;

    const auto& m = markers[(size_t) i];
    return wrapBar (beat - m.beat + m.beatInBar);
}

double TempoMap::averageBpm (double trackSeconds) const noexcept
{
    if (markers.empty())
        return 0.0;
    if (! isVariable())
        return markers.front().bpm;

    const auto end = juce::jmax (trackSeconds, markers.back().seconds);
    return end > 0.0 ? (beatAt (end) - beatAt (0.0)) * 60.0 / end : markers.front().bpm;
}

double TempoMap::firstDownbeat() const noexcept
{
    if (markers.empty())
        return -1.0;

    auto beat = (juce::int64) std::ceil (beatAt (0.0) - 1.0e-6);
    while (beatInBar (beat) != 0)
        ++beat;
    return juce::jmax (0.0, timeOfBeat ((double) beat));
}

double TempoMap::tempoSpread (double from, double to) const noexcept
{
    const auto first = markerAt (from), last = markerAt (to);
    if (first < 0)
        return 0.0;

    auto low = markers[(size_t) first].bpm, high = low;
    for (int i = first + 1; i <= last; ++i)
    {
        low  = juce::jmin (low, markers[(size_t) i].bpm);
        high = juce::jmax (high, markers[(size_t) i].bpm);
    }
    return high / low - 1.0;
}

TempoMap TempoMap::scaled (double factor) const
{
    std::vector<Marker> result;
    for (auto m : markers)
    {
        // Half as fast: only the markers that still fall on a beat can stay, and the
        // tempo of the others is spread over the stretch.
        const auto beat = (double) m.beat * factor;
        if (std::abs (beat - std::round (beat)) > 1.0e-6)
            continue;

        m.bpm *= factor;
        if (! result.empty())
            result.back().bpm = (beat - (double) result.back().beat) * 60.0 / (m.seconds - result.back().seconds);
        m.beat = (juce::int64) std::llround (beat);
        m.beatInBar = wrapBar ((juce::int64) std::floor (m.beatInBar * factor));
        result.push_back (m);
    }
    return TempoMap (std::move (result));
}

//== Editing =====================================================================
TempoMap TempoMap::withMarkerAt (double seconds) const
{
    if (markers.empty())
        return {};

    const auto beat = (juce::int64) std::llround (beatAt (seconds));
    auto list = markers;

    for (size_t i = 0; i < list.size(); ++i)
    {
        if (list[i].beat != beat)
            continue;

        // The last marker keeps its own tempo; the one before takes up the change.
        list[i].seconds = seconds;
        for (size_t k = 0; k + 1 < list.size(); ++k)
            list[k].bpm = (double) (list[k + 1].beat - list[k].beat) * 60.0 / (list[k + 1].seconds - list[k].seconds);
        return TempoMap (std::move (list));
    }

    Marker added { seconds, bpmAt (seconds), beatInBar (beat), beat };

    // Before the first marker the beats run back from it.
    list.insert (std::upper_bound (list.begin(), list.end(), added, [] (const Marker& a, const Marker& b) { return a.beat < b.beat; }), added);
    for (size_t k = 0; k + 1 < list.size(); ++k)
        list[k].bpm = (double) (list[k + 1].beat - list[k].beat) * 60.0 / (list[k + 1].seconds - list[k].seconds);
    return TempoMap (std::move (list));
}

TempoMap TempoMap::withoutMarkerNear (double seconds) const
{
    if (! isVariable())
        return *this;

    auto list = markers;
    const auto nearest = std::min_element (list.begin(), list.end(), [seconds] (const Marker& a, const Marker& b)
    {
        return std::abs (a.seconds - seconds) < std::abs (b.seconds - seconds);
    });

    const auto index = (size_t) (nearest - list.begin());
    list.erase (nearest);
    if (index > 0 && index < list.size())
        list[index - 1].bpm = (double) (list[index].beat - list[index - 1].beat) * 60.0
                                / (list[index].seconds - list[index - 1].seconds);
    return TempoMap (std::move (list));
}

TempoMap TempoMap::withBeatAt (double seconds) const
{
    if (markers.empty())
        return {};

    const auto shift = seconds - timeOfBeat (std::round (beatAt (seconds)));
    const auto i = (size_t) markerAt (seconds);

    auto list = markers;
    list[i].seconds += shift;
    if (i + 1 < list.size())
        list[i + 1].seconds += shift;

    for (size_t k = 0; k + 1 < list.size(); ++k)
        list[k].bpm = (double) (list[k + 1].beat - list[k].beat) * 60.0 / (list[k + 1].seconds - list[k].seconds);
    return TempoMap (std::move (list));
}

TempoMap TempoMap::withDownbeatAt (double seconds) const
{
    if (markers.empty())
        return {};

    auto list = markers;
    auto& m = list[(size_t) markerAt (seconds)];
    m.beatInBar = wrapBar (m.beat - (juce::int64) std::llround (beatAt (seconds)));
    return TempoMap (std::move (list));
}

//== Text ========================================================================
juce::String TempoMap::toString() const
{
    if (! isVariable())
        return {};

    juce::StringArray parts;
    for (const auto& m : markers)
        parts.add (juce::String (m.seconds, 6) + ":" + juce::String (m.bpm, 4) + ":" + juce::String (m.beatInBar + 1));
    return parts.joinIntoString (";");
}

TempoMap TempoMap::fromString (const juce::String& text)
{
    std::vector<Marker> list;
    for (const auto& part : juce::StringArray::fromTokens (text, ";", {}))
    {
        const auto fields = juce::StringArray::fromTokens (part.trim(), ":", {});
        if (fields.size() == 3)
            list.push_back ({ fields[0].getDoubleValue(), fields[1].getDoubleValue(), fields[2].getIntValue() - 1, 0 });
    }

    TempoMap map (std::move (list));
    return map.isVariable() ? map : TempoMap {};
}

bool TempoMap::operator== (const TempoMap& other) const
{
    return std::equal (markers.begin(), markers.end(), other.markers.begin(), other.markers.end(),
                       [] (const Marker& a, const Marker& b)
    {
        return std::abs (a.seconds - b.seconds) < 1.0e-6 && std::abs (a.bpm - b.bpm) < 1.0e-3
            && a.beatInBar == b.beatInBar && a.beat == b.beat;
    });
}

} // namespace bati
