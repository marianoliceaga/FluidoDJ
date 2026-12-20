#include "genre/StyleCatalog.h"

#include <map>
#include <utility>

namespace bati::styles
{

namespace
{
    juce::String utf8 (const char* text) { return juce::String::fromUTF8 (text); }

    /** Drops the accents of the Latin letters that tags and style names use. Expects
        lowercase text. */
    juce::String stripAccents (const juce::String& text)
    {
        static const std::pair<const char*, juce::juce_wchar> table[] {
            { "\xc3\xa1\xc3\xa0\xc3\xa4\xc3\xa2\xc3\xa3\xc3\xa5", 'a' }, // á à ä â ã å
            { "\xc3\xa9\xc3\xa8\xc3\xab\xc3\xaa", 'e' },                 // é è ë ê
            { "\xc3\xad\xc3\xac\xc3\xaf\xc3\xae", 'i' },                 // í ì ï î
            { "\xc3\xb3\xc3\xb2\xc3\xb6\xc3\xb4\xc3\xb5", 'o' },         // ó ò ö ô õ
            { "\xc3\xba\xc3\xb9\xc3\xbc\xc3\xbb", 'u' },                 // ú ù ü û
            { "\xc3\xb1", 'n' },                                         // ñ
            { "\xc3\xa7", 'c' },                                         // ç
        };

        juce::String out;
        out.preallocateBytes (text.getNumBytesAsUTF8());

        for (auto c : text)
        {
            for (const auto& [accented, plain] : table)
                if (utf8 (accented).containsChar (c)) { c = plain; break; }

            out += c;
        }

        return out;
    }

    const std::map<juce::String, juce::String>& aliases()
    {
        static const std::map<juce::String, juce::String> map {
            { "dnb", "drum and bass" },
            { "d and b", "drum and bass" },
            { "drum n bass", "drum and bass" },
            { "drumandbass", "drum and bass" },
            { "hiphop", "hip hop" },
            { "techhouse", "tech house" },
            { "deephouse", "deep house" },
            { "nudisco", "nu disco" },
            { "nu-disco", "nu disco" },
            { "regueton", "reggaeton" },
            { "reguetton", "reggaeton" },
            { "regaeton", "reggaeton" },
            { "regggaeton", "reggaeton" },
            { "latin trap", "trap latino" },
            { "hipnotic techno", "hypnotic techno" },
            { "minimal tech", "minimal techno" },
            { "synthpop", "synth pop" },
        };
        return map;
    }

    /** Tempo ranges for styles the table has no range for, or does not list. */
    const std::map<juce::String, BpmRange>& baseTempoRanges()
    {
        static const std::map<juce::String, BpmRange> map {
            { "house", { 118, 130 } },
            { "deep house", { 115, 125 } },
            { "tech house", { 122, 130 } },
            { "techno", { 125, 150 } },
            { "minimal", { 120, 130 } },
            { "minimal techno", { 120, 132 } },
            { "melodic techno", { 118, 128 } },
            { "hypnotic techno", { 125, 140 } },
            { "acid techno", { 130, 150 } },
            { "progressive house", { 120, 128 } },
            { "tribal house", { 120, 130 } },
            { "acid house", { 118, 128 } },
            { "afro house", { 115, 125 } },
            { "trance", { 128, 142 } },
            { "drum and bass", { 160, 180 } },
            { "dubstep", { 135, 145 } },
            { "hip hop", { 80, 100 } },
            { "rap", { 80, 100 } },
            { "trap", { 130, 160 } },
            { "reggaeton", { 88, 100 } },
            { "nu disco", { 110, 124 } },
            { "disco", { 110, 130 } },
            { "pop", { 95, 130 } },
            { "cumbia", { 85, 110 } },
            { "cumbia villera", { 85, 105 } },
            { "cumbia argentina", { 85, 105 } },
            { "cumbia colombiana", { 80, 110 } },
            { "merengue", { 120, 160 } },
            { "funk", { 95, 125 } },
            { "vallenato", { 130, 165 } },
            { "salsa", { 150, 210 } },
        };
        return map;
    }

