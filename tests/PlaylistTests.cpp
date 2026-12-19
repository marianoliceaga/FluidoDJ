#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_events/juce_events.h>

#include "library/History.h"
#include "library/PlaylistIO.h"
#include "library/Playlists.h"
#include "autodj/AlbumWallController.h"
#include "library/TagReader.h"

#include <id3v2tag.h>
#include <wavfile.h>

namespace bati
{

namespace
{
    juce::File temp (const juce::String& name)
    {
        return juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("FluidoDJPlaylistTests").getChildFile (name);
    }

    juce::Array<juce::File> files (std::initializer_list<const char*> names)
    {
        juce::Array<juce::File> result;
        for (const auto* n : names)
            result.add (temp (n));
        return result;
    }

    juce::StringArray names (const juce::Array<juce::File>& list)
    {
        juce::StringArray result;
        for (const auto& f : list)
            result.add (f.getFileName());
        return result;
    }
}

class PlaylistTests : public juce::UnitTest
{
public:
    PlaylistTests() : juce::UnitTest ("Playlists", "FluidoDJ") {}

    void runTest() override
    {
        Database db (":memory:");
        Playlists playlists (db);

        beginTest ("Playlists and folders form a tree");
        const auto warmup = playlists.createFolder (0, "Warm up");
        const auto deep = playlists.createPlaylist (warmup, "Deep");
        const auto peak = playlists.createPlaylist (0, "Peak");
        const auto deep2 = playlists.createPlaylist (warmup, "Deep");
        expect (warmup > 0 && deep > 0 && peak > 0);
        expectEquals (playlists.getNode (deep2)->name, juce::String ("Deep 2"), "sibling names are unique");
        expectEquals (playlists.createPlaylist (peak, "inside a playlist"), (juce::int64) 0);

        const auto top = playlists.getChildren (0);
        expectEquals ((int) top.size(), 2);
        expect (top[0].folder, "folders come first");
        expectEquals ((int) playlists.getChildren (warmup).size(), 2);

        beginTest ("AlbumWall's playlist source: a folder brings every playlist in it, once");
        {
            const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory);
            const auto x = dir.getChildFile ("x.mp3"), y = dir.getChildFile ("y.mp3"), z = dir.getChildFile ("z.mp3");
            playlists.addTracks (deep, { x, y });
            playlists.addTracks (deep2, { y, z });
            playlists.addTracks (peak, { z });

            const auto folderIds = AlbumWallController::playlistTrackIds (playlists, { warmup });
            expectEquals ((int) folderIds.size(), 3);
            expect (folderIds.count ("local:" + x.getFullPathName()) == 1);

            expectEquals ((int) AlbumWallController::playlistTrackIds (playlists, { peak }).size(), 1);
            expectEquals ((int) AlbumWallController::playlistTrackIds (playlists, { peak, deep2 }).size(), 2);
            expect (AlbumWallController::playlistTrackIds (playlists, { 99999 }).empty());

            for (const auto id : { deep, deep2, peak })
                playlists.setTracks (id, {});
        }

        beginTest ("Rename and move");
        expect (playlists.rename (deep2, "Deeper"));
        expect (! playlists.rename (deep2, "  "));
        expectEquals (playlists.getNode (deep2)->name, juce::String ("Deeper"));
        expect (! playlists.move (warmup, warmup), "not into itself");
        const auto sub = playlists.createFolder (warmup, "Sub");
        expect (! playlists.move (warmup, sub), "not into its own subfolder");
        expect (! playlists.move (deep, peak), "not into a playlist");
        expect (playlists.move (peak, sub));
        expectEquals (playlists.getNode (peak)->parent, sub);
        expect (playlists.isInside (peak, warmup));

