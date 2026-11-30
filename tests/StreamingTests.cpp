#include <juce_core/juce_core.h>

#include "library/Database.h"
#include "library/History.h"
#include "streaming/ArchiveProvider.h"
#include "streaming/AudiusProvider.h"

namespace bati
{

/** Audius responses are parsed from fixed samples (no network). */
class AudiusParsingTests : public juce::UnitTest
{
public:
    AudiusParsingTests() : juce::UnitTest ("Audius parsing", "FluidoDJ") {}

    void runTest() override
    {
        beginTest ("Host list");
        {
            const auto hosts = AudiusProvider::parseHosts (juce::JSON::parse (
                R"({"data":["https://api.audius.co/","https://other.example.org","http://insecure.example.org"],"env":"prod"})"));
            expectEquals (hosts.size(), 2, "only https hosts");
            expectEquals (hosts[0], juce::String ("https://api.audius.co"), "trailing slash removed");
            expect (AudiusProvider::parseHosts (juce::JSON::parse ("{}")).isEmpty());
        }

        beginTest ("Tracks: DJ fields, attribution and stream URLs");
        {
            const auto json = juce::JSON::parse (R"({"data":[
              {"id":"AK3w5q0","title":" 140 Mix ","genre":"Dubstep","duration":584,"bpm":140,"musical_key":"E minor",
               "permalink":"/iLLPeTiLL/140-mix","is_streamable":true,"is_delete":false,"is_available":true,
               "is_stream_gated":false,"access":{"stream":true,"download":true},
               "artwork":{"150x150":"https://v.example.org/content/abc/150x150.jpg"},
               "stream":{"url":"https://node1.example.org/tracks/cidstream/xyz?signature=s1",
                         "mirrors":["https://node2.example.org","https://node3.example.org/"]},
               "user":{"name":"@iLLPeTiLL","handle":"iLLPeTiLL"}},
              {"id":"B2","title":"No key","duration":200.5,"bpm":null,"musical_key":null,
               "user":{"name":"","handle":"someone"},"is_streamable":false},
              {"id":"C3","title":"Gated","access":{"stream":false},"user":{"name":"X"}},
              {"title":"no id, skipped"}
            ]})");

            const auto tracks = AudiusProvider::parseTracks (json);
            expectEquals ((int) tracks.size(), 3);

            const auto& t = tracks[0];
            expectEquals (t.getUid(), juce::String ("audius:AK3w5q0"));
            expectEquals (t.title, juce::String ("140 Mix"));
            expectEquals (t.artist, juce::String ("@iLLPeTiLL"));
            expectEquals (t.genre, juce::String ("Dubstep"));
            expectEquals (t.duration, 584.0);
            expectEquals (t.bpm, 140.0);
            expectEquals (t.key.toCamelot(), juce::String ("9A"), "E minor = 9A");
            expectEquals (t.pageUrl, juce::String ("https://audius.co/iLLPeTiLL/140-mix"));
            expectEquals (t.artworkUrl, juce::String ("https://v.example.org/content/abc/150x150.jpg"));
            expect (t.playable);

            expectEquals (t.streamUrls.size(), 3, "signed URL plus one per mirror");
            expectEquals (t.streamUrls[0], juce::String ("https://node1.example.org/tracks/cidstream/xyz?signature=s1"));
            expectEquals (t.streamUrls[1], juce::String ("https://node2.example.org/tracks/cidstream/xyz?signature=s1"));
            expectEquals (t.streamUrls[2], juce::String ("https://node3.example.org/tracks/cidstream/xyz?signature=s1"));

            expectEquals (tracks[1].artist, juce::String ("someone"), "handle when there is no name");
            expectEquals (tracks[1].bpm, 0.0);
            expect (! tracks[1].key.isValid());
            expect (! tracks[1].playable, "not streamable");
            expect (! tracks[2].playable, "no stream access");
        }

        beginTest ("Bad responses give no tracks");
        {
            expect (AudiusProvider::parseTracks (juce::var()).empty());
            expect (AudiusProvider::parseTracks (juce::JSON::parse (R"({"data":{"id":"x"}})")).empty());
        }
    }
};

/** Internet Archive: licence filter, queries and item parsing (no network). */
class ArchiveParsingTests : public juce::UnitTest
{
public:
    ArchiveParsingTests() : juce::UnitTest ("Internet Archive parsing", "FluidoDJ") {}

