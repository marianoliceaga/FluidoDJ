#include "autodj/Handoff.h"

#include "genre/StyleCatalog.h"

#include <cmath>

namespace bati::autodj
{

int takeOverDeck (bool playingA, bool playingB, int focusedDeck)
{
    if (playingA && playingB)
        return -1;
    if (playingA)
        return 1;
    if (playingB)
        return 0;
    return juce::jlimit (0, 1, focusedDeck);
}

int backSourceDeck (bool playingA, bool playingB, int masterDeck, float heardA, float heardB)
{
    if (playingA && playingB)
    {
        if (masterDeck == 0 || masterDeck == 1)
            return masterDeck;
        return heardB > heardA ? 1 : 0;
    }

    return playingA ? 0 : playingB ? 1 : -1;
}

juce::StringArray stylesOfGenre (const juce::String& genre)
{
    juce::StringArray out;
    for (const auto& st : { styles::normalise (genre), styles::normalise (styles::genreFamily (genre)) })
        if (st.isNotEmpty())
            out.addIfNotAlreadyThere (st);
    return out;
}

double styleDistance (const juce::StringArray& a, const juce::StringArray& b)
{
    if (a.isEmpty() || b.isEmpty())
        return 0.0;

    std::set<juce::String> families, names;
    for (const auto& st : a)
    {
        names.insert (styles::normalise (st));
        if (const auto f = styles::normalise (styles::genreFamily (st)); f.isNotEmpty())
            families.insert (f);
    }

    for (const auto& st : b)
    {
        const auto n = styles::normalise (st);
        const auto f = styles::normalise (styles::genreFamily (st));
        if (names.count (n) > 0 || (f.isNotEmpty() && families.count (f) > 0))
            return 0.0;
    }

    for (const auto& st : a)
        for (const auto& nb : styles::neighbours (st))
            for (const auto& other : b)
                if (styles::normalise (nb) == styles::normalise (other))
                    return 0.4;

    return 1.2;
}

double closestTempoFactor (double bpm, double to, bool allowHalfDouble)
{
    if (bpm <= 0.0 || to <= 0.0 || ! allowHalfDouble)
        return 1.0;

    auto best = 1.0;
    for (const auto f : { 0.5, 2.0 })
        if (std::abs (bpm * f - to) < std::abs (bpm * best - to))
            best = f;
    return best;
}

TrackPtr chooseFollower (const TrackPool& pool, const Heard& heard, const TargetPoint& target,
                         const std::set<juce::String>& exclude, bool allowHalfDouble)
{
    TrackPtr best;
    auto bestCost = 0.0;

    for (const auto& t : pool)
    {
        if (t == nullptr || ! t->playable || ! t->bpm || t->bpm->bpm <= 0.0 || exclude.count (t->id) > 0)
            continue;

        const auto bpm = t->bpm->bpm;
        const auto aim = heard.bpm > 0.0 ? heard.bpm : target.ideal;
        const auto factor = closestTempoFactor (bpm, aim, allowHalfDouble);
        const auto played = bpm * factor;

        auto cost = 0.0;
        if (heard.bpm > 0.0)
        {
            // Within a couple of percent is a beatmix; past 8 % it would sound pitched.
            const auto pct = std::abs (played - heard.bpm) / heard.bpm * 100.0;
            cost += pct / 2.0 + (pct > 8.0 ? 5.0 : 0.0);
        }

        if (target.ideal > 0.0)
            cost += std::abs (played - target.ideal) / target.ideal * 100.0 * (heard.bpm > 0.0 ? 0.1 : 0.5);

        if (! juce::exactlyEqual (factor, 1.0))
            cost += 0.5;

        if (heard.key.isValid() && t->bpm->key.isValid() && ! heard.key.isCompatibleWith (t->bpm->key))
            cost += 1.0;

        cost += styleDistance (heard.styles, t->styles);

        // Playlist only: a stand-in from outside the playlists only when none of them is left.
        if (t->fallback)
            cost += 100.0;

        if (best == nullptr || cost < bestCost - 1e-9 || (std::abs (cost - bestCost) <= 1e-9 && t->id < best->id))
        {
            best = t;
            bestCost = cost;
        }
    }

    return best;
}

} // namespace bati::autodj