        beginTest ("Tracks keep their order, without repeats");
        expectEquals (playlists.addTracks (deep, files ({ "a.mp3", "b.mp3", "c.mp3" })), 3);
        expectEquals (playlists.addTracks (deep, files ({ "b.mp3", "d.mp3" })), 1, "b is there already");
        expectEquals (names (playlists.getTracks (deep)).joinIntoString (","), juce::String ("a.mp3,b.mp3,c.mp3,d.mp3"));
        playlists.addTracks (deep, files ({ "x.mp3" }), 1);
        expectEquals (names (playlists.getTracks (deep)).joinIntoString (","), juce::String ("a.mp3,x.mp3,b.mp3,c.mp3,d.mp3"));
        expectEquals (playlists.addTracks (warmup, files ({ "a.mp3" })), 0, "a folder holds no tracks");

        beginTest ("Entries are reordered and removed");
        playlists.moveEntries (deep, { 0, 1 }, 4); // a, x before d
        expectEquals (names (playlists.getTracks (deep)).joinIntoString (","), juce::String ("b.mp3,c.mp3,a.mp3,x.mp3,d.mp3"));
        playlists.moveEntries (deep, { 4 }, 0);
        expectEquals (names (playlists.getTracks (deep)).joinIntoString (","), juce::String ("d.mp3,b.mp3,c.mp3,a.mp3,x.mp3"));
        playlists.moveEntries (deep, { 1 }, 5);
        expectEquals (names (playlists.getTracks (deep)).joinIntoString (","), juce::String ("d.mp3,c.mp3,a.mp3,x.mp3,b.mp3"));
        playlists.removeEntries (deep, { 0, 3 });
        expectEquals (names (playlists.getTracks (deep)).joinIntoString (","), juce::String ("c.mp3,a.mp3,b.mp3"));
        expectEquals (playlists.getNumTracks (deep), 3);

        beginTest ("Export and import a tree");
        const auto tree = playlists.exportTree (warmup);
        expect (tree.folder);
        expectEquals (tree.getAllTracks().size(), 3);
        const auto copy = playlists.importTree (0, tree);
        expectEquals (playlists.getNode (copy)->name, juce::String ("Warm up 2"));
        expectEquals ((int) playlists.getChildren (copy).size(), 3);

        beginTest ("Deleting a folder deletes what is inside");
        playlists.remove (warmup);
        expect (! playlists.getNode (deep));
        expect (! playlists.getNode (peak));
        expectEquals (playlists.getNumTracks (deep), 0);
        expectEquals ((int) playlists.getChildren (0).size(), 1);

        beginTest ("M3U");
        {
            const auto folder = temp ("m3u");
            folder.createDirectory();
            const auto text = juce::String ("#EXTM3U\r\n#EXTINF:300,A - B\r\nsub/one.mp3\r\n\r\n")
                            + folder.getChildFile ("two.mp3").getFullPathName() + "\n"
                            + "http://radio.example/stream\n"
                            + "file:///tmp/three%20x.mp3\n";
            const auto list = PlaylistIO::parseM3u (text, folder);
            expectEquals (list.size(), 3);
            expect (list[0] == folder.getChildFile ("sub").getChildFile ("one.mp3"));
            expect (list[1] == folder.getChildFile ("two.mp3"));
            expectEquals (list[2].getFileName(), juce::String ("three x.mp3"));

            TrackInfo t;
            t.file = folder.getChildFile ("Canción.mp3");
            t.artist = "Bajofondo";
            t.title = "Pa' bailar";
            t.duration = 241.4;
            const auto written = PlaylistIO::toM3u ({ t });
            expect (written.startsWith ("#EXTM3U"));
            expect (written.contains ("#EXTINF:241,Bajofondo - Pa' bailar"));

            const auto m3u = folder.getChildFile ("list.m3u8");
            m3u.replaceWithText (written);
            expect (PlaylistIO::readM3u (m3u) == juce::Array<juce::File> { t.file });

            // An ANSI (Windows-1252) file.
            const char latin[] = "C\xe1rdenas.mp3\r\n";
            const auto old = folder.getChildFile ("old.m3u");
            old.replaceWithData (latin, sizeof (latin) - 1);
            expectEquals (PlaylistIO::readM3u (old)[0].getFileName(), juce::String::fromUTF8 ("C\xc3\xa1rdenas.mp3"));
        }