    void runTest() override
    {
        beginTest ("Only licences that allow commercial use and adaptation");
        {
            expectEquals (ArchiveProvider::licenceName ("http://creativecommons.org/licenses/by/3.0/"), juce::String ("CC BY 3.0"));
            expectEquals (ArchiveProvider::licenceName ("https://creativecommons.org/licenses/by-sa/4.0/"), juce::String ("CC BY-SA 4.0"));
            expectEquals (ArchiveProvider::licenceName ("http://creativecommons.org/licenses/by/2.5/es/"), juce::String ("CC BY 2.5"));
            expectEquals (ArchiveProvider::licenceName ("http://creativecommons.org/publicdomain/zero/1.0/"), juce::String ("CC0 1.0"));
            expectEquals (ArchiveProvider::licenceName ("http://creativecommons.org/publicdomain/mark/1.0/"), juce::String ("Public domain"));

            for (const auto* rejected : { "http://creativecommons.org/licenses/by-nc/3.0/",
                                          "http://creativecommons.org/licenses/by-nc-sa/4.0/",
                                          "http://creativecommons.org/licenses/by-nd/4.0/",
                                          "http://creativecommons.org/licenses/by-nc-nd/3.0/",
                                          "http://creativecommons.org/licenses/sampling+/1.0/",
                                          "https://example.org/all-rights-reserved", "" })
                expect (ArchiveProvider::licenceName (rejected).isEmpty(), rejected);
        }

        beginTest ("Lengths");
        {
            expectWithinAbsoluteError (ArchiveProvider::parseLength ("269.6"), 269.6, 0.001);
            expectEquals (ArchiveProvider::parseLength ("4:29"), 269.0);
            expectEquals (ArchiveProvider::parseLength ("1:02:33"), 3753.0);
            expectEquals (ArchiveProvider::parseLength (""), 0.0);
        }

        beginTest ("Queries");
        {
            const auto chart = ArchiveProvider::buildQuery ({}, "Drum and Bass");
            expect (chart.contains ("collection:netlabels") && chart.contains ("subject:(\"Drum and Bass\")"), chart);
            expect (chart.contains ("licenseurl:("), "always filtered by licence");

            const auto all = ArchiveProvider::buildQuery ({}, {});
            expect (all.contains ("subject:(\"Techno\" OR \"House\"") && ! all.contains ("\"\""), all);

            const auto search = ArchiveProvider::buildQuery ("deep (house) title:x\"", {});
            expect (search.startsWith ("(deep AND house AND titlex) AND mediatype:audio"), search);
            expect (search.contains ("licenseurl:("));
            expect (ArchiveProvider::buildQuery ("()\"", {}).isEmpty(), "nothing left to search");
        }

        beginTest ("Search results");
        {
            int found = 0;
            const auto items = ArchiveProvider::parseSearch (juce::JSON::parse (R"({"response":{"numFound":548,"docs":[
              {"identifier":"onmp163","title":"VA-HotOrNot 1","creator":"VA","licenseurl":"http://creativecommons.org/licenses/by/3.0/",
               "subject":["House","Techno","Disco"]},
              {"identifier":"nc1","title":"Not allowed","licenseurl":"http://creativecommons.org/licenses/by-nc/3.0/"},
              {"identifier":"one","title":["First","Second"],"creator":["A","B"],"subject":"ambient; dub",
               "licenseurl":"http://creativecommons.org/publicdomain/zero/1.0/"}
            ]}})"), &found);

            expectEquals (found, 548);
            expectEquals ((int) items.size(), 2, "the NC item is dropped");
            expectEquals (items[0].genre, juce::String ("House, Techno"));
            expectEquals (items[0].licence, juce::String ("CC BY 3.0"));
            expectEquals (items[1].title, juce::String ("First"));
            expectEquals (items[1].creator, juce::String ("A"));
            expectEquals (items[1].genre, juce::String ("ambient, dub"));
        }

