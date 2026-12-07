#include "streaming/BeatportProvider.h"

#include "streaming/SecretStore.h"
#include "streaming/StreamingHttp.h"

namespace bati
{

namespace
{
    using streaming::toDouble;

    struct Genre
    {
        const char* name;
        int id;
    };

    // Beatport's chart genres and their ids, as in beatport.com/genre/<slug>/<id>.
    // Unverified against the partner API.
    constexpr Genre genres[] = {
        { "Afro House", 89 },
        { "Breaks / Breakbeat / UK Bass", 9 },
        { "Dance / Pop", 39 },
        { "Deep House", 12 },
        { "Drum & Bass", 1 },
        { "Dubstep", 18 },
        { "Electronica", 3 },
        { "Hard Techno", 2 },
        { "House", 5 },
        { "Indie Dance", 37 },
        { "Melodic House & Techno", 90 },
        { "Minimal / Deep Tech", 14 },
        { "Organic House", 93 },
        { "Progressive House", 15 },
        { "Tech House", 11 },
        { "Techno (Peak Time / Driving)", 6 },
        { "Techno (Raw / Deep / Hypnotic)", 92 },
        { "Trance (Main Floor)", 7 },
    };

    juce::String joinNames (const juce::var& list)
    {
        juce::StringArray names;
        if (auto* a = list.getArray())
            for (const auto& v : *a)
                if (const auto n = v["name"].toString().trim(); n.isNotEmpty())
                    names.add (n);
        return names.joinIntoString (", ");
    }
}

BeatportProvider::BeatportProvider (Config c)
    : config (std::move (c))
{
    if (config.tokenFile != juce::File())
        token = oauth::Token::fromJson (secrets::load (config.tokenFile));

    // Signed in from an earlier session; the plan is confirmed by refreshAccount().
    account.signedIn = token.refreshToken.isNotEmpty() || token.isValid();
}

juce::StringArray BeatportProvider::getTrendingGenres() const
{
    juce::StringArray names { "" };
    for (const auto& g : genres)
        names.add (g.name);
    return names;
}

int BeatportProvider::genreId (const juce::String& name)
{
    for (const auto& g : genres)
        if (name == g.name)
            return g.id;
    return 0;
}

juce::String BeatportProvider::getLicenceNotice() const
{
    return "Music from Beatport, for Beatport Streaming subscribers. (C) each label and artist.";
}

juce::URL BeatportProvider::getTermsUrl() const   { return juce::URL ("https://www.beatport.com/terms-and-conditions"); }
juce::URL BeatportProvider::getPrivacyUrl() const { return juce::URL ("https://www.beatport.com/privacy-policy"); }

//== Account =====================================================================
oauth::Client BeatportProvider::makeClient() const
{
    oauth::Client c;
    c.authoriseEndpoint = config.apiBase + "/auth/o/authorize/";
    c.tokenEndpoint     = config.apiBase + "/auth/o/token/";
    c.clientId          = config.clientId;
    c.redirectPort      = config.redirectPort;
    return c;
}

StreamingProvider::Account BeatportProvider::getAccount() const
{
    const juce::ScopedLock sl (lock);
    return account;
}

StreamingProvider::Account BeatportProvider::accountForPlan (const juce::String& user, const juce::String& planName)
{
    Account a;
    a.signedIn = true;
    a.user = user;
    a.plan = planName;

    const auto plan = planName.toLowerCase();
    const auto professional = plan.contains ("professional");
    a.canStream = professional || plan.contains ("advanced");
    a.offlineLimit = professional ? 1000 : 0;
    return a;
}

bool BeatportProvider::signIn (juce::String& error)
{
    if (config.clientId.isEmpty())
    {
        error = "Beatport is not set up in this build";
        return false;
    }

    cancelled = false;
    auto newToken = oauth::signIn (makeClient(), error, 180000, &cancelled);
    if (! newToken.isValid())
        return false;

    {
        const juce::ScopedLock sl (lock);
        token = newToken;
        account = {};
        account.signedIn = true;
    }

    if (config.tokenFile != juce::File())
        secrets::save (config.tokenFile, newToken.toJson());

    return refreshAccount (error);
}

void BeatportProvider::signOut()
{
    const juce::ScopedLock sl (lock);
    token = {};
    account = {};
    if (config.tokenFile != juce::File())
        config.tokenFile.deleteFile();
}

juce::String BeatportProvider::accessToken (juce::String& error)
{
    oauth::Token current;
    {
        const juce::ScopedLock sl (lock);
        current = token;
    }

    if (! current.needsRefresh (juce::Time::currentTimeMillis()))
        return current.accessToken;

    if (current.refreshToken.isEmpty())
    {
        error = "Sign in to Beatport";
        return {};
    }

    auto renewed = oauth::refresh (makeClient(), current.refreshToken, error);
    if (! renewed.isValid())
        return {};

    {
        const juce::ScopedLock sl (lock);
        token = renewed;
    }

    if (config.tokenFile != juce::File())
        secrets::save (config.tokenFile, renewed.toJson());

    return renewed.accessToken;
}

bool BeatportProvider::refreshAccount (juce::String& error)
{
    // Unverified: the account and subscription fields of /my/account/.
    const auto json = get ("/my/account/", {}, error);
    if (! json.isObject())
        return false;

    const auto& sub = json["subscription"];
    const auto planName = sub.isObject() ? sub["name"].toString() : sub.toString();
    const auto a = accountForPlan (json["username"].toString(), planName);

    const juce::ScopedLock sl (lock);
    account = a;
    return true;
}

//== Requests ====================================================================
juce::var BeatportProvider::get (const juce::String& path, const juce::StringPairArray& parameters, juce::String& error)
{
    const auto bearer = accessToken (error);
    if (bearer.isEmpty())
        return {};

    auto url = juce::URL (config.apiBase + path);
    for (const auto& key : parameters.getAllKeys())
        url = url.withParameter (key, parameters[key]);

    int status = 0;
    auto stream = url.createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                                             .withConnectionTimeoutMs (10000)
                                             .withStatusCode (&status)
                                             .withExtraHeaders ("Accept: application/json\r\nUser-Agent: FluidoDJ\r\n"
                                                                "Authorization: Bearer " + bearer));
    if (stream == nullptr)
    {
        error = "No connection";
        return {};
    }

