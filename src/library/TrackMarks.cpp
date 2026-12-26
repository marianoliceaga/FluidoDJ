#include "library/TrackMarks.h"

#include <algorithm>
#include <cmath>

namespace bati
{

namespace
{
    // The names in the file's tag and the library: never translated, never changed.
    constexpr const char* kindIds[numPhraseKinds] { "intro", "groove", "build", "drop", "break", "outro" };
    constexpr double longestTrack = 1.0e6; // seconds: anything above is a damaged value

    bool isTime (double t) { return std::isfinite (t) && t >= 0.0 && t < longestTrack; }

    /** A number, or -1 when the text is not one. */
    double parseTime (const juce::String& text)
    {
        const auto t = text.trim();
        return t.isNotEmpty() && t.containsOnly ("0123456789.") ? t.getDoubleValue() : -1.0;
    }
}

//== PhraseMap ===================================================================
PhraseMap::PhraseMap (std::vector<Phrase> list)
    : known (true)
{
    list.erase (std::remove_if (list.begin(), list.end(), [] (const Phrase& p) { return ! isTime (p.start); }), list.end());
    std::stable_sort (list.begin(), list.end(), [] (const Phrase& a, const Phrase& b) { return a.start < b.start; });

    for (const auto& p : list)
        if (phrases.empty() || p.start - phrases.back().start >= minLength)
            phrases.push_back (p);
}

int PhraseMap::indexAt (double seconds) const noexcept
{
    const auto next = std::upper_bound (phrases.begin(), phrases.end(), seconds,
                                        [] (double t, const Phrase& p) { return t < p.start; });
    return (int) (next - phrases.begin()) - 1;
}

PhraseMap PhraseMap::withKind (int index, PhraseKind kind) const
{
    auto result = *this;
    if (juce::isPositiveAndBelow (index, (int) phrases.size()))
    {
        result.phrases[(size_t) index].kind = kind;
        result.edited = true;
    }
    return result;
}

bool PhraseMap::canMoveStart (int index, double seconds) const
{
    if (! juce::isPositiveAndBelow (index, (int) phrases.size()) || ! isTime (seconds))
        return false;

    const auto i = (size_t) index;
    return (i == 0 || seconds >= phrases[i - 1].start + minLength)
        && (i + 1 == phrases.size() || seconds <= phrases[i + 1].start - minLength);
}

PhraseMap PhraseMap::withStart (int index, double seconds) const
{
    auto result = *this;
    if (canMoveStart (index, seconds))
    {
        result.phrases[(size_t) index].start = seconds;
        result.edited = true;
    }
    return result;
}

PhraseMap PhraseMap::without (int index) const
{
    auto result = *this;
    if (! juce::isPositiveAndBelow (index, (int) phrases.size()))
        return result;

    if (index == 0 && phrases.size() > 1)
        result.phrases[1].start = phrases[0].start;

    result.phrases.erase (result.phrases.begin() + index);
    result.edited = true;
    return result;
}

juce::String PhraseMap::toString() const
{
    if (! known)
        return {};

    juce::StringArray parts { edited ? "1e" : "1" };
    for (const auto& p : phrases)
        parts.add (juce::String (p.start, 3) + ":" + kindIds[(size_t) p.kind]);
    return parts.joinIntoString (";");
}

PhraseMap PhraseMap::fromString (const juce::String& text)
{
    const auto parts = juce::StringArray::fromTokens (text.trim(), ";", {});
    if (parts.isEmpty() || (parts[0] != "1" && parts[0] != "1e"))
        return {};

    std::vector<Phrase> list;
    for (int i = 1; i < parts.size(); ++i)
    {
        const auto start = parseTime (parts[i].upToFirstOccurrenceOf (":", false, false));
        const auto id = parts[i].fromFirstOccurrenceOf (":", false, false).trim();
        const auto kind = std::find_if (std::begin (kindIds), std::end (kindIds), [&id] (const char* k) { return id == k; });
        if (start >= 0.0 && kind != std::end (kindIds))
            list.push_back ({ start, (PhraseKind) (kind - std::begin (kindIds)) });
    }

    PhraseMap map (std::move (list));
    map.edited = parts[0] == "1e";
    return map;
}

//== VocalMap ====================================================================
VocalMap::VocalMap (std::vector<Stretch> list)
    : known (true)
{
    list.erase (std::remove_if (list.begin(), list.end(), [] (const Stretch& s)
    {
        return ! isTime (s.start) || ! isTime (s.end) || s.end <= s.start;
    }), list.end());
    std::stable_sort (list.begin(), list.end(), [] (const Stretch& a, const Stretch& b) { return a.start < b.start; });

    for (const auto& s : list)
    {
        if (! stretches.empty() && s.start <= stretches.back().end)
            stretches.back().end = juce::jmax (stretches.back().end, s.end);
        else
            stretches.push_back (s);
    }
}

bool VocalMap::isVocalAt (double seconds) const noexcept
{
    const auto next = std::upper_bound (stretches.begin(), stretches.end(), seconds,
                                        [] (double t, const Stretch& s) { return t < s.start; });
    return next != stretches.begin() && seconds < std::prev (next)->end;
}

juce::String VocalMap::toString() const
{
    if (! known)
        return {};

    juce::StringArray parts { "1" };
    for (const auto& s : stretches)
        parts.add (juce::String (s.start, 2) + "-" + juce::String (s.end, 2));
    return parts.joinIntoString (";");
}

VocalMap VocalMap::fromString (const juce::String& text)
{
    const auto parts = juce::StringArray::fromTokens (text.trim(), ";", {});
    if (parts.isEmpty() || parts[0] != "1")
        return {};

    std::vector<Stretch> list;
    for (int i = 1; i < parts.size(); ++i)
        list.push_back ({ parseTime (parts[i].upToFirstOccurrenceOf ("-", false, false)),
                          parseTime (parts[i].fromFirstOccurrenceOf ("-", false, false)) });
    return VocalMap (std::move (list));
}

} // namespace bati