        beginTest ("Tracks of an item");
        {
            const ArchiveProvider::Item item { "onmp163", "VA-HotOrNot 1", "VA", "CC BY 3.0", "House, Techno" };
            const auto metadata = juce::JSON::parse (R"({"metadata":{"licenseurl":"http://creativecommons.org/licenses/by/3.0/"},"files":[
              {"name":"01_Zinoeki_Go deeper.mp3","format":"VBR MP3","source":"original","length":"269.6","title":"Go deeper","creator":"Zinoeki"},
              {"name":"01_Zinoeki_Go deeper.ogg","format":"Ogg Vorbis","source":"derivative","original":"01_Zinoeki_Go deeper.mp3","length":"265.96"},
              {"name":"02_Some_Track.flac","format":"Flac","source":"original","length":"4:02","artist":"Buzzy Boys"},
              {"name":"02_Some_Track.mp3","format":"VBR MP3","source":"derivative","original":"02_Some_Track.flac","length":"242.86"},
              {"name":"03_jingle.mp3","format":"VBR MP3","source":"original","length":"45.5","title":"Jingle"},
              {"name":"cover.jpg","format":"JPEG","source":"original"},
              {"name":"onmp163_meta.xml","format":"Metadata","source":"original"}
            ]})");

            const auto tracks = ArchiveProvider::parseItem (metadata, item);
            expectEquals ((int) tracks.size(), 2, "the short jingle and the non-audio files are left out");

            expectEquals (tracks[0].getUid(), juce::String ("archive:onmp163/01_Zinoeki_Go deeper.mp3"));
            expectEquals (tracks[0].title, juce::String ("Go deeper"));
            expectEquals (tracks[0].artist, juce::String ("Zinoeki"));
            expectEquals (tracks[0].licence, juce::String ("CC BY 3.0"));
            expectEquals (tracks[0].genre, juce::String ("House, Techno"));
            expectEquals (tracks[0].fileExtension, juce::String ("mp3"));
            expectEquals (tracks[0].streamUrls[0], juce::String ("https://archive.org/download/onmp163/01_Zinoeki_Go%20deeper.mp3"));
            expectEquals (tracks[0].pageUrl, juce::String ("https://archive.org/details/onmp163/01_Zinoeki_Go%20deeper.mp3"));
            expect (tracks[0].playable && ! tracks[0].key.isValid() && tracks[0].bpm == 0.0);

            expectEquals (tracks[1].title, juce::String ("02 Some Track"), "from the file name");
            expectEquals (tracks[1].artist, juce::String ("Buzzy Boys"));
            expectEquals (tracks[1].fileExtension, juce::String ("mp3"), "the MP3 made from the FLAC is preferred");
            expectEquals (tracks[1].duration, 242.86);
        }

        beginTest ("An item whose own licence is not accepted gives nothing");
        {
            const ArchiveProvider::Item item { "x", "X", "Y", "CC BY 3.0", {} };
            expect (ArchiveProvider::parseItem (juce::JSON::parse (R"({"metadata":{"licenseurl":"http://creativecommons.org/licenses/by-nc/3.0/"},
                "files":[{"name":"a.mp3","format":"VBR MP3","source":"original","length":"200"}]})"), item).empty());
            expect (ArchiveProvider::parseItem (juce::var(), item).empty());
        }
    }
};

/** Streamed tracks in the history keep their service and page, never the temporary file. */
class StreamedHistoryTests : public juce::UnitTest
{
public:
    StreamedHistoryTests() : juce::UnitTest ("Streamed tracks in the history", "FluidoDJ") {}

    void runTest() override
    {
        Database db (":memory:");
        const auto t0 = juce::Time (2041, 3, 1, 23, 0);

        TrackInfo track;
        track.file      = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("audius-AK3w5q0-1.mp3");
        track.artist    = "iLLPeTiLL";
        track.title     = "140 Mix";
        track.source    = "Audius";
        track.sourceUrl = "https://audius.co/iLLPeTiLL/140-mix";

        beginTest ("Recorded with the service and the page");
        History history (db);
        history.beginSession (t0);
        history.recordPlay (track, 0, t0 + juce::RelativeTime::minutes (2));

        expect (history.wasPlayedThisSession (track.sourceUrl), "marked by page URL");
        expect (! history.wasPlayedThisSession (track.file), "the temporary file is not remembered");

        const auto plays = history.getPlays (history.getCurrentSession());
        expectEquals ((int) plays.size(), 1);
        expectEquals (plays[0].source, juce::String ("Audius"));
        expectEquals (plays[0].sourceUrl, track.sourceUrl);
        expect (plays[0].file == juce::File(), "no file to load again");

        beginTest ("Export names the service");
        const auto text = History::toText (plays, t0);
        expect (text.contains ("iLLPeTiLL - 140 Mix [Audius]"), text);

        const auto csv = History::toCsv (plays);
        expect (csv.startsWith ("Number,Time,Deck,Artist,Title,File,Source"), csv);
        expect (csv.contains ("\"https://audius.co/iLLPeTiLL/140-mix\",\"Audius\""), csv);
    }
};

static AudiusParsingTests audiusParsingTests;
static ArchiveParsingTests archiveParsingTests;
static StreamedHistoryTests streamedHistoryTests;

} // namespace bati
