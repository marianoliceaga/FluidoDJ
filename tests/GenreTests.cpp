#include <juce_core/juce_core.h>

#include <random>

#include "genre/ClapGenre.h"
#include "genre/ClapText.h"
#include "genre/GenreMemory.h"
#include "library/Database.h"
#include "genre/Discogs.h"
#include "genre/GenreFeatures.h"
#include "genre/GenreModel.h"
#include "SyntheticMusic.h"
#include "genre/StyleCatalog.h"

namespace bati
{

/** The style catalog, ported with AlbumWall-DJ's tests (style-catalog.test.ts,
    music.test.ts and sources-support.test.ts), plus genreFamily(). */
class StyleCatalogTests final : public juce::UnitTest
{
public:
    StyleCatalogTests() : juce::UnitTest ("Style catalog", "FluidoDJ") {}

    void runTest() override
    {
        using namespace styles;

        const auto u = [] (const char* text) { return juce::String::fromUTF8 (text); };
        const auto fix = [] (double bpm, juce::StringArray list) { return correctOctave (bpm, list); };
        const auto same = [] (OctaveFix f, double bpm, bool adjusted) { return std::abs (f.bpm - bpm) < 1e-9 && f.adjusted == adjusted; };

        beginTest ("families in table order, Otros last");
        expectEquals (families().joinIntoString ("|"),
                      u ("House|Minimal|Disco y afines|Techno|Trance|Breakbeats|Electro|UK Bass y Club|"
                         "Drum & Bass|Hard Dance|EDM y Crossover|Latino y urbano|Afro y global|Hip-hop y R&B|"
                         "Pop|Rock|Punk, Emo y Post-punk|Metal|Synth y Dark Wave|Soul y Funk|Jazz y Blues|"
                         "Folk y Country|Ambient y Downtempo|IDM y Experimental|Cumbia y Cuarteto|Tropical y Caribe|"
                         "Folklore y Tango|Regional mexicano|Brasil|Reggae y Ska|Tango Electr\xc3\xb3nico|Otros"));

        beginTest ("every style once, whatever the spelling");
        {
            juce::StringArray keys;
            int total = 0;
            for (const auto& group : suggestions())
                for (const auto& style : group.styles)
                {
                    keys.addIfNotAlreadyThere (normalise (style));
                    ++total;
                    expect (! style.containsChar ('/'), style);
                }
            expectEquals (keys.size(), total);

            expectEquals (familyOf ("Synth Pop"), juce::String ("Pop"));
            expectEquals (familyOf ("Hip Hop"), juce::String ("Hip-hop y R&B"));
            expectEquals (familyOf ("Reggaeton"), juce::String ("Latino y urbano"));
            expectEquals (familyOf ("trap latino"), juce::String ("Latino y urbano"));
            expectEquals (familyOf ("Bachata"), juce::String ("Tropical y Caribe"));
            expect (familyOf ("desconocido").isEmpty());
        }

        beginTest ("styles written with several names are split");
        {
            const auto& house = suggestions().front().styles;
            expectEquals (juce::StringArray (house.begin(), 5).joinIntoString ("|"),
                          juce::String ("Organic House|Downtempo House|Deep House|Afro House|Afro Tech"));

            juce::StringArray all;
            for (const auto& group : suggestions())
                all.addArray (group.styles);
            for (const auto* style : { "RKT", "Turreo", "Cumbia villera", "Forest Psy" })
                expect (all.contains (style), style);
        }

        beginTest ("tempo ranges from the table");
        expect (tempoRange ("deep house") == BpmRange { 118, 124 });
        expect (tempoRange ("afro tech") == BpmRange { 118, 124 });
        expect (tempoRange ("amapiano") == BpmRange { 110, 115 });
        expect (! tempoRange ("cachengue").isValid());
        expect (same (fix (70, { "Dubstep" }), 140, true));
        expect (same (fix (87, { "Halftime" }), 174, true));

        beginTest ("neighbours from notes, rows and the base list");
        {
            const auto has = [] (const juce::StringArray& list, std::initializer_list<const char*> names)
            {
                for (const auto* n : names)
                    if (! list.contains (n))
                        return false;
                return true;
            };
            expect (has (neighbours ("Guaracha"), { "aleteo", "tech house" }));
            expect (has (neighbours ("Tech House"), { "guaracha" }));
            expect (has (neighbours ("Amapiano"), { "afrobeats", "afro house" }));
            expect (has (neighbours ("Bass House"), { "uk garage", "bassline" }));
            expectEquals (neighbours ("vallenato").joinIntoString ("|"), juce::String ("cumbia|cumbia colombiana"));
            expect (neighbours ("cumbia").contains ("vallenato"));
            expect (has (neighbours ("Cumbia Villera"), { "cumbia", "cumbia argentina", "rkt", "turreo" }));
            expect (neighbours ("desconocido").isEmpty());
        }

        beginTest ("links only point at suggested styles");
        {
            juce::StringArray known;
            for (const auto& group : suggestions())
                for (const auto& style : group.styles)
                    known.add (normalise (style));
            for (const auto& row : rows())
                for (const auto* link : row.links)
                    expect (known.contains (normalise (u (link))), u (link));
        }

        beginTest ("names are normalised");
        {
            juce::StringArray in { u ("Reggaet\xc3\xb3n"), "Drum & Bass", "DnB", "nu-disco", "  Deep   House ", "Hip-Hop",
                                   "techhouse", "Regggaeton", "Hipnotic Techno", "Latin Trap", "Trap Latino" };
            juce::StringArray out;
            for (const auto& s : in)
                out.add (normalise (s));
            expectEquals (out.joinIntoString ("|"),
                          juce::String ("reggaeton|drum and bass|drum and bass|nu disco|deep house|hip hop|tech house|"
                                        "reggaeton|hypnotic techno|trap latino|trap latino"));
            expectEquals (parseList ("House, deep house,HOUSE, ,Nu Disco").joinIntoString ("|"),
                          juce::String ("house|deep house|nu disco"));
        }

        beginTest ("half and double tempo readings are settled");
        expect (same (fix (70, { "trap" }), 140, true));
        expect (same (fix (190, { "cumbia villera" }), 95, true));
        expect (same (fix (70, { "acid techno" }), 140, true));
        expect (same (fix (64.9, { "techno" }), 129.8, true));
        expect (same (fix (87, { "drum and bass" }), 174, true));
        expect (same (fix (190, { "reggaeton" }), 95, true));
        expect (same (fix (174, { "Hip-Hop" }), 87, true));
        expect (same (fix (128, { "Techno" }), 128, false));
        expect (same (fix (64, { "desconocido" }), 64, false));
        expect (same (fix (105, { "techno" }), 105, false));

        beginTest ("free-form genres are placed in a family");
        {
            const std::pair<const char*, const char*> cases[] {
                { "Deep House", "House" },
                { "House", "House" },
                { "Tech-House", "House" },
                { "Electronic; Techno", "Techno" },
                { "Hip-Hop/Rap", "Hip-hop y R&B" },
                { "R&B", "Hip-hop y R&B" },
                { "Reggaet\xc3\xb3n", "Latino y urbano" },
                { "Cumbia", "Cumbia y Cuarteto" },
                { "Cumbia Villera", "Cumbia y Cuarteto" },
                { "Cuarteto", "Cumbia y Cuarteto" },
                { "Latin", "Latino y urbano" },
                { "Latin Trap", "Latino y urbano" },
                { "Drum & Bass", "Drum & Bass" },
                { "Psy-Trance", "Trance" },
                { "Dance & EDM", "EDM y Crossover" },
                { "Funk / Soul", "Soul y Funk" },
                { "Nu-Disco", "Disco y afines" },
                { "Dubstep", "UK Bass y Club" },
                { "Hardstyle", "Hard Dance" },
                { "Reggae", "Reggae y Ska" },
                { "Roots Reggae", "Reggae y Ska" },
                { "Electro", "Electro" },
                { "Nu Rave", "Electro" },
                { "Breakbeats", "Breakbeats" },
                { "Nu Skool Breaks", "Breakbeats" },
                { "Minimal", "Minimal" },
                { "Minimal Techno", "Minimal" },
                { "Tech House", "House" },
                { "Dark Techno", "Techno" },
                { "Industrial", "Techno" },
                { "Detroit Techno", "Techno" },
                { "Tango Electr\xc3\xb3nico", "Tango Electr\xc3\xb3nico" },
                { "Tango Electronico", "Tango Electr\xc3\xb3nico" },
                { "Electro Tango", "Tango Electr\xc3\xb3nico" },
                { "Electronic Tango", "Tango Electr\xc3\xb3nico" },
                { "Tango", "Folklore y Tango" },
                { "Folklore Argentino", "Folklore y Tango" },
                { "Hip Hop", "Hip-hop y R&B" },
                { "Rock", "Rock" },
                { "Alternative Rock", "Rock" },
                { "Indie", "Rock" },
                { "Heavy Metal", "Metal" },
                { "Melodic Death Metal", "Metal" },
                { "Pop Punk", "Punk, Emo y Post-punk" },
                { "Post-Punk", "Punk, Emo y Post-punk" },
                { "Pop", "Pop" },
                { "K-Pop", "Pop" },
                { "Synthwave", "Synth y Dark Wave" },
                { "EBM", "Synth y Dark Wave" },
                { "Ambient", "Ambient y Downtempo" },
                { "Trip-Hop", "Ambient y Downtempo" },
                { "IDM", "IDM y Experimental" },
                { "Country", "Folk y Country" },
                { "Salsa", "Tropical y Caribe" },
                { "Corridos Tumbados", "Regional mexicano" },
                { "Bossa Nova", "Brasil" },
                { "Neo-Soul", "Soul y Funk" },
                { "Smooth Jazz", "Jazz y Blues" },
                { "Blues", "Jazz y Blues" },
                { "Jazz", "Jazz y Blues" },
                { "Polka", "Otros" },
                { "Electronic", "" },
                { "", "" },
            };
            for (const auto& [genre, family] : cases)
                expectEquals (genreFamily (u (genre)), u (family), u (genre));
        }
    }
};

static StyleCatalogTests styleCatalogTests;

/** Picking a genre from Discogs search responses (shaped like api.discogs.com's
    /database/search; the cloud test machines cannot reach the service). */
class DiscogsTests final : public juce::UnitTest
{
public:
    DiscogsTests() : juce::UnitTest ("Discogs genre lookup", "FluidoDJ") {}

