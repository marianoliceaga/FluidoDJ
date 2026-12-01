#pragma once

#include "streaming/StreamingTrack.h"

namespace bati
{

/** A streaming service the browser can search and load tracks from.

    Requests block while they talk to the network, so they are only called from a
    background thread (StreamingService does that). Services that need an account or
    a subscription add their login state here when one is integrated. */
class StreamingProvider
{
public:
    virtual ~StreamingProvider() = default;

    /** Short id stored with results ("audius"). */
    virtual juce::String getId() const = 0;

    /** Name shown to the user ("Audius"). */
    virtual juce::String getName() const = 0;

    /** Genres offered for the trending chart; the first one ("") means all genres. */
    virtual juce::StringArray getTrendingGenres() const = 0;

    virtual StreamingResults search (const juce::String& query, int page) = 0;
    virtual StreamingResults getTrending (const juce::String& genre) = 0;

    /** What AlbumWall asks a service for: tracks of one style (normalised name, empty for
        any), within a tempo when the service can filter by it (0 = any). */
    struct StyleQuery
    {
        juce::String style;
        double bpmMin = 0.0, bpmMax = 0.0;
        int page = 0;
    };

    /** Tracks for AlbumWall. By default a text search for the style (or the chart when
        no style is asked for); services with genres and tempos override it. */
    virtual StreamingResults searchStyle (const StyleQuery& q)
    {
        return q.style.isEmpty() ? getTrending ({}) : search (q.style, q.page);
    }

    /** URLs that serve the full track, tried in order until one downloads. */
    virtual juce::StringArray getStreamUrls (const StreamingTrack&) = 0;

    // Attribution and legal links shown under the results.
    virtual juce::String getLicenceNotice() const = 0;
    virtual juce::URL getTermsUrl() const = 0;
    virtual juce::URL getPrivacyUrl() const = 0;

    /** What the terms link is called after the service's name ("API terms"). */
    virtual juce::String getTermsLabel() const { return "API terms"; }

    /** True if each track has its own licence, shown in a column of the results. */
    virtual bool hasTrackLicences() const { return false; }
};

} // namespace bati
