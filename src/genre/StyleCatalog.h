#pragma once

#include <juce_core/juce_core.h>

#include <vector>

/** AlbumWall-DJ's styles, grouped in families, with their typical tempos.

    The families are FluidoDJ's list of genres: a track's genre is a style from the
    table ("Tech House") or, when only the broad genre is known, a family ("House").
    Ported from AlbumWall-DJ (packages/core/src/styles.ts and style-catalog.ts). */
namespace bati::styles
{

struct BpmRange
{
    double low = 0.0, high = 0.0;

    bool isValid() const                 { return high > 0.0; }
    bool contains (double bpm) const     { return isValid() && bpm >= low && bpm <= high; }
    bool operator== (const BpmRange&) const = default;
};

/** One line of the reference table. A style with several names ("Afro House / Afro
    Tech") is one row; its names count as neighbours of each other. */
struct StyleRow
{
    const char* family;
    std::vector<const char*> names;
    BpmRange bpm;            // typical tempo, when the table gives one
    BpmRange perceivedBpm;   // the tempo it is felt at, for half- or double-time styles
    const char* hub;         // tempo hub it is usually mixed around
    const char* note;
    std::vector<const char*> links; // styles its note says it mixes into
};

const std::vector<StyleRow>& rows();

/** Styles outside the table, in the family "Otros". */
const std::vector<const char*>& otherStyles();

inline constexpr const char* otherFamily = "Otros";

/** Lowercase, accent-free, single-spaced name with common aliases resolved
    ("Drum & Bass" and "DnB" both give "drum and bass"). */
juce::String normalise (const juce::String& style);

/** Splits a comma-separated list, normalises and drops duplicates, keeping the order. */
juce::StringArray parseList (const juce::String& text);

/** The styles to suggest, by family: the table's families in order, then "Otros".
    Each style appears once, whatever its spelling. */
struct Group
{
    juce::String family;
    juce::StringArray styles;
};

const std::vector<Group>& suggestions();

/** The thirteen family names, in table order, "Otros" last. */
juce::StringArray families();

/** Family of a style in the suggestions, empty when it is not one of them. Exact names
    only, as AlbumWall-DJ does: plain "House" is in "Otros". For genre text from tags
    or online services use genreFamily(). */
juce::String familyOf (const juce::String& style);

/** Typical tempo of a style, invalid when unknown. */
BpmRange tempoRange (const juce::String& style);

/** Styles close enough to stand in for each other (normalised names). */
juce::StringArray neighbours (const juce::String& style);

/** Settles x2 / half BPM detection errors: if the value is outside every given style's
    typical range but its double or half is inside one, returns that. Unknown styles
    leave the value as it is. */
struct OctaveFix
{
    double bpm = 0.0;
    bool adjusted = false;
};

OctaveFix correctOctave (double bpm, const juce::StringArray& styles);
OctaveFix correctOctave (double bpm, const std::vector<BpmRange>& ranges);

/** The typical tempo ranges of a free-form genre: one per part of it that names a
    style ("Hip-Hop/Rap" gives hip-hop's and rap's). Empty when none is known. */
std::vector<BpmRange> tempoRanges (const juce::String& genre);

/** The family for a free-form genre, as tags and online services write it ("Deep
    House", "Hip-Hop/Rap", "Electronic; Techno", "Reggaetón"). Tries every part of the
    text: a style in the table first, then key words ("house", "techno", "cumbia"...).
    Any other genre is "Otros" (Rock, Jazz, Tango). Empty when there is no genre or it
    is too broad to place ("Electronic", "Various"). */
juce::String genreFamily (const juce::String& genre);

} // namespace bati::styles