    void runTest() override
    {
        const auto parse = [] (const char* text) { return juce::JSON::parse (juce::String::fromUTF8 (text)); };

        beginTest ("search URL");
        {
            const auto url = discogs::searchUrl ("Bad Bunny", juce::String::fromUTF8 ("Tit\xc3\xad Me Pregunt\xc3\xb3"));
            expect (url.toString (true).startsWith ("https://api.discogs.com/database/search?"));
            expectEquals (url.getParameterValues()[url.getParameterNames().indexOf ("artist")], juce::String ("Bad Bunny"));
            expectEquals (url.getParameterValues()[url.getParameterNames().indexOf ("type")], juce::String ("release"));
        }

        beginTest ("the artist must match");
        expect (discogs::sameArtist ("Fisher (2) - Losing It", "FISHER"));
        expect (discogs::sameArtist ("Bad Bunny - Un Verano Sin Ti", "Bad Bunny feat. Chencho Corleone"));
        expect (discogs::sameArtist ("The Chemical Brothers - Galvanize", "Chemical Brothers"));
        expect (discogs::sameArtist (juce::String::fromUTF8 ("Mar\xc3\xad" "a Becerra* - Animal"), "Maria Becerra"));
        expect (! discogs::sameArtist ("Various - Ibiza Hits 2019", "Fisher"));
        expect (! discogs::sameArtist ("Fishbone - Party at Ground Zero", "Fisher"));

        beginTest ("the style most releases agree on");
        {
            const auto match = discogs::pickGenre (parse (R"json({
                "pagination": { "items": 4 },
                "results": [
                  { "title": "Fisher (2) - Losing It", "genre": ["Electronic"], "style": ["Tech House"], "uri": "/release/12609001-Fisher-Losing-It" },
                  { "title": "Fisher (2) - Losing It (Remixes)", "genre": ["Electronic"], "style": ["Tech House", "House"], "uri": "/release/13000000-x" },
                  { "title": "Various - Ibiza 2018", "genre": ["Electronic"], "style": ["Trance"], "uri": "/release/1" },
                  { "title": "Fisher (2) - Losing It", "genre": ["Electronic"], "style": ["House"], "uri": "/release/14000000-y" }
                ] })json"), "Fisher");
            expectEquals (match.genre, juce::String ("Tech House"));
            expectEquals (match.family, juce::String ("House"));
            expectEquals (match.releases, 3, "the compilation by Various does not count");
            expectWithinAbsoluteError (match.confidence, 2.0 / 3.0, 1e-9);
            expectEquals (match.pageUrl, juce::String ("https://www.discogs.com/release/12609001-Fisher-Losing-It"));
            expect (match.isConfident());
        }

        beginTest ("a genre when the releases list no style; broad genres only alone");
        {
            auto match = discogs::pickGenre (parse (R"json({ "results": [
                  { "title": "Bad Bunny - YHLQMDLG", "genre": ["Latin", "Hip Hop"], "style": [], "uri": "/release/2" } ] })json"),
                "Bad Bunny");
            expectEquals (match.genre, juce::String ("Latin"));
            expectEquals (match.family, juce::String ("Latino y urbano"));

