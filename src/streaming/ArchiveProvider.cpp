#include "streaming/ArchiveProvider.h"

#include "streaming/StreamingHttp.h"

#include <future>
#include <map>

namespace bati
{

namespace
{
    constexpr int timeoutMs = 15000;

    // Licences that allow commercial use and adaptation (never NC or ND).
    constexpr const char* licenceFilter =
        "licenseurl:(*creativecommons.org\\/licenses\\/by\\/* OR *creativecommons.org\\/licenses\\/by-sa\\/*"
        " OR *creativecommons.org\\/publicdomain\\/*)";

    /** A field that may be a string or a list of strings. */
    juce::StringArray toStrings (const juce::var& v)
    {
        juce::StringArray result;

        if (const auto* list = v.getArray())
        {
            for (const auto& item : *list)
                result.add (item.toString().trim());
        }
        else if (v.isString())
        {
            result.addTokens (v.toString(), ";", {});
            result.trim();
        }

        result.removeEmptyStrings();
        return result;
    }

    juce::String firstString (const juce::var& v)
    {
        const auto all = toStrings (v);
        return all.isEmpty() ? juce::String() : all[0];
    }

    /** "dir/01 My track.mp3" -> "dir/01%20My%20track.mp3". */
    juce::String escapePath (const juce::String& path)
    {
        juce::StringArray segments;
        segments.addTokens (path, "/", {});

        for (auto& s : segments)
            s = juce::URL::addEscapeChars (s, true);

        return segments.joinIntoString ("/");
    }

    /** How good a file is as the source for a deck: 0 = not audio we can use. */
    int formatRank (const juce::String& format, juce::String& extension)
    {
        const auto f = format.toLowerCase();

        if (f.contains ("mp3"))
        {
            extension = "mp3";
            return f.contains ("64kbps") ? 1 : (f.contains ("128kbps") ? 3 : 6);
        }

        // Ogg Vorbis is left out: the decks do not read it.
        if (f.contains ("flac")) { extension = "flac"; return 5; }
        if (f == "wave")         { extension = "wav";  return 2; }
        return 0;
    }

