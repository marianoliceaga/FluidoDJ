#pragma once

#include "streaming/StreamingTrack.h"

namespace bati
{

/** A streaming service the browser can search and load tracks from.

    Requests block while they talk to the network, so they are only called from a
    background thread (StreamingService does that). Services that need an account
    (a subscription) say so with needsAccount() and sign in through the browser. */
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

    //== Accounts (services with a subscription) =================================
    struct Account
    {
        bool signedIn = false;
        juce::String user, plan;  // as the service names them
        bool canStream = false;   // the plan allows full tracks in DJ software
        int offlineLimit = 0;     // tracks the plan allows offline, 0 = none
    };

    virtual bool needsAccount() const { return false; }
    virtual Account getAccount() const { return {}; }

    /** Opens the service's sign-in page in the browser and waits for the answer. Blocks:
        background thread only. */
    virtual bool signIn (juce::String& error) { error = "No account needed"; return false; }

    /** Asks the service again for the account and its plan (the subscription check the
        offline library needs). Blocks. False if the service could not be reached. */
    virtual bool refreshAccount (juce::String&) { return true; }

    /** Forgets the sign-in (the saved tokens too). */
    virtual void signOut() {}

    /** Makes a sign-in that is waiting for the browser give up (the app is closing). */
    virtual void cancelSignIn() {}
};

} // namespace bati
