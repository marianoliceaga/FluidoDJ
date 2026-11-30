#pragma once

#include "streaming/StreamingProvider.h"

namespace bati
{

/** The Internet Archive (archive.org): netlabel releases and other community audio,
    free, no account needed.

    Only items whose licence allows commercial use and adaptation are listed: Creative
    Commons BY and BY-SA, CC0 and public domain (never NC or ND). A search finds items
    (releases); each item's metadata is then read to list its tracks. The Archive has
    no BPM or key: the local analysis fills them in once a track is on a deck. */
class ArchiveProvider : public StreamingProvider
{
public:
    static constexpr int itemsPerPage = 12;
    static constexpr int maxTracksPerItem = 30;
    static constexpr double minTrackSeconds = 60.0;

    /** A release found by a search. */
    struct Item
    {
        juce::String id, title, creator, licence, genre;
    };

    juce::String getId() const override   { return "archive"; }
    juce::String getName() const override { return "Internet Archive"; }
    juce::StringArray getTrendingGenres() const override;

    StreamingResults search (const juce::String& query, int page) override;
    StreamingResults getTrending (const juce::String& genre) override;
    juce::StringArray getStreamUrls (const StreamingTrack& track) override { return track.streamUrls; }

    juce::String getLicenceNotice() const override;
    juce::URL getTermsUrl() const override;
    juce::URL getPrivacyUrl() const override;
    juce::String getTermsLabel() const override { return "terms of use"; }
    bool hasTrackLicences() const override      { return true; }

    //== Parsing (public for the tests) ==========================================
    /** "CC BY 4.0", "CC BY-SA 3.0", "CC0 1.0" or "Public domain" for a licence URL that
        allows commercial use and adaptation; empty for any other (NC, ND, unknown). */
    static juce::String licenceName (const juce::String& licenceUrl);

    /** Seconds from "269.6" or "4:29" / "1:02:33". */
    static double parseLength (const juce::String& text);

    /** The items of an advancedsearch response whose licence is accepted. */
    static std::vector<Item> parseSearch (const juce::var& response, int* numFound = nullptr);

    /** The playable tracks of an item, from its metadata response. */
    static std::vector<StreamingTrack> parseItem (const juce::var& metadata, const Item& item);

    /** The Lucene query sent for a search or a chart. */
    static juce::String buildQuery (const juce::String& userQuery, const juce::String& genre);

private:
    StreamingResults run (const juce::String& query, const juce::String& sort, int page);
};

} // namespace bati
