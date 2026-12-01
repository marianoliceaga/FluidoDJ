#pragma once

#include <juce_core/juce_core.h>

/** Genre lookup on Discogs (api.discogs.com), the online step of genre detection.

    Discogs' API terms ask applications to say, next to the data, "Data provided by
    Discogs." with a link to the page it came from, and to state that the app is not
    affiliated with Discogs (see the About window). The consumer key and secret are
    given to the build (FLUIDODJ_DISCOGS_KEY and FLUIDODJ_DISCOGS_SECRET); without
    them the lookup is off. */
namespace bati::discogs
{

/** What Discogs says about a track. */
struct GenreMatch
{
    juce::String genre;      // a Discogs style ("Deep House") or, without one, its genre ("Hip Hop")
    juce::String family;     // its style family (see styles::genreFamily)
    double confidence = 0.0; // 0..1: share of the matching releases that agree
    int releases = 0;        // releases that matched the artist
    juce::String pageUrl;    // the release on discogs.com, for the attribution link

    /** Sure enough to write into the file's tags. */
    bool isConfident() const { return genre.isNotEmpty() && family.isNotEmpty() && confidence >= 0.5; }
};

/** True when the build has Discogs credentials. */
bool isAvailable();

/** The database search for a track (releases with that artist and track title). */
juce::URL searchUrl (const juce::String& artist, const juce::String& title);

/** Picks the genre from a search response: the style most releases by that artist
    share, preferring styles that fit a family over broad ones ("Electronic"). */
GenreMatch pickGenre (const juce::var& response, const juce::String& artist);

/** True when a search result's title ("Artist (2) - Release") is by that artist. */
bool sameArtist (const juce::String& resultTitle, const juce::String& artist);

/** Looks a track up. Blocks (background threads only) and keeps to Discogs' rate limit
    (one search a second). Sets the error and returns an empty match on failure. */
GenreMatch lookup (const juce::String& artist, const juce::String& title, juce::String& error);

} // namespace bati::discogs
