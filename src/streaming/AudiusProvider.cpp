#include "streaming/AudiusProvider.h"

#include "streaming/StreamingHttp.h"
#include "genre/StyleCatalog.h"

#include <map>

namespace bati
{

namespace
{
    constexpr const char* discoveryUrl = "https://api.audius.co";
    using streaming::fetchJson;
    using streaming::toDouble;

    /** True unless the field exists and is false. */
    bool notFalse (const juce::var& v)
    {
        return v.isVoid() || v.isUndefined() || (bool) v;
    }

    /** The same URL on another host: "https://a.com/x?y" + "https://b.org" -> "https://b.org/x?y". */
    juce::String onHost (const juce::String& url, const juce::String& host)
    {
        const auto schemeEnd = url.indexOf ("://");
        if (schemeEnd < 0)
            return {};

        const auto pathStart = url.indexOf (schemeEnd + 3, "/");
        if (pathStart < 0)
            return {};

        return host.trimCharactersAtEnd ("/") + url.substring (pathStart);
    }
}

juce::StringArray AudiusProvider::getTrendingGenres() const
{
    // "" = all genres. The names are Audius' own genre names.
    return { "", "Electronic", "House", "Deep House", "Tech House", "Progressive House", "Techno", "Trance",
             "Drum & Bass", "Dubstep", "Trap", "Future Bass", "Hardstyle", "Moombahton", "Breakbeat", "Disco",
             "Funk", "Downtempo", "Ambient", "Hip-Hop/Rap", "R&B/Soul", "Pop", "Latin", "Afrobeats", "Reggae",
             "Jersey Club" };
}

juce::String AudiusProvider::getLicenceNotice() const
{
    return "Music from Audius under the Audius Open Music License. (C) each artist.";
}

juce::URL AudiusProvider::getTermsUrl() const
{
    return juce::URL ("https://audius.co/legal/api-terms");
}

juce::URL AudiusProvider::getPrivacyUrl() const
{
    return juce::URL ("https://audius.co/legal/privacy-policy");
}

//== Requests ====================================================================
StreamingResults AudiusProvider::search (const juce::String& query, int page)
{
    StreamingResults results;

    juce::StringPairArray parameters;
    parameters.set ("query", query);
    parameters.set ("limit", juce::String (pageSize));
    parameters.set ("offset", juce::String (juce::jmax (0, page) * pageSize));

    const auto json = get ("/v1/tracks/search", parameters, results.error);
    results.tracks = parseTracks (json);
    results.hasMore = (int) results.tracks.size() >= pageSize;
    return results;
}

AudiusProvider::Query AudiusProvider::queryForStyle (const juce::String& style)
{
    // Genre values the Audius API accepts.
    static const juce::StringArray genres { "Electronic", "Rock", "Metal", "Alternative", "Hip-Hop/Rap", "Experimental",
        "Punk", "Folk", "Pop", "Ambient", "Soundtrack", "World", "Jazz", "Acoustic", "Funk", "R&B/Soul", "Devotional",
        "Classical", "Reggae", "Country", "Blues", "Latin", "Lo-Fi", "Hyperpop", "Dancehall", "Techno", "Trap", "House",
        "Tech House", "Deep House", "Disco", "Electro", "Jungle", "Progressive House", "Hardstyle", "Glitch Hop", "Trance",
        "Future Bass", "Future House", "Tropical House", "Downtempo", "Drum & Bass", "Dubstep", "Jersey Club",
        "Vaporwave", "Moombahton" };

    // Styles with no Audius genre of their own.
    static const std::map<juce::String, Query> substyles {
        { "hip hop", { "Hip-Hop/Rap", {} } },        { "rap", { "Hip-Hop/Rap", {} } },
        { "r and b", { "R&B/Soul", {} } },           { "rnb", { "R&B/Soul", {} } },
        { "soul", { "R&B/Soul", {} } },              { "lofi", { "Lo-Fi", {} } },
        { "nu disco", { "Disco", "nu disco" } },     { "minimal", { "Techno", "minimal" } },
        { "minimal techno", { "Techno", "minimal" } }, { "melodic techno", { "Techno", "melodic" } },
        { "hypnotic techno", { "Techno", "hypnotic" } }, { "acid techno", { "Techno", "acid" } },
        { "dark techno", { "Techno", "dark" } },     { "afro house", { "House", "afro" } },
        { "tribal house", { "House", "tribal" } },   { "acid house", { "House", "acid" } },
        { "breakbeat", { "Electronic", "breakbeat" } }, { "breaks", { "Electronic", "breaks" } },
        { "tango electronico", { "Electronic", "tango" } },
        { "reggaeton", { "Latin", "reggaeton" } },   { "dembow", { "Latin", "dembow" } },
        { "cumbia", { "Latin", "cumbia" } },         { "cumbia villera", { "Latin", "cumbia" } },
        { "cumbia argentina", { "Latin", "cumbia" } }, { "cumbia colombiana", { "Latin", "cumbia" } },
        { "trap latino", { {}, "trap latino" } },    { "salsa", { "Latin", "salsa" } },
        { "bachata", { "Latin", "bachata" } },       { "vallenato", { "Latin", "vallenato" } },
        { "merengue", { "Latin", "merengue" } } };

    const auto n = styles::normalise (style);

    for (const auto& g : genres)
        if (styles::normalise (g) == n)
            return { g, {} };

    if (const auto it = substyles.find (n); it != substyles.end())
        return it->second;

    return { {}, n };
}

StreamingResults AudiusProvider::searchStyle (const StyleQuery& q)
{
    StreamingResults results;
    const auto query = q.style.isEmpty() ? Query {} : queryForStyle (q.style);

    juce::StringPairArray parameters;
    parameters.set ("query", query.text);
    parameters.set ("sort_method", "popular");
    if (query.genre.isNotEmpty())
        parameters.set ("genre", query.genre);
    if (q.bpmMax > 0.0)
    {
        parameters.set ("bpm_min", juce::String ((int) std::floor (q.bpmMin)));
        parameters.set ("bpm_max", juce::String ((int) std::ceil (q.bpmMax)));
    }
    parameters.set ("limit", juce::String (pageSize));
    parameters.set ("offset", juce::String (juce::jmax (0, q.page) * pageSize));

    const auto json = get ("/v1/tracks/search", parameters, results.error);
    results.tracks = parseTracks (json);
    results.hasMore = (int) results.tracks.size() >= pageSize;
    return results;
}

StreamingResults AudiusProvider::getTrending (const juce::String& genre)
{
    StreamingResults results;

    juce::StringPairArray parameters;
    parameters.set ("time", "week");
    parameters.set ("limit", "100");
    if (genre.isNotEmpty())
        parameters.set ("genre", genre);

    const auto json = get ("/v1/tracks/trending", parameters, results.error);
    results.tracks = parseTracks (json);
    return results;
}

juce::StringArray AudiusProvider::getStreamUrls (const StreamingTrack& track)
{
    // The signed URLs that came with the result (and its mirrors), then the API's own
    // stream endpoint, which redirects to a fresh one (the signed ones expire).
    auto urls = track.streamUrls;

    for (const auto& host : getHosts())
        urls.addIfNotAlreadyThere (host + "/v1/tracks/" + juce::URL::addEscapeChars (track.id, true)
                                   + "/stream?app_name=" + appName);

    return urls;
}

juce::var AudiusProvider::get (const juce::String& path, const juce::StringPairArray& parameters, juce::String& error)
{
    for (int attempt = 0; attempt < 2; ++attempt)
    {
        for (const auto& host : getHosts())
        {
            auto url = juce::URL (host + path).withParameter ("app_name", appName);
            for (const auto& key : parameters.getAllKeys())
                url = url.withParameter (key, parameters[key]);

            const auto json = fetchJson (url, error);
            if (json.isObject())
            {
                const juce::ScopedLock sl (lock);
                hosts.removeString (host);
                hosts.insert (0, host); // the working host is tried first next time
                error.clear();
                return json;
            }
        }

        // Every host failed: ask for a new list once.
        const juce::ScopedLock sl (lock);
        hosts.clear();
    }

    return {};
}

juce::StringArray AudiusProvider::getHosts()
{
    {
        const juce::ScopedLock sl (lock);
        if (! hosts.isEmpty())
            return hosts;
    }

    juce::String error;
    auto found = parseHosts (fetchJson (juce::URL (discoveryUrl), error));
    if (found.isEmpty())
        found.add (discoveryUrl);

    const juce::ScopedLock sl (lock);
    hosts = found;
    return hosts;
}

//== Parsing =====================================================================
juce::StringArray AudiusProvider::parseHosts (const juce::var& response)
{
    juce::StringArray result;

    if (const auto* list = response["data"].getArray())
        for (const auto& host : *list)
            if (const auto h = host.toString().trim().trimCharactersAtEnd ("/"); h.startsWith ("https://"))
                result.addIfNotAlreadyThere (h);

    return result;
}

std::vector<StreamingTrack> AudiusProvider::parseTracks (const juce::var& response)
{
    std::vector<StreamingTrack> tracks;
    const auto* list = response["data"].getArray();
    if (list == nullptr)
        return tracks;

    for (const auto& item : *list)
    {
        if (! item.isObject() || item["id"].toString().isEmpty())
            continue;

        StreamingTrack t;
        t.provider = "audius";
        t.id       = item["id"].toString();
        t.title    = item["title"].toString().trim();
        t.genre    = item["genre"].toString();
        t.duration = toDouble (item["duration"]);
        t.bpm      = toDouble (item["bpm"]);
        t.key      = MusicalKey::parse (item["musical_key"].toString());

        const auto& user = item["user"];
        t.artist = user["name"].toString().trim();
        if (t.artist.isEmpty())
            t.artist = user["handle"].toString();

        t.artworkUrl = item["artwork"]["150x150"].toString();

        if (const auto permalink = item["permalink"].toString(); permalink.startsWith ("/"))
            t.pageUrl = "https://audius.co" + permalink;

        const auto& stream = item["stream"];
        if (const auto url = stream["url"].toString(); url.startsWith ("https://"))
        {
            t.streamUrls.add (url);

            if (const auto* mirrors = stream["mirrors"].getArray())
                for (const auto& mirror : *mirrors)
                    if (const auto other = onHost (url, mirror.toString()); other.startsWith ("https://"))
                        t.streamUrls.addIfNotAlreadyThere (other);
        }

        t.playable = notFalse (item["is_streamable"])
                  && notFalse (item["access"]["stream"])
                  && notFalse (item["is_available"])
                  && ! (bool) item["is_delete"]
                  && ! (bool) item["is_stream_gated"];

        tracks.push_back (std::move (t));
    }

    return tracks;
}

} // namespace bati