    /** The table's ranges over the base ones. */
    const std::map<juce::String, BpmRange>& tempoRanges()
    {
        static const auto map = []
        {
            auto ranges = baseTempoRanges();
            for (const auto& row : rows())
                if (row.bpm.isValid())
                    for (const auto* name : row.names)
                        ranges[normalise (utf8 (name))] = row.bpm;
            return ranges;
        }();
        return map;
    }

    using Pair = std::pair<juce::String, juce::String>;

    /** Neighbouring styles (symmetric): a base list, then the names of each row and the
        styles its note links to. */
    const std::vector<Pair>& neighbourPairs()
    {
        static const auto pairs = []
        {
            std::vector<Pair> list {
                { "house", "deep house" }, { "house", "tech house" }, { "house", "nu disco" },
                { "nu disco", "disco" }, { "techno", "tech house" }, { "techno", "minimal" },
                { "tech house", "minimal" }, { "trance", "techno" }, { "drum and bass", "jungle" },
                { "dubstep", "drum and bass" }, { "hip hop", "reggaeton" }, { "reggaeton", "dembow" },
                { "vallenato", "cumbia" }, { "cumbia", "salsa" }, { "pop", "nu disco" },
                { "techno", "melodic techno" }, { "techno", "minimal techno" }, { "minimal", "minimal techno" },
                { "techno", "hypnotic techno" }, { "techno", "acid techno" }, { "acid techno", "acid house" },
                { "house", "progressive house" }, { "house", "tribal house" }, { "house", "acid house" },
                { "house", "afro house" }, { "progressive house", "melodic techno" }, { "hip hop", "rap" },
                { "hip hop", "trap" }, { "trap", "trap latino" }, { "reggaeton", "trap latino" },
                { "cumbia", "cumbia villera" }, { "cumbia", "cumbia argentina" }, { "cumbia", "cumbia colombiana" },
                { "cumbia villera", "cumbia argentina" }, { "cumbia colombiana", "vallenato" },
                { "salsa", "merengue" }, { "funk", "disco" }, { "pop", "rock" },
            };

            for (const auto& row : rows())
            {
                juce::StringArray names;
                for (const auto* name : row.names)
                    names.add (normalise (utf8 (name)));

                for (int i = 0; i < names.size(); ++i)
                    for (int j = i + 1; j < names.size(); ++j)
                        list.emplace_back (names[i], names[j]);

                for (const auto* link : row.links)
                    for (const auto& name : names)
                        list.emplace_back (name, normalise (utf8 (link)));
            }

            return list;
        }();
        return pairs;
    }

    struct Index
    {
        std::vector<Group> groups;
        std::map<juce::String, juce::String> familyOf; // normalised style -> family
        std::map<juce::String, juce::String> tableFamily; // only the table's rows
    };

    const Index& index()
    {
        static const auto built = []
        {
            Index ix;
            const auto add = [&ix] (const juce::String& family, const juce::String& name)
            {
                const auto key = normalise (name);
                if (ix.familyOf.count (key) > 0)
                    return;

                ix.familyOf[key] = family;
                auto group = std::find_if (ix.groups.begin(), ix.groups.end(),
                                           [&] (const Group& g) { return g.family == family; });
                if (group == ix.groups.end())
                    group = ix.groups.insert (ix.groups.end(), Group { family, {} });
                group->styles.add (name);
            };

            for (const auto& row : rows())
                for (const auto* name : row.names)
                {
                    add (utf8 (row.family), utf8 (name));
                    ix.tableFamily.emplace (normalise (utf8 (name)), utf8 (row.family));
                }

            for (const auto* name : otherStyles())
                add (otherFamily, utf8 (name));

            return ix;
        }();
        return built;
    }

