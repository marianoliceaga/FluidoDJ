#pragma once

#include "streaming/OAuth.h"
#include "streaming/StreamingProvider.h"

namespace bati
{

/** Beatport Streaming (beatport.com): the user signs in with their own Beatport account
    and FluidoDJ uses their subscription.

    WAITING FOR THE PARTNER AGREEMENT. Beatport's API (v4) is only open to approved partners,
    so this provider is only built into the app with -DFLUIDODJ_BEATPORT=ON and the client id
    Beatport gives us (see docs/BEATPORT.md). What is ready: sign-in in the browser (OAuth
    with PKCE, tokens kept with DPAPI), catalogue search and genre charts, the account's
    plan and its offline allowance, and the offline library (OfflineLocker). What needs
    Beatport's partner documentation: the full-track stream and its protection, so every
    track is listed as not playable until then. Endpoints and fields marked "unverified"
    come from Beatport's public catalogue and must be checked against the partner docs. */
class BeatportProvider : public StreamingProvider
{
public:
    static constexpr int pageSize = 50;

    struct Config
    {
        juce::String apiBase { "https://api.beatport.com/v4" };
        juce::String clientId;
        int redirectPort = 47615;
        juce::File tokenFile;
    };

    explicit BeatportProvider (Config);

    juce::String getId() const override   { return "beatport"; }
    juce::String getName() const override { return "Beatport"; }
    juce::StringArray getTrendingGenres() const override;

    StreamingResults search (const juce::String& query, int page) override;
    StreamingResults getTrending (const juce::String& genre) override;
    juce::StringArray getStreamUrls (const StreamingTrack&) override;

    juce::String getLicenceNotice() const override;
    juce::URL getTermsUrl() const override;
    juce::URL getPrivacyUrl() const override;
    juce::String getTermsLabel() const override { return "terms of use"; }

    bool needsAccount() const override { return true; }
    Account getAccount() const override;
    bool signIn (juce::String& error) override;
    bool refreshAccount (juce::String& error) override;
    void signOut() override;
    void cancelSignIn() override { cancelled = true; }

    //== Parsing (public for the tests) ==========================================
    /** Tracks from a v4 catalogue answer: a "results" or "tracks" array, or a bare array. */
    static std::vector<StreamingTrack> parseTracks (const juce::var& response);

    /** The plan of a subscription name ("Beatport Streaming Professional") and what it
        allows: DJ streaming from Advanced up, 1000 offline tracks from Professional up. */
    static Account accountForPlan (const juce::String& user, const juce::String& planName);

    /** The Beatport genre id of a chart name ("Techno (Peak Time / Driving)" -> 6). */
    static int genreId (const juce::String& name);

private:
    oauth::Client makeClient() const;
    /** A valid access token (refreshed if needed), or empty. */
    juce::String accessToken (juce::String& error);
    juce::var get (const juce::String& path, const juce::StringPairArray& parameters, juce::String& error);

    const Config config;
    mutable juce::CriticalSection lock;
    oauth::Token token;
    Account account;
    std::atomic<bool> cancelled { false };
};

} // namespace bati