    juce::String titleFromFileName (const juce::String& name)
    {
        return name.fromLastOccurrenceOf ("/", false, false)
                   .upToLastOccurrenceOf (".", false, false)
                   .replaceCharacter ('_', ' ')
                   .trim();
    }
}

juce::StringArray ArchiveProvider::getTrendingGenres() const
{
    // "" = all genres. The names are searched as subjects of the releases.
    return { "", "Techno", "House", "Minimal", "Electro", "Trance", "Drum and Bass", "Dubstep", "Breakbeat", "IDM",
             "Electronic", "Downtempo", "Ambient", "Dub", "Hip-Hop", "Funk", "Disco", "Reggae", "Jazz", "Experimental" };
}

juce::String ArchiveProvider::getLicenceNotice() const
{
    return "Music from the Internet Archive under Creative Commons licences that allow commercial use and remixing. "
           "(C) each artist; each track shows its licence.";
}

juce::URL ArchiveProvider::getTermsUrl() const   { return juce::URL ("https://archive.org/about/terms"); }
juce::URL ArchiveProvider::getPrivacyUrl() const { return juce::URL ("https://archive.org/about/terms"); }

//== Requests ====================================================================
juce::String ArchiveProvider::buildQuery (const juce::String& userQuery, const juce::String& genre)
{
    juce::String query;

    if (userQuery.isNotEmpty())
    {
        // Plain words only: the query language's operators are removed.
        juce::StringArray words;
        words.addTokens (userQuery.removeCharacters ("+-&|!(){}[]^\"~*?:\\/"), true);
        words.removeEmptyStrings();

        if (words.isEmpty())
            return {};

        query << "(" << words.joinIntoString (" AND ") << ") AND mediatype:audio"
              << " AND (collection:netlabels OR collection:opensource_audio)";
    }
    else
    {
        // The charts: netlabel releases only (the other collections mix in talks and podcasts).
        query << "mediatype:audio AND collection:netlabels";

        // "All genres" means any of the listed ones: the collection also holds spoken
        // word and sound art.
        juce::StringArray subjects;
        if (genre.isNotEmpty())
            subjects.add (genre);
        else
            subjects = ArchiveProvider().getTrendingGenres();

        subjects.removeEmptyStrings();
        for (auto& s : subjects)
            s = "\"" + s.removeCharacters ("\"\\") + "\"";

        query << " AND subject:(" << subjects.joinIntoString (" OR ") << ")";
    }

    return query + " AND " + licenceFilter;
}

StreamingResults ArchiveProvider::search (const juce::String& query, int page)
{
    return run (buildQuery (query, {}), "downloads desc", page);
}

StreamingResults ArchiveProvider::getTrending (const juce::String& genre)
{
    auto results = run (buildQuery ({}, genre), "week desc", 0);
    results.hasMore = false;
    return results;
}

StreamingResults ArchiveProvider::run (const juce::String& query, const juce::String& sort, int page)
{
    StreamingResults results;
    if (query.isEmpty())
        return results;

    auto url = juce::URL ("https://archive.org/advancedsearch.php")
                   .withParameter ("q", query)
                   .withParameter ("sort[]", sort)
                   .withParameter ("rows", juce::String (itemsPerPage))
                   .withParameter ("page", juce::String (juce::jmax (0, page) + 1))
                   .withParameter ("output", "json");

    for (const auto* field : { "identifier", "title", "creator", "licenseurl", "subject" })
        url = url.withParameter ("fl[]", field);

    int numFound = 0;
    const auto items = parseSearch (streaming::fetchJson (url, results.error, timeoutMs), &numFound);
    if (results.error.isNotEmpty())
        return results;

    // Each item's file list, read in parallel.
    std::vector<std::future<std::vector<StreamingTrack>>> pending;
    for (const auto& item : items)
        pending.push_back (std::async (std::launch::async, [item]
        {
            juce::String error;
            const auto metadata = streaming::fetchJson (juce::URL ("https://archive.org/metadata/" + juce::URL::addEscapeChars (item.id, true)),
                                                        error, timeoutMs);
            return parseItem (metadata, item);
        }));

    for (auto& p : pending)
    {
        auto tracks = p.get();
        results.tracks.insert (results.tracks.end(), std::make_move_iterator (tracks.begin()), std::make_move_iterator (tracks.end()));
    }

    results.hasMore = numFound > (juce::jmax (0, page) + 1) * itemsPerPage;
    return results;
}

//== Parsing =====================================================================
juce::String ArchiveProvider::licenceName (const juce::String& licenceUrl)
{
    const auto url = licenceUrl.toLowerCase();
    const auto version = [&] (const juce::String& after)
    {
        const auto v = url.fromFirstOccurrenceOf (after, false, false).upToFirstOccurrenceOf ("/", false, false);
        return v.containsOnly ("0123456789.") && v.isNotEmpty() ? " " + v : juce::String();
    };

    if (url.contains ("creativecommons.org/licenses/by/"))    return "CC BY" + version ("/licenses/by/");
    if (url.contains ("creativecommons.org/licenses/by-sa/")) return "CC BY-SA" + version ("/licenses/by-sa/");
    if (url.contains ("creativecommons.org/publicdomain/zero/")) return "CC0" + version ("/publicdomain/zero/");
    if (url.contains ("creativecommons.org/publicdomain/mark/")) return "Public domain";
    return {};
}

double ArchiveProvider::parseLength (const juce::String& text)
{
    if (! text.containsChar (':'))
        return juce::jmax (0.0, text.getDoubleValue());

    juce::StringArray parts;
    parts.addTokens (text, ":", {});

    double seconds = 0.0;
    for (const auto& p : parts)
        seconds = seconds * 60.0 + p.getDoubleValue();

    return juce::jmax (0.0, seconds);
}

std::vector<ArchiveProvider::Item> ArchiveProvider::parseSearch (const juce::var& response, int* numFound)
{
    std::vector<Item> items;
    const auto& body = response["response"];

    if (numFound != nullptr)
        *numFound = (int) streaming::toDouble (body["numFound"]);

    const auto* docs = body["docs"].getArray();
    if (docs == nullptr)
        return items;

    for (const auto& doc : *docs)
    {
        Item item;
        item.id      = doc["identifier"].toString();
        item.title   = firstString (doc["title"]);
        item.creator = firstString (doc["creator"]);
        item.licence = licenceName (firstString (doc["licenseurl"]));

        auto subjects = toStrings (doc["subject"]);
        subjects.removeRange (2, subjects.size());
        item.genre = subjects.joinIntoString (", ");

        if (item.id.isNotEmpty() && item.licence.isNotEmpty())
            items.push_back (std::move (item));
    }

    return items;
}

std::vector<StreamingTrack> ArchiveProvider::parseItem (const juce::var& metadata, const Item& item)
{
    std::vector<StreamingTrack> tracks;
    const auto* files = metadata["files"].getArray();

    // The licence is checked again on the item itself.
    const auto licence = licenceName (firstString (metadata["metadata"]["licenseurl"]));
    if (files == nullptr || licence.isEmpty() || (bool) metadata["is_dark"])
        return tracks;

    // One track per original file; its best playable version may be a derivative.
    struct Candidate { juce::var file; juce::String extension; int rank = 0; };
    std::map<juce::String, juce::var> byName;
    std::map<juce::String, Candidate> best;
    juce::StringArray order;

    for (const auto& file : *files)
        byName[file["name"].toString()] = file;

    for (const auto& file : *files)
    {
        juce::String extension;
        const auto rank = formatRank (file["format"].toString(), extension);
        if (rank == 0)
            continue;

        const auto name = file["name"].toString();
        const auto original = file["original"].toString();
        const auto key = file["source"].toString() == "derivative" && byName.count (original) > 0 ? original : name;

        order.addIfNotAlreadyThere (key);

        if (auto& current = best[key]; rank > current.rank)
            current = { file, extension, rank };
    }

    for (const auto& key : order)
    {
        if ((int) tracks.size() >= maxTracksPerItem)
            break; // huge archives of recordings would bury every other release

        const auto& chosen = best[key];
        const auto& original = byName[key];
        const auto name = chosen.file["name"].toString();

        auto length = parseLength (chosen.file["length"].toString());
        if (length <= 0.0)
            length = parseLength (original["length"].toString());

        if (length > 0.0 && length < minTrackSeconds)
            continue; // jingles, intros and samples

        StreamingTrack t;
        t.provider = "archive";
        t.id       = item.id + "/" + name;
        t.title    = original["title"].toString().trim();
        t.artist   = original["creator"].toString().trim();
        t.genre    = item.genre;
        t.duration = length;
        t.licence  = licence;
        t.fileExtension = chosen.extension;

        if (t.title.isEmpty())  t.title = titleFromFileName (key);
        if (t.artist.isEmpty()) t.artist = original["artist"].toString().trim();
        if (t.artist.isEmpty()) t.artist = item.creator;

        const auto path = juce::URL::addEscapeChars (item.id, true) + "/" + escapePath (name);
        t.pageUrl = "https://archive.org/details/" + path;
        t.streamUrls.add ("https://archive.org/download/" + path);

        tracks.push_back (std::move (t));
    }

    return tracks;
}

} // namespace bati