    /** Key words for genres the table does not spell out, checked in this order (the
        first one found wins). Single words match whole words; phrases match anywhere. */
    const std::vector<std::pair<const char*, std::vector<const char*>>>& keywordRules()
    {
        static const std::vector<std::pair<const char*, std::vector<const char*>>> rules {
            { "Tango Electr\xc3\xb3nico", { "electrotango", "neotango", "electro tango", "tango electronico",
                                            "electronic tango" } }, // before "electro" and "tango"
            { "Metal",           { "metal", "metalcore", "deathcore", "djent", "grindcore" } }, // before "punk", "rock"
            { "Punk, Emo y Post-punk", { "punk", "emo", "screamo", "post hardcore", "new wave", "goth" } }, // before "hardcore"
            { "Drum & Bass",    { "drum and bass", "jungle", "neurofunk", "liquid funk" } },
            { "UK Bass y Club",  { "dubstep", "garage", "grime", "bassline", "uk funky" } },
            { "Hard Dance",      { "hardstyle", "hardcore", "gabber", "hard house", "jumpstyle" } },
            { "Trance",          { "trance", "psytrance", "psy", "goa" } },
            { "Cumbia y Cuarteto", { "cumbia", "cuarteto", "chicha" } },
            { "Latino y urbano", { "reggaeton", "perreo", "dembow", "guaracha", "rkt", "trap latino",
                                   "baile funk", "funk carioca", "urbano", "latin", "latino" } },
            { "Tropical y Caribe", { "salsa", "bachata", "merengue", "son cubano", "mambo", "bolero", "timba",
                                     "vallenato", "champeta", "tropical" } },
            { "Regional mexicano", { "ranchera", "norteno", "banda", "corridos", "corrido", "sierreno", "mariachi",
                                     "regional mexicano", "grupero" } },
            { "Folklore y Tango", { "tango", "milonga", "chamame", "chacarera", "zamba", "folklore", "trova" } },
            { "Brasil",          { "samba", "bossa nova", "mpb", "pagode", "forro", "sertanejo", "axe", "brazilian" } },
            { "Synth y Dark Wave", { "synthwave", "darkwave", "coldwave", "ebm", "vaporwave", "retrowave", "outrun",
                                     "darksynth", "witch house" } },
            { "Techno",          { "dark techno", "industrial" } }, // before "minimal"
            { "Minimal",         { "minimal", "microhouse" } },
            { "Techno",          { "techno" } },
            { "House",           { "house" } },
            { "Disco y afines",  { "disco", "italo", "indie dance", "boogie" } },
            { "Breakbeats",      { "breakbeat", "breakbeats", "breaks", "big beat" } },
            { "Electro",         { "electro", "electroclash", "nu rave" } },
            { "EDM y Crossover", { "edm", "big room", "future bass", "eurodance", "moombahton", "phonk" } },
            { "Ambient y Downtempo", { "ambient", "downtempo", "chillout", "chill out", "trip hop", "lounge",
                                       "new age", "lo fi beats" } },
            { "IDM y Experimental", { "idm", "glitch", "experimental", "noise", "avant garde", "chiptune" } },
            { "Reggae y Ska",    { "reggae", "ska", "dub", "rocksteady", "ragga" } },
            { "Afro y global",   { "afrobeats", "afrobeat", "afro", "amapiano", "dancehall", "kizomba",
                                   "zouk", "soca", "kuduro", "highlife", "world" } },
            { "Hip-hop y R&B",   { "hip hop", "rap", "trap", "drill", "r and b", "rnb" } },
            { "Soul y Funk",     { "soul", "funk", "gospel", "motown" } },
            { "Jazz y Blues",    { "jazz", "blues", "swing", "bebop" } },
            { "Folk y Country",  { "folk", "country", "bluegrass", "americana", "singer songwriter" } },
            { "Rock",            { "rock", "grunge", "shoegaze", "britpop", "alternative", "indie" } },
            { "Pop",             { "pop", "synth pop", "electropop", "dance pop", "k pop", "j pop" } },
            { "EDM y Crossover", { "dance" } }, // the broadest word, last
        };
        return rules;
    }

    /** "Electronic; Deep House", "Hip-Hop/Rap", "Rock, Pop": every part counts. A slash
        can be part of a name too ("Hip-Hop/Rap" is one genre), so the whole text is the
        first part. */
    juce::StringArray genreParts (const juce::String& genre)
    {
        juce::StringArray parts;
        parts.add (genre);
        parts.addTokens (genre, ",;/|", {});
        parts.trim();
        parts.removeEmptyStrings();
        parts.removeDuplicates (true);
        return parts;
    }

