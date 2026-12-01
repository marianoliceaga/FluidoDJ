#pragma once

#include "streaming/StreamingProvider.h"

namespace bati
{

/** Audius (audius.co): free, no account needed.

    Requests go to an API host picked from the list that https://api.audius.co gives;
    if a host fails, the next one is tried. The app identifies itself with app_name
    (no API key). Tracks are used under the Audius API Terms and the Audius Open Music
    License: audio is only kept for the session, and every track is credited to its
    artist with a link to its Audius page. */
class AudiusProvider : public StreamingProvider
{
public:
    static constexpr const char* appName = "FluidoDJ";
    static constexpr int pageSize = 50;

    AudiusProvider() = default;

    juce::String getId() const override   { return "audius"; }
    juce::String getName() const override { return "Audius"; }
    juce::StringArray getTrendingGenres() const override;

    StreamingResults search (const juce::String& query, int page) override;
    StreamingResults getTrending (const juce::String& genre) override;
    StreamingResults searchStyle (const StyleQuery&) override;

    /** How to look a style up on Audius: its own genre, a parent genre plus words, or words
        alone (from AlbumWall-DJ packages/sources/src/audius/genres.ts). */
    struct Query
    {
        juce::String genre, text;
    };
    static Query queryForStyle (const juce::String& style);
    juce::StringArray getStreamUrls (const StreamingTrack&) override;

    juce::String getLicenceNotice() const override;
    juce::URL getTermsUrl() const override;
    juce::URL getPrivacyUrl() const override;

    /** Parses the "data" array of an Audius tracks response (public for the tests). */
    static std::vector<StreamingTrack> parseTracks (const juce::var& response);

    /** Parses the host list returned by https://api.audius.co. */
    static juce::StringArray parseHosts (const juce::var& response);

private:
    /** GETs path (e.g. "/v1/tracks/trending") with the parameters on a working host. */
    juce::var get (const juce::String& path, const juce::StringPairArray& parameters, juce::String& error);
    juce::StringArray getHosts();

    juce::CriticalSection lock;
    juce::StringArray hosts;   // discovered API hosts, the working one first
};

} // namespace bati