            match = discogs::pickGenre (parse (R"json({ "results": [
                  { "title": "Someone - Something", "genre": ["Electronic"], "uri": "/release/3" } ] })json"), "Someone");
            expectEquals (match.genre, juce::String ("Electronic"));
            expect (match.family.isEmpty());
            expect (! match.isConfident(), "too broad to write");
        }

        beginTest ("split votes are not written");
        {
            const auto match = discogs::pickGenre (parse (R"json({ "results": [
                  { "title": "Amelie Lens - A", "style": ["Techno"], "uri": "/release/4" },
                  { "title": "Amelie Lens - B", "style": ["Trance"], "uri": "/release/5" },
                  { "title": "Amelie Lens - C", "style": ["Dubstep"], "uri": "/release/6" } ] })json"), "Amelie Lens");
            expectWithinAbsoluteError (match.confidence, 1.0 / 3.0, 1e-9);
            expect (! match.isConfident());
        }

        beginTest ("nothing found");
        expect (discogs::pickGenre (parse (R"json({ "results": [] })json"), "Nobody").genre.isEmpty());
        expect (discogs::pickGenre (juce::var(), "Nobody").genre.isEmpty());
    }
};

static DiscogsTests discogsTests;

/** The offline model's features and network (the trained weights are tested by the
    training report, not here). */