    bool mentions (const juce::String& text, const juce::String& word)
    {
        if (word.containsChar (' '))
            return (" " + text + " ").contains (" " + word + " ");

        return juce::StringArray::fromTokens (text, " ", {}).contains (word);
    }
}

juce::String normalise (const juce::String& style)
{
    auto base = stripAccents (style.toLowerCase())
                    .replace ("&", " and ")
                    .replaceCharacters ("-_/\t", "    ")
                    .trim();

    while (base.contains ("  "))
        base = base.replace ("  ", " ");

    const auto& map = aliases();
    if (const auto it = map.find (base); it != map.end())
        return it->second;
    if (const auto it = map.find (base.removeCharacters (" ")); it != map.end())
        return it->second;
    return base;
}

juce::StringArray parseList (const juce::String& text)
{
    juce::StringArray out;
    for (const auto& part : juce::StringArray::fromTokens (text, ",", {}))
    {
        const auto style = normalise (part);
        if (style.isNotEmpty())
            out.addIfNotAlreadyThere (style);
    }
    return out;
}

const std::vector<Group>& suggestions() { return index().groups; }

juce::StringArray families()
{
    juce::StringArray out;
    for (const auto& group : suggestions())
        out.add (group.family);
    return out;
}

juce::String familyOf (const juce::String& style)
{
    const auto& map = index().familyOf;
    const auto it = map.find (normalise (style));
    return it != map.end() ? it->second : juce::String();
}

BpmRange tempoRange (const juce::String& style)
{
    const auto& map = tempoRanges();
    const auto it = map.find (normalise (style));
    return it != map.end() ? it->second : BpmRange {};
}

juce::StringArray neighbours (const juce::String& style)
{
    const auto s = normalise (style);
    juce::StringArray out;
    for (const auto& [a, b] : neighbourPairs())
    {
        const auto& other = a == s ? b : (b == s ? a : juce::String());
        if (other.isNotEmpty() && other != s)
            out.addIfNotAlreadyThere (other);
    }
    return out;
}

OctaveFix correctOctave (double bpm, const juce::StringArray& styles)
{
    std::vector<BpmRange> known;
    for (const auto& style : styles)
        if (const auto range = tempoRange (style); range.isValid())
            known.push_back (range);

    return correctOctave (bpm, known);
}

OctaveFix correctOctave (double bpm, const std::vector<BpmRange>& known)
{
    const auto fits = [&] (double value)
    {
        return std::any_of (known.begin(), known.end(), [value] (const BpmRange& r) { return r.contains (value); });
    };

    if (known.empty() || bpm <= 0.0 || fits (bpm))
        return { bpm, false };

    for (const auto candidate : { bpm * 2.0, bpm / 2.0 })
        if (fits (candidate))
            return { candidate, true };

    return { bpm, false };
}

std::vector<BpmRange> tempoRanges (const juce::String& genre)
{
    std::vector<BpmRange> out;
    for (const auto& part : genreParts (genre))
        if (const auto range = tempoRange (part); range.isValid()
             && std::find (out.begin(), out.end(), range) == out.end())
            out.push_back (range);
    return out;
}

juce::String genreFamily (const juce::String& genre)
{
    const auto parts = genreParts (genre);
    const auto& table = index().tableFamily;

    for (const auto& part : parts)
        if (const auto it = table.find (normalise (part)); it != table.end())
            return it->second;

    for (const auto& part : parts)
    {
        const auto text = normalise (part);
        for (const auto& [family, words] : keywordRules())
            for (const auto* word : words)
                if (mentions (text, word))
                    return utf8 (family);
    }

    // Too broad to place: the genre of most of a DJ's collection.
    static const juce::StringArray vague { "electronic", "electronica", "electronic music", "edm and electronic",
                                           "various", "various artists", "other", "others", "unknown", "music",
                                           "misc", "miscellaneous", "none", "genre", "general", "soundtrack" };
    bool placed = false;
    for (const auto& part : parts)
        placed = placed || ! vague.contains (normalise (part));

    return placed ? juce::String (otherFamily) : juce::String();
}

} // namespace bati::styles