    if (status == 401 || status == 403)
    {
        error = "Sign in to Beatport";
        return {};
    }

    if (status != 200)
    {
        error = "HTTP " + juce::String (status);
        return {};
    }

    const auto json = juce::JSON::parse (stream->readEntireStreamAsString());
    if (! json.isObject() && ! json.isArray())
    {
        error = "Invalid response";
        return {};
    }

    error.clear();
    return json;
}

StreamingResults BeatportProvider::search (const juce::String& query, int page)
{
    StreamingResults results;
    juce::StringPairArray parameters;
    parameters.set ("q", query);
    parameters.set ("type", "tracks");
    parameters.set ("page", juce::String (juce::jmax (0, page) + 1));
    parameters.set ("per_page", juce::String (pageSize));

    results.tracks = parseTracks (get ("/catalog/search/", parameters, results.error)); // unverified
    results.hasMore = (int) results.tracks.size() >= pageSize;
    return results;
}

StreamingResults BeatportProvider::getTrending (const juce::String& genre)
{
    StreamingResults results;
    const auto id = genreId (genre);
    // Unverified: the Top 100 chart, of one genre or of the whole store.
    const auto path = id > 0 ? "/catalog/genres/" + juce::String (id) + "/top/100/" : juce::String ("/catalog/tracks/top/100/");
    results.tracks = parseTracks (get (path, {}, results.error));
    return results;
}

juce::StringArray BeatportProvider::getStreamUrls (const StreamingTrack&)
{
    // The full-track stream comes with the partner agreement (its endpoint and protection
    // are in Beatport's partner documentation).
    return {};
}

std::vector<StreamingTrack> BeatportProvider::parseTracks (const juce::var& response)
{
    const juce::var* list = &response;
    if (response.isObject())
        list = response["results"].isArray() ? &response["results"] : &response["tracks"];

    std::vector<StreamingTrack> tracks;
    auto* array = list->getArray();
    if (array == nullptr)
        return tracks;

    for (const auto& v : *array)
    {
        const auto id = v["id"].toString();
        if (id.isEmpty() || v["name"].toString().trim().isEmpty())
            continue;

        StreamingTrack t;
        t.provider = "beatport";
        t.id = id;
        t.artist = joinNames (v["artists"]);
        t.title = v["name"].toString().trim();

        if (const auto mix = v["mix_name"].toString().trim(); mix.isNotEmpty())
            t.title << " (" << mix << ")";

        t.genre = v["genre"]["name"].toString();
        t.bpm = toDouble (v["bpm"]);
        t.duration = toDouble (v["length_ms"]) / 1000.0;
        t.key = MusicalKey::parse (v["key"]["name"].toString());
        t.artworkUrl = v["release"]["image"]["uri"].toString();

        if (const auto slug = v["slug"].toString(); slug.isNotEmpty())
            t.pageUrl = "https://www.beatport.com/track/" + slug + "/" + id;

        t.playable = false; // until the partner stream is in (see getStreamUrls)
        tracks.push_back (std::move (t));
    }

    return tracks;
}

} // namespace bati
