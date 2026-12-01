#include "genre/Discogs.h"

#include "genre/StyleCatalog.h"

#include <map>
#include <mutex>

// Given by the build (CMake: -DFLUIDODJ_DISCOGS_KEY=... -DFLUIDODJ_DISCOGS_SECRET=...).
// They are never committed: the release workflow takes them from GitHub secrets.
#ifndef FLUIDODJ_DISCOGS_KEY
 #define FLUIDODJ_DISCOGS_KEY ""
#endif
#ifndef FLUIDODJ_DISCOGS_SECRET
 #define FLUIDODJ_DISCOGS_SECRET ""
#endif

namespace bati::discogs
{

namespace
{
    /** Lowercase letters and digits only, accents dropped, single spaces. */
    juce::String simplify (const juce::String& text)
    {
        auto s = styles::normalise (text);
        juce::String out;
        for (auto c : s)
            out += juce::CharacterFunctions::isLetterOrDigit (c) ? c : juce::juce_wchar (' ');
        out = out.trim();
        while (out.contains ("  "))
            out = out.replace ("  ", " ");
        if (out.startsWith ("the "))
            out = out.substring (4);
        return out;
    }

    /** The first artist of "A feat. B", "A & B", "A, B", "A x B", "A vs B". */
    juce::String mainArtist (const juce::String& artist)
    {
        auto s = artist.toLowerCase();
        for (const auto* separator : { " feat", " ft.", " ft ", " featuring ", " & ", ",", " x ", " vs", " and " })
            if (const auto at = s.indexOf (separator); at > 0)
                s = s.substring (0, at);
        return simplify (s);
    }

    juce::String userAgent()
    {
       #ifdef JUCE_APPLICATION_VERSION_STRING
        return "FluidoDJ/" + juce::String (JUCE_APPLICATION_VERSION_STRING);
       #else
        return "FluidoDJ/dev";
       #endif
    }
}

bool isAvailable()
{
    return juce::String (FLUIDODJ_DISCOGS_KEY).isNotEmpty() && juce::String (FLUIDODJ_DISCOGS_SECRET).isNotEmpty();
}

juce::URL searchUrl (const juce::String& artist, const juce::String& title)
{
    return juce::URL ("https://api.discogs.com/database/search")
        .withParameter ("type", "release")
        .withParameter ("artist", artist)
        .withParameter ("track", title)
        .withParameter ("per_page", "15");
}

bool sameArtist (const juce::String& resultTitle, const juce::String& artist)
{
    // "Artist (2) - Release": the number tells apart artists with the same name; an
    // asterisk marks a name variation.
    auto theirs = resultTitle.upToFirstOccurrenceOf (" - ", false, false).removeCharacters ("*");
    while (theirs.trimEnd().endsWithChar (')') && theirs.containsChar ('('))
        theirs = theirs.upToLastOccurrenceOf ("(", false, false);

    const auto a = mainArtist (theirs);
    const auto b = mainArtist (artist);
    if (a.length() < 2 || b.length() < 2)
        return false;

    return a == b || (" " + a + " ").contains (" " + b + " ") || (" " + b + " ").contains (" " + a + " ");
}

GenreMatch pickGenre (const juce::var& response, const juce::String& artist)
{
    GenreMatch match;
    const auto* results = response.getProperty ("results", {}).getArray();
    if (results == nullptr)
        return match;

    // Votes per label: each matching release votes once for each of its styles or,
    // when it lists none, for each of its genres. The first release with a label
    // gives the page to link to.
    std::map<juce::String, int> votes;
    std::map<juce::String, int> firstSeen;
    std::map<juce::String, juce::String> page;

    for (const auto& result : *results)
    {
        if (! sameArtist (result.getProperty ("title", {}).toString(), artist))
            continue;

        ++match.releases;
        const auto* list = result.getProperty ("style", {}).getArray();
        if (list == nullptr || list->isEmpty())
            list = result.getProperty ("genre", {}).getArray();
        if (list == nullptr)
            continue;

        for (const auto& value : *list)
        {
            const auto label = value.toString().trim();
            if (label.isEmpty())
                continue;

            ++votes[label];
            if (firstSeen.count (label) == 0)
            {
                const auto order = (int) firstSeen.size();
                firstSeen[label] = order;
                const auto uri = result.getProperty ("uri", {}).toString();
                page[label] = uri.startsWith ("http") ? uri : "https://www.discogs.com" + uri;
            }
        }
    }

    // Most votes wins; ties go to the label listed first (Discogs lists a release's
    // main style first). Labels that fit no family ("Electronic") only win alone.
    int bestVotes = 0;
    for (const auto& [label, count] : votes)
    {
        const auto family = styles::genreFamily (label);
        const auto better = [&]
        {
            if (match.genre.isEmpty())                        return true;
            if (family.isNotEmpty() != match.family.isNotEmpty()) return family.isNotEmpty();
            if (count != bestVotes)                           return count > bestVotes;
            return firstSeen[label] < firstSeen[match.genre];
        }();

        if (better)
        {
            match.genre = label;
            match.family = family;
            bestVotes = count;
        }
    }

    if (match.genre.isNotEmpty())
    {
        match.confidence = (double) bestVotes / juce::jmax (1, match.releases);
        match.pageUrl = page[match.genre];
    }

    return match;
}

GenreMatch lookup (const juce::String& artist, const juce::String& title, juce::String& error)
{
    if (! isAvailable())
    {
        error = "No Discogs key in this build";
        return {};
    }

    if (artist.trim().isEmpty() || title.trim().isEmpty())
    {
        error = "No artist or title";
        return {};
    }

    // Discogs allows 60 authenticated searches a minute: one a second at most, and a
    // minute's pause after being told to slow down.
    static std::mutex mutex;
    static juce::uint32 nextAllowed = 0;
    {
        std::unique_lock lock (mutex);
        const auto now = juce::Time::getMillisecondCounter();
        if (nextAllowed > now)
            juce::Thread::sleep ((int) (nextAllowed - now));
        nextAllowed = juce::Time::getMillisecondCounter() + 1050;
    }

    const auto headers = "Accept: application/json\r\n"
                         "User-Agent: " + userAgent() + "\r\n"
                         "Authorization: Discogs key=" + juce::String (FLUIDODJ_DISCOGS_KEY)
                         + ", secret=" + juce::String (FLUIDODJ_DISCOGS_SECRET);

    int status = 0;
    auto stream = searchUrl (artist, title).createInputStream (
        juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
            .withConnectionTimeoutMs (8000)
            .withStatusCode (&status)
            .withExtraHeaders (headers));

    if (stream == nullptr)
    {
        error = "No connection";
        return {};
    }

    if (status == 429)
    {
        const std::lock_guard lock (mutex);
        nextAllowed = juce::Time::getMillisecondCounter() + 60000;
    }

    if (status != 200)
    {
        error = "HTTP " + juce::String (status);
        return {};
    }

    juce::var json;
    if (juce::JSON::parse (stream->readEntireStreamAsString(), json).failed() || ! json.isObject())
    {
        error = "Invalid response";
        return {};
    }

    error.clear();
    return pickGenre (json, artist);
}

} // namespace bati::discogs