        beginTest ("Traktor keys");
        {
            const auto key = PlaylistIO::traktorKey (temp ("k.mp3"));
            expect (key.endsWith ("/:k.mp3"));
            expect (PlaylistIO::fileFromTraktorKey (key) == temp ("k.mp3"));
           #if JUCE_WINDOWS
            expectEquals (PlaylistIO::traktorKey (juce::File ("D:\\Music\\House\\t.mp3")), juce::String ("D:/:Music/:House/:t.mp3"));
           #endif
            expect (PlaylistIO::fileFromTraktorKey ("D:/:Music/:House/:t.mp3").getFullPathName().endsWith ("t.mp3"));
        }

        beginTest ("Traktor NML round trip");
        {
            PlaylistTree root;
            root.name = "Set";
            root.folder = true;
            PlaylistTree list;
            list.name = "Opening";
            list.tracks = files ({ "one.mp3", "two.mp3" });
            root.children.push_back (list);

            std::vector<CollectionExporter::Track> tracks;
            for (const auto& f : list.tracks)
            {
                CollectionExporter::Track t;
                t.info.file = f;
                t.info.title = f.getFileNameWithoutExtension();
                t.info.bpm = 124.0;
                t.hotcues.fill (-1.0);
                tracks.push_back (t);
            }

            const auto nml = PlaylistIO::toTraktor (root, tracks);
            expectEquals (nml->getChildByName ("COLLECTION")->getIntAttribute ("ENTRIES"), 2);

            // Traktor's own lists are skipped.
            auto* subnodes = nml->getChildByName ("PLAYLISTS")->getChildByName ("NODE")->getChildByName ("SUBNODES");
            auto* loops = subnodes->createNewChildElement ("NODE");
            loops->setAttribute ("TYPE", "PLAYLIST");
            loops->setAttribute ("NAME", "_LOOPS");
            loops->createNewChildElement ("PLAYLIST");

            const auto back = PlaylistIO::readTraktor (*juce::parseXML (nml->toString()), "collection");
            expectEquals (back.name, juce::String ("collection"));
            expectEquals ((int) back.children.size(), 1);
            expectEquals (back.children[0].name, juce::String ("Set"));
            expect (back.children[0].folder);
            expectEquals (back.children[0].children[0].name, juce::String ("Opening"));
            expect (back.children[0].children[0].tracks == list.tracks);
        }

        beginTest ("History knows when each file was last played");
        {
            History history (db);
            const auto t0 = juce::Time (2040, 1, 1, 22, 0);
            history.beginSession (t0);
            TrackInfo t;
            t.file = temp ("played.mp3");
            history.recordPlay (t, 0, t0 + juce::RelativeTime::minutes (1));
            history.recordPlay (t, 1, t0 + juce::RelativeTime::minutes (9));
            const auto last = history.getLastPlayed();
            expectEquals (last.at (t.file.getFullPathName()), (t0 + juce::RelativeTime::minutes (9)).toMilliseconds());
        }

        beginTest ("The album tag is read");
        {
            const auto file = temp ("album.wav");
            file.getParentDirectory().createDirectory();
            file.deleteFile();
            {
                juce::WavAudioFormat wav;
                std::unique_ptr<juce::OutputStream> stream (file.createOutputStream().release());
                auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (44100.0)
                                                                                           .withNumChannels (1)
                                                                                           .withBitsPerSample (16));
                juce::AudioBuffer<float> buffer (1, 4410);
                buffer.clear();
                writer->writeFromAudioSampleBuffer (buffer, 0, buffer.getNumSamples());
            }
            {
                const auto path = file.getFullPathName();
               #if JUCE_WINDOWS
                TagLib::RIFF::WAV::File wav (path.toWideCharPointer());
               #else
                TagLib::RIFF::WAV::File wav (path.toRawUTF8());
               #endif
                wav.ID3v2Tag()->setAlbum (TagLib::String ("Tango 3.0", TagLib::String::UTF8));
                wav.save();
            }
            expectEquals (TagReader::read (file).album, juce::String ("Tango 3.0"));
        }

        temp ({}).deleteRecursively();
    }
};

static PlaylistTests playlistTests;

} // namespace bati