class GenreModelTests final : public juce::UnitTest
{
public:
    GenreModelTests() : juce::UnitTest ("Genre model", "FluidoDJ") {}

    void runTest() override
    {
        bench::TrackSpec spec;
        spec.style = bench::Style::techno;
        spec.bpm = 132.0;
        const auto audio = bench::render (spec, 44100.0);

        beginTest ("features: complete, finite and repeatable");
        const auto f = genre::extract (audio.data(), (int) audio.size(), 44100.0);
        expectEquals ((int) f.size(), genre::numFeatures());
        expectEquals (genre::featureNames().size(), genre::numFeatures());
        expect (std::all_of (f.begin(), f.end(), [] (float v) { return std::isfinite (v); }));
        expect (genre::extract (audio.data(), (int) audio.size(), 44100.0) == f);

        beginTest ("features: the tempo feature hears the beat");
        const auto tempo = f[(size_t) genre::featureNames().indexOf ("tempo")];
        expectWithinAbsoluteError (tempo, (float) std::log2 (132.0 / 120.0), 0.01f);

        beginTest ("features: the spectral shape does not depend on the volume");
        {
            auto quiet = audio;
            for (auto& v : quiet) v *= 0.25f;
            const auto g = genre::extract (quiet.data(), (int) quiet.size(), 44100.0);
            for (int i = 0; i < 32; ++i)
                expectWithinAbsoluteError (g[(size_t) i], f[(size_t) i], 0.02f, genre::featureNames()[i]);
        }

        beginTest ("features: too short is nothing");
        expect (genre::extract (audio.data(), 44100 * 5, 44100.0).empty());

        beginTest ("network: standardise, hidden layer, softmax");
        {
            const auto n = genre::numFeatures();
            genre::ModelData m { genre::featureVersion, false, "test", { "House", "Techno" },
                                 std::vector<float> ((size_t) n, 0.0f), std::vector<float> ((size_t) n, 1.0f),
                                 1, std::vector<float> ((size_t) n, 0.0f), { 0.0f }, { 1.0f, -1.0f }, { 0.0f, 0.0f }, 0.7f };
            m.w1[0] = 1.0f; // the hidden unit follows feature 0

            std::vector<float> x ((size_t) n, 0.0f);
            x[0] = 2.0f; // logits 2 and -2
            auto p = genre::predict (x, m);
            expectEquals (p.family, juce::String ("House"));
            expectWithinAbsoluteError (p.confidence, 1.0 / (1.0 + std::exp (-4.0)), 1e-6);
            expect (p.sure);

            x[0] = -2.0f; // ReLU: logits 0 and 0
            p = genre::predict (x, m);
            expectWithinAbsoluteError (p.confidence, 0.5, 1e-9);
            expect (! p.sure);

            expect (genre::predict (std::vector<float> (3, 0.0f), m).family.isEmpty(), "wrong size");
        }

        beginTest ("zero-shot genres: every family of the table, and a genre's own text finds it");
        {
            const auto& genres = genre::clap::textGenres();
            expect (genres.size() > 400);
            const auto table = styles::families();
            for (const auto& g : genres)
            {
                expect (table.contains (juce::String::fromUTF8 (g.family)), g.name);
                expectEquals ((int) g.values.size(), genre::clap::embeddingSize, g.name);
            }

            const auto asAudio = [&] (const char* name)
            {
                for (const auto& g : genres)
                    if (juce::String (g.name) == name)
                    {
                        std::vector<float> e;
                        for (auto v : g.values)
                            e.push_back (v * g.scale);
                        return e;
                    }
                return std::vector<float>();
            };
            for (const auto* name : { "Techno", "Heavy metal", "Cumbia", "Bossa nova" })
            {
                const auto z = genre::clap::zeroShot (asAudio (name));
                expectEquals (z.genre, juce::String (name));
                expect (! z.families.empty() && z.families.front().second > 0.0);
            }
            expect (genre::clap::zeroShot (std::vector<float> (3, 1.0f)).genre.isEmpty(), "wrong size");
        }

        beginTest ("the Collection's memory: kept in the database, own genres vote, guesses don't");
        {
            using genre::GenreMemory;
            const auto dir = juce::File::createTempFile ("memory");
            dir.createDirectory();
            const auto dbFile = dir.getChildFile ("library.db");

            // Two clusters of embeddings: "techno" near axis 0, "rock" near axis 1.
            std::mt19937 rng (3);
            std::normal_distribution<float> noise (0.0f, 0.05f);
            const auto around = [&] (int axis)
            {
                std::vector<float> e ((size_t) genre::clap::embeddingSize);
                for (auto& v : e)
                    v = noise (rng);
                e[(size_t) axis] += 1.0f;
                return e;
            };

            std::vector<TrackInfo> tracks;
            {
                Database db (dbFile.getFullPathName());
                GenreMemory memory (db, 7);
                for (int i = 0; i < 40; ++i)
                {
                    TrackInfo t;
                    t.file = dir.getChildFile ("t" + juce::String (i) + ".mp3");
                    t.artist = "Artist " + juce::String (i % 8);
                    t.genre = i % 2 == 0 ? "Techno" : "Indie Rock";
                    if (i == 38)
                        t.genreSource = "FluidoDJ?"; // a guess: never an example
                    tracks.push_back (t);
                    if (i < 36)
                        memory.remember (t.file, around (i % 2));
                }
                memory.updateLabels (tracks);
                expectEquals (memory.counts().labelled, 39);
                expectEquals (memory.counts().learned, 36);
                expectEquals (memory.tracksToLearn (300).size(), 3); // 36, 37, 39 (38 is a guess)
                expectEquals (memory.tracksToLearn (18).size(), 0);  // both families have 18
            }

            Database db (dbFile.getFullPathName());
            GenreMemory memory (db, 7);
            memory.updateLabels (tracks);
            expectEquals (memory.counts().learned, 36, "read back from the database");

            const auto rock = memory.vote (around (1));
            expect (! rock.isEmpty());
            expectEquals (rock.families.front().first, juce::String ("Rock"));
            expectEquals (memory.vote (around (0)).families.front().first, juce::String ("Techno"));

            GenreMemory otherEncoder (db, 8);
            otherEncoder.updateLabels (tracks);
            expect (otherEncoder.vote (around (1)).isEmpty(), "embeddings of another encoder are ignored");

            expect (memory.classify (around (1)).isEmpty(), "not trained yet");
            expect (memory.trainIfChanged());
            expect (! memory.trainIfChanged(), "nothing changed since");
            expectEquals (memory.classify (around (1)).families.front().first, juce::String ("Rock"));
            expectEquals (memory.classify (around (0)).families.front().first, juce::String ("Techno"));

            memory.forget (tracks[0].file);
            expectEquals (memory.counts().learned, 35);
            dir.deleteRecursively();
        }

        beginTest ("CLAP: the middle for the shipped classifier, the spread windows for the Collection");
        {
            constexpr int n = genre::clap::embeddingSize;
            std::vector<float> windows ((size_t) (3 + 6) * n, 0.0f);
            for (int w = 0; w < 3; ++w)
                windows[(size_t) (w * n)] = 3.0f + (float) w;   // the middle: along axis 0, raw 3, 4, 5
            for (int w = 3; w < 9; ++w)
                windows[(size_t) (w * n + (w % 2 == 0 ? 1 : 2))] = 2.0f; // spread: half axis 1, half axis 2

            const auto e = genre::clap::combineWindows (windows.data(), 3, 6);
            expectEquals ((int) e.size(), genre::clap::inputSize);
            expectWithinAbsoluteError (e[0], 4.0f, 1e-6f);   // raw mean
            expectWithinAbsoluteError (e[(size_t) n + 1], std::sqrt (0.5f), 1e-6f);
            expectWithinAbsoluteError (e[(size_t) n + 2], std::sqrt (0.5f), 1e-6f);
            expectWithinAbsoluteError (e[(size_t) n], 0.0f, 1e-6f);
            expectWithinAbsoluteError (e[(size_t) (2 * n + 1)], 0.5f, 1e-6f); // standard deviation
            expectWithinAbsoluteError (e[(size_t) (2 * n + 2)], 0.5f, 1e-6f);
            expectWithinAbsoluteError (e[(size_t) (2 * n)], 0.0f, 1e-6f);

            expectEquals ((int) genre::clap::middleView (e).size(), n);
            expectEquals ((int) genre::clap::collectionView (e).size(), genre::clap::collectionSize);
            expectWithinAbsoluteError (genre::clap::middleView (e)[0], 4.0f, 1e-6f);
            expect (genre::clap::collectionView (std::vector<float> ((size_t) n)).empty(), "wrong size");

            // A short track: the middle windows stand in for the spread ones.
            const auto shortTrack = genre::clap::combineWindows (windows.data(), 3, 0);
            expectWithinAbsoluteError (shortTrack[(size_t) n], 1.0f, 1e-6f);
            expectWithinAbsoluteError (shortTrack[(size_t) (2 * n)], 0.0f, 1e-6f);
        }

        beginTest ("the Collection's memory keeps the spread part of an example");
        {
            using genre::GenreMemory;
            const auto dir = juce::File::createTempFile ("memory2");
            dir.createDirectory();
            const auto dbFile = dir.getChildFile ("library.db");

            // The first half (the mean) is noise for both families; only the second half
            // (how much the windows vary) tells them apart, so the classifier needs it.
            std::mt19937 rng (5);
            std::normal_distribution<float> noise (0.0f, 0.05f);
            const auto example = [&] (int family)
            {
                std::vector<float> e ((size_t) genre::clap::collectionSize);
                for (size_t i = 0; i < 512; ++i)
                    e[i] = 0.2f + noise (rng);
                for (size_t i = 512; i < e.size(); ++i)
                    e[i] = 0.01f + 0.002f * noise (rng);
                e[(size_t) (512 + family)] += 0.4f;
                return e;
            };

            std::vector<TrackInfo> tracks;
            {
                Database db (dbFile.getFullPathName());
                GenreMemory memory (db, genre::clap::collectionVersion);
                for (int i = 0; i < 40; ++i)
                {
                    TrackInfo t;
                    t.file = dir.getChildFile ("t" + juce::String (i) + ".mp3");
                    t.artist = "Artist " + juce::String (i % 8);
                    t.genre = i % 2 == 0 ? "Techno" : "Indie Rock";
                    tracks.push_back (t);
                    memory.remember (t.file, example (i % 2));
                }
            }

            Database db (dbFile.getFullPathName());
            GenreMemory memory (db, genre::clap::collectionVersion);
            memory.updateLabels (tracks);
            expectEquals (memory.counts().learned, 40, "read back from the database");
            expect (memory.trainIfChanged());
            expectEquals (memory.classify (example (1)).families.front().first, juce::String ("Rock"));
            expectEquals (memory.classify (example (0)).families.front().first, juce::String ("Techno"));

            GenreMemory middleOnly (db, genre::clap::embeddingVersion);
            middleOnly.updateLabels (tracks);
            expectEquals (middleOnly.counts().learned, 0, "examples of the middle-only version are not mixed in");
            dir.deleteRecursively();
        }

        beginTest ("mixing the classifier, zero-shot and the Collection");
        {
            const std::vector<std::pair<juce::String, double>> classifier {
                { "Otros", 0.7 }, { "Techno", 0.2 }, { "House", 0.1 } };
            genre::clap::ZeroShot zero;
            zero.families = { { "Rock", 0.6 }, { "Metal", 0.3 }, { "Techno", 0.1 } };

            // Alone, the classifier's "Otros" goes to Rock and Metal as zero-shot sees them.
            const auto alone = genre::mixOpinions (classifier, zero, {}, 0.8);
            expectEquals (alone.family, juce::String ("Rock"));
            expectWithinAbsoluteError (alone.confidence, 0.7 * 0.6 / 0.9, 1e-9);
            expect (! alone.sure);

            // The Collection says it's dance music: the classifier picks which.
            genre::GenreMemory::Vote dance;
            dance.families = { { "Techno", 0.5 }, { "House", 0.4 }, { "Metal", 0.1 } };
            const auto gated = genre::mixOpinions (classifier, zero, dance, 0.8);
            expectEquals (gated.family, juce::String ("Techno"));
            expectWithinAbsoluteError (gated.confidence, 0.9 * 2.0 / 3.0, 1e-9);

            // The Collection says Metal, which the classifier doesn't know.
            genre::GenreMemory::Vote metal;
            metal.families = { { "Metal", 0.8 }, { "Techno", 0.2 } };
            const auto m = genre::mixOpinions (classifier, zero, metal, 0.8);
            expectEquals (m.family, juce::String ("Metal"));
            expect (m.sure == (m.confidence >= genre::blend().writeThreshold));

            // Zero-shot alone is never written.
            const auto z = genre::mixOpinions ({}, zero, {}, 0.8);
            expectEquals (z.family, juce::String ("Rock"));
            expect (! z.sure);
            expect (genre::mixOpinions ({}, {}, {}, 0.8).family.isEmpty());
        }

        beginTest ("tag text maps back to its family");
        for (const auto& family : styles::families())
        {
            const auto text = genre::tagTextForFamily (family);
            if (family == styles::otherFamily)
                expect (text.isEmpty());
            else
                expectEquals (styles::genreFamily (text), family, text);
        }

        beginTest ("the app only uses a model trained on real music");
        expect (genre::isModelAvailable() == (genre::modelData().realMusic
                                               && genre::modelData().featureVersion == genre::featureVersion));

        beginTest ("CLAP: its classifier is not run on features, nor the first model on embeddings");
        {
            const auto& c = genre::clap::classifierData();
            expectEquals (c.featureVersion, genre::clap::embeddingVersion);
            expect (c.mean.empty() || (int) c.mean.size() == genre::clap::embeddingSize);
            expect (genre::predict (std::vector<float> ((size_t) genre::clap::embeddingSize, 0.0f)).family.isEmpty());
            expect (genre::clap::predict (f).family.isEmpty());
        }

        beginTest ("CLAP: without it, the first model");
        if (! genre::clap::isAvailable())
        {
            expect (genre::modelInput (audio.data(), (int) audio.size(), 44100.0) == f);
            expect (genre::clap::embed (audio.data(), (int) audio.size(), 44100.0).empty());
            const auto p = genre::predictWithBestModel (f);
            expectEquals (p.family, genre::isModelAvailable() ? genre::predict (f).family : juce::String());
        }

        beginTest ("CLAP: an embedding when the encoder is next to the tests");
        if (genre::clap::isAvailable())
        {
            const auto e = genre::clap::embed (audio.data(), (int) audio.size(), 44100.0);
            expectEquals ((int) e.size(), genre::clap::inputSize);
            expect (std::all_of (e.begin(), e.end(), [] (float v) { return std::isfinite (v); }));
            expect (genre::modelInput (audio.data(), (int) audio.size(), 44100.0) == e);
            expect (genre::predictWithBestModel (e).family.isNotEmpty());
            expect (genre::clap::embed (audio.data(), 44100 * 9, 44100.0).empty(), "under 10 seconds");
        }
        else
        {
            logMessage ("CLAP not available here (no clap_audio.onnx next to the tests, or no CLAP model yet)");
        }
    }
};

static GenreModelTests genreModelTests;

} // namespace bati
