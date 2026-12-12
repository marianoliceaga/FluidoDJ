#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_events/juce_events.h>

#include "library/History.h"
#include "library/Library.h"
#include "library/MusicalKey.h"
#include "library/TagReader.h"

#include <flacfile.h>
#include <id3v2tag.h>
#include <tpropertymap.h>
#include <wavfile.h>
#include <xiphcomment.h>

namespace bati
{

namespace
{
    TagLib::String tl (const juce::String& s) { return TagLib::String (s.toRawUTF8(), TagLib::String::UTF8); }

    /** The path as TagLib takes it; it points into the string, which must outlive it. */
    auto tlPath (const juce::String& path)
    {
       #if JUCE_WINDOWS
        return path.toWideCharPointer();
       #else
        return path.toRawUTF8();
       #endif
    }

    /** Writes a short silent audio file in the format given by the extension. */
    void writeSilence (const juce::File& file)
    {
        file.deleteFile();
        std::unique_ptr<juce::AudioFormat> format;
        if (file.hasFileExtension ("flac")) format = std::make_unique<juce::FlacAudioFormat>();
        else                                format = std::make_unique<juce::WavAudioFormat>();

        std::unique_ptr<juce::OutputStream> stream (file.createOutputStream().release());
        const auto options = juce::AudioFormatWriterOptions{}.withSampleRate (44100.0)
                                                              .withNumChannels (2)
                                                              .withBitsPerSample (16);
        auto writer = format->createWriterFor (stream, options);

        juce::AudioBuffer<float> buffer (2, 44100);
        buffer.clear();
        writer->writeFromAudioSampleBuffer (buffer, 0, buffer.getNumSamples());
    }

    void writeTaggedWav (const juce::File& file, const juce::String& artist, const juce::String& title,
                         const juce::String& bpm, const juce::String& key)
    {
        writeSilence (file);
        const auto path = file.getFullPathName();
        TagLib::RIFF::WAV::File wav (tlPath (path));
        auto* tag = wav.ID3v2Tag();
        tag->setArtist (tl (artist));
        tag->setTitle (tl (title));
        auto props = tag->properties();
        props.replace ("BPM", TagLib::StringList (tl (bpm)));
        props.replace ("INITIALKEY", TagLib::StringList (tl (key)));
        tag->setProperties (props);
        wav.save();
    }

    void writeTaggedFlac (const juce::File& file, const juce::String& artist, const juce::String& title,
                          const juce::String& bpm, const juce::String& key)
    {
        writeSilence (file);
        const auto path = file.getFullPathName();
        TagLib::FLAC::File flac (tlPath (path));
        auto* xiph = flac.xiphComment (true);
        xiph->addField ("ARTIST", tl (artist));
        xiph->addField ("TITLE", tl (title));
        xiph->addField ("BPM", tl (bpm));
        xiph->addField ("INITIALKEY", tl (key));
        flac.save();
    }

    /** Lets background scans deliver their results to the message thread. */
    void waitForScan (Library& library, int timeoutMs = 10000)
    {
        const auto end = juce::Time::getMillisecondCounter() + (juce::uint32) timeoutMs;
        do
            juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
        while (library.isScanning() && juce::Time::getMillisecondCounter() < end);
    }
}

class MusicalKeyTests : public juce::UnitTest
{
public:
    MusicalKeyTests() : juce::UnitTest ("MusicalKey", "FluidoDJ") {}

    void runTest() override
    {
        const MusicalKey aMinor { 8, false }, cMajor { 8, true };

        beginTest ("Parse Camelot, Open Key and musical names");
        expect (MusicalKey::parse ("8A") == aMinor);
        expect (MusicalKey::parse ("08a") == aMinor);
        expect (MusicalKey::parse ("8B") == cMajor);
        expect (MusicalKey::parse ("1m") == aMinor, "Open Key 1m = A minor");
        expect (MusicalKey::parse ("1d") == cMajor, "Open Key 1d = C major");
        expect (MusicalKey::parse ("Am") == aMinor);
        expect (MusicalKey::parse ("A minor") == aMinor);
        expect (MusicalKey::parse ("Amin") == aMinor);
        expect (MusicalKey::parse ("C") == cMajor);
        expect (MusicalKey::parse ("C major") == cMajor);
        expect (MusicalKey::parse ("Bbm") == MusicalKey { 3, false });
        expect (MusicalKey::parse ("A#m") == MusicalKey { 3, false }, "enharmonic");
        expect (MusicalKey::parse ("F#") == MusicalKey { 2, true });
        expect (MusicalKey::parse ("Gb") == MusicalKey { 2, true });
        expect (MusicalKey::parse ("Ebmin") == MusicalKey { 2, false });
        expect (! MusicalKey::parse ("").isValid());
        expect (! MusicalKey::parse ("13A").isValid());
        expect (! MusicalKey::parse ("Hm").isValid());
        expect (! MusicalKey::parse ("o").isValid());

        beginTest ("Every key round-trips through every notation");
        for (int n = 1; n <= 12; ++n)
            for (auto major : { false, true })
                for (auto notation : { KeyNotation::camelot, KeyNotation::openKey, KeyNotation::musical })
                {
                    const MusicalKey key { n, major };
                    expect (MusicalKey::parse (key.toString (notation)) == key, key.toString (notation));
                }

        beginTest ("Display");
        expectEquals (aMinor.toString (KeyNotation::openKey), juce::String ("1m"));
        expectEquals (cMajor.toString (KeyNotation::openKey), juce::String ("1d"));
        expectEquals (MusicalKey { 12, false }.toString (KeyNotation::openKey), juce::String ("5m"));
        expectEquals (aMinor.toString (KeyNotation::musical), juce::String ("Am"));

        beginTest ("Compatibility: same, ±1, relative");
        expect (aMinor.isCompatibleWith (aMinor));
        expect (aMinor.isCompatibleWith ({ 7, false }));
        expect (aMinor.isCompatibleWith ({ 9, false }));
        expect (aMinor.isCompatibleWith (cMajor));
        expect (MusicalKey { 12, false }.isCompatibleWith ({ 1, false }), "wraps around 12 -> 1");
        expect (! aMinor.isCompatibleWith ({ 10, false }));
        expect (! aMinor.isCompatibleWith ({ 9, true }));
        expect (! aMinor.isCompatibleWith ({}));
    }
};

class TagReaderTests : public juce::UnitTest
{
public:
    TagReaderTests() : juce::UnitTest ("TagReader", "FluidoDJ") {}

    void runTest() override
    {
        const auto dir = juce::File::createTempFile ("fluidodj-tags");
        dir.createDirectory();

        beginTest ("ID3 tags in a WAV file");
        {
            const auto wav = dir.getChildFile ("track.wav");
            writeTaggedWav (wav, juce::String::fromUTF8 ("Berg Ja\xc3\xa4r"), "142", "128.00", "Fm");
            const auto info = TagReader::read (wav);
            expectEquals (info.artist, juce::String::fromUTF8 ("Berg Ja\xc3\xa4r"));
            expectEquals (info.title, juce::String ("142"));
            expectWithinAbsoluteError (info.bpm, 128.0, 0.001);
            expect (info.key == MusicalKey { 4, false }, "Fm = 4A");
            expectWithinAbsoluteError (info.duration, 1.0, 0.05);
        }

        beginTest ("Vorbis comments in a FLAC file");
        {
            const auto flac = dir.getChildFile ("track.flac");
            writeTaggedFlac (flac, "DVS1", "Ecks", "131,5", "10A");
            const auto info = TagReader::read (flac);
            expectEquals (info.artist, juce::String ("DVS1"));
            expectEquals (info.title, juce::String ("Ecks"));
            expectWithinAbsoluteError (info.bpm, 131.5, 0.001, "comma decimal");
            expect (info.key == MusicalKey { 10, false });
        }

        beginTest ("Writing analysed BPM and key");
        for (auto fileName : { "write.wav", "write.flac" })
        {
            const auto file = dir.getChildFile (fileName);
            if (file.hasFileExtension ("flac"))
                writeTaggedFlac (file, "Artist", "Title", "", "");
            else
                writeTaggedWav (file, "Artist", "Title", "", "");

            expect (TagReader::writeTags (file, 133.0, MusicalKey { 4, false }), fileName);
            auto info = TagReader::read (file);
            expectWithinAbsoluteError (info.bpm, 133.0, 0.001, fileName);
            expect (info.key == MusicalKey { 4, false }, fileName);
            expectEquals (info.artist, juce::String ("Artist"), "other tags are kept");

            expect (TagReader::writeTags (file, 126.45, MusicalKey { 11, true }));
            info = TagReader::read (file);
            expectWithinAbsoluteError (info.bpm, 126.45, 0.001, "decimals kept when needed");
            expect (info.key == MusicalKey { 11, true });

            expect (TagReader::writeTags (file, 0.0, {}, juce::String::fromUTF8 ("Reggaet\xc3\xb3n")));
            info = TagReader::read (file);
            expectEquals (info.genre, juce::String::fromUTF8 ("Reggaet\xc3\xb3n"), fileName);
            expectWithinAbsoluteError (info.bpm, 126.45, 0.001, "an empty value leaves the tag as it is");

            expect (TagReader::writeTags (file, 127.0, {}));
            expectEquals (TagReader::read (file).genre, juce::String::fromUTF8 ("Reggaet\xc3\xb3n"), "genre kept");

            // The beat grid: exact tempo and first downbeat, in FluidoDJ's own field.
            expect (TagReader::writeTags (file, 126.987, {}, {}, 126.987, 0.4321), fileName);
            info = TagReader::read (file);
            expectWithinAbsoluteError (info.bpm, 126.987, 1e-6, "the exact tempo comes back from the grid");
            expectWithinAbsoluteError (info.firstBeat, 0.4321, 1e-6, fileName);
            expectEquals (info.genre, juce::String::fromUTF8 ("Reggaet\xc3\xb3n"), "other tags are kept");

            // Another program changed the BPM: the grid no longer fits and is ignored.
            expect (TagReader::writeTags (file, 140.0, {}));
            info = TagReader::read (file);
            expectWithinAbsoluteError (info.bpm, 140.0, 1e-6);
            expectEquals (info.firstBeat, -1.0, "stale grid ignored");
        }

        beginTest ("Missing tags and unreadable files");
        {
            const auto plain = dir.getChildFile ("no tags.wav");
            writeSilence (plain);
            const auto info = TagReader::read (plain);
            expect (info.artist.isEmpty() && info.title.isEmpty() && info.bpm == 0.0 && ! info.key.isValid());
            expectEquals (info.getTitleOrFileName(), juce::String ("no tags"));

            const auto junk = dir.getChildFile ("junk.mp3");
            junk.replaceWithText ("not audio");
            expect (TagReader::read (junk).title.isEmpty(), "does not throw");
        }

        beginTest ("Folder name is the file's own folder");
        {
            TrackInfo local;
            local.file = dir.getChildFile ("___TangoElectronico").getChildFile ("__Otros Aires").getChildFile ("Sin Rumbo.mp3");
            expectEquals (local.getFolderName(), juce::String ("__Otros Aires"));

            TrackInfo streamed = local;
            streamed.source = "Audius";
            expect (streamed.getFolderName().isEmpty(), "streamed tracks have no folder");
            expect (streamed.getFolderPathNames().isEmpty(), "streamed tracks have no folders");
        }

        beginTest ("Search folder names: every ancestor except the drive root");
        {
            expectEquals (TrackInfo::folderNamesBelowRoot ("D:\\Music\\___TangoElectronico\\__Otros Aires"),
                          juce::String ("Music ___TangoElectronico __Otros Aires"));
            expectEquals (TrackInfo::folderNamesBelowRoot ("D:\\"), juce::String());
            expectEquals (TrackInfo::folderNamesBelowRoot ("D:"), juce::String());
            expectEquals (TrackInfo::folderNamesBelowRoot ("\\\\nas\\musica\\House\\2024"), juce::String ("House 2024"));
            expectEquals (TrackInfo::folderNamesBelowRoot ("/home/dj/Music"), juce::String ("home dj Music"));

            TrackInfo local;
            local.file = dir.getChildFile ("Techno").getChildFile ("Dark").getChildFile ("a.mp3");
            const auto names = local.getFolderPathNames();
            expect (names.endsWith ("Techno Dark"), names);
            expect (names.contains (dir.getFileName()), "includes higher folders");
        }

        dir.deleteRecursively();
    }
};

class LibraryScanTests : public juce::UnitTest
{
public:
    LibraryScanTests() : juce::UnitTest ("Library", "FluidoDJ") {}

    void runTest() override
    {
        const auto dir = juce::File::createTempFile ("fluidodj-library");
        dir.getChildFile ("sub").createDirectory();
        writeTaggedWav (dir.getChildFile ("a.wav"), "Artist A", "Title A", "125", "8A");
        writeTaggedWav (dir.getChildFile ("sub").getChildFile ("b.wav"), "Artist B", "Title B", "130", "9A");
        dir.getChildFile ("notes.txt").replaceWithText ("ignored");

        const auto dbFile = dir.getSiblingFile ("fluidodj-test.db");
        dbFile.deleteFile();

        {
            Database db (dbFile.getFullPathName());

            beginTest ("Scan adds tracks from folders and subfolders");
            Library library (db);
            library.addFolder (dir);
            waitForScan (library);
            expectEquals ((int) library.getTracks().size(), 2);

            const auto* b = library.findTrack (dir.getChildFile ("sub").getChildFile ("b.wav"));
            expect (b != nullptr);
            if (b != nullptr)
            {
                expectEquals (b->artist, juce::String ("Artist B"));
                expect (b->key == MusicalKey { 9, false });
            }

            beginTest ("Rescan picks up deleted and changed files");
            dir.getChildFile ("a.wav").deleteFile();
            writeTaggedWav (dir.getChildFile ("sub").getChildFile ("b.wav"), "Artist B", "New title", "130", "9A");
            dir.getChildFile ("sub").getChildFile ("b.wav").setLastModificationTime (juce::Time::getCurrentTime() + juce::RelativeTime::minutes (1));
            library.rescan();
            waitForScan (library);
            expectEquals ((int) library.getTracks().size(), 1);
            expectEquals (library.getTracks().front().title, juce::String ("New title"));
        }

        beginTest ("The collection is kept in the database");
        {
            Database db (dbFile.getFullPathName());
            Library reopened (db);
            expectEquals ((int) reopened.getTracks().size(), 1);
            expectEquals (reopened.getFolders().size(), 1);

            beginTest ("Removing a folder removes its tracks");
            reopened.removeFolder (dir);
            expectEquals ((int) reopened.getTracks().size(), 0);
        }

        dbFile.deleteFile();
        dbFile.getSiblingFile (dbFile.getFileName() + "-wal").deleteFile();
        dbFile.getSiblingFile (dbFile.getFileName() + "-shm").deleteFile();
        dir.deleteRecursively();
    }
};

class LibraryRemoveTests : public juce::UnitTest
{
public:
    LibraryRemoveTests() : juce::UnitTest ("Library: removing tracks", "FluidoDJ") {}

    void runTest() override
    {
        const auto dir = juce::File::createTempFile ("fluidodj-remove");
        dir.createDirectory();
        const auto a = dir.getChildFile ("a.wav"), b = dir.getChildFile ("b.wav"), c = dir.getChildFile ("c.wav");
        writeTaggedWav (a, "Artist A", "Title A", "125", "8A");
        writeTaggedWav (b, "Artist B", "Title B", "130", "9A");
        writeTaggedWav (c, "Artist C", "Title C", "128", "10A");

        const auto dbFile = dir.getSiblingFile ("fluidodj-remove-test.db");
        dbFile.deleteFile();

        {
            Database db (dbFile.getFullPathName());
            Library library (db);
            library.addFolder (dir);
            waitForScan (library);
            expectEquals ((int) library.getTracks().size(), 3);

            std::array<double, 8> cues;
            cues.fill (-1.0);
            cues[0] = 12.5;
            library.setHotcues (a, cues);

            beginTest ("Removed tracks leave the collection, not the disk, and lose their hotcues");
            expectEquals (library.removeTracks ({ a, b }), 2);
            expectEquals ((int) library.getTracks().size(), 1);
            expect (library.findTrack (a) == nullptr);
            expect (library.isRemoved (a) && library.isRemoved (b) && ! library.isRemoved (c));
            expectEquals (library.getRemovedCount(), 2);
            expect (a.existsAsFile() && b.existsAsFile());
            expectEquals (library.getHotcues (a)[0], -1.0);

            beginTest ("A rescan does not bring them back");
            library.rescan();
            waitForScan (library);
            expectEquals ((int) library.getTracks().size(), 1);

            beginTest ("A changed file stays removed");
            writeTaggedWav (b, "Artist B", "New title", "130", "9A");
            b.setLastModificationTime (juce::Time::getCurrentTime() + juce::RelativeTime::minutes (1));
            library.rescan();
            waitForScan (library);
            expect (library.findTrack (b) == nullptr);

            beginTest ("An import does not bring them back");
            CollectionImporter::Track imported;
            imported.file = a;
            imported.bpm = 125.0;
            expectEquals (library.importTracksNow ({ imported }).added, 0);
            expect (library.findTrack (a) == nullptr);
        }

        beginTest ("They stay removed after reopening");
        {
            Database db (dbFile.getFullPathName());
            Library library (db);
            expectEquals ((int) library.getTracks().size(), 1);
            expectEquals (library.getRemovedCount(), 2);
            library.rescan();
            waitForScan (library);
            expectEquals ((int) library.getTracks().size(), 1);

            beginTest ("A removed file deleted from disk is forgotten");
            a.deleteFile();
            library.rescan();
            waitForScan (library);
            expectEquals (library.getRemovedCount(), 1);

            beginTest ("Restore brings back every removed track");
            library.restoreRemovedTracks();
            waitForScan (library);
            expectEquals (library.getRemovedCount(), 0);
            expectEquals ((int) library.getTracks().size(), 2);
            const auto* restored = library.findTrack (b);
            expect (restored != nullptr);
            if (restored != nullptr)
                expectEquals (restored->title, juce::String ("New title"));
        }

        dbFile.deleteFile();
        dbFile.getSiblingFile (dbFile.getFileName() + "-wal").deleteFile();
        dbFile.getSiblingFile (dbFile.getFileName() + "-shm").deleteFile();
        dir.deleteRecursively();
    }
};

static LibraryRemoveTests libraryRemoveTests;

class LibraryLinkTests : public juce::UnitTest
{
public:
    LibraryLinkTests() : juce::UnitTest ("Library links", "FluidoDJ") {}

    void runTest() override
    {
        const auto root = juce::File::createTempFile ("fluidodj-links");
        const auto music = root.getChildFile ("music");
        const auto elsewhere = root.getChildFile ("elsewhere");
        music.createDirectory();
        elsewhere.getChildFile ("deep").createDirectory();
        writeTaggedWav (music.getChildFile ("a.wav"), "Artist A", "Title A", "125", "8A");
        writeTaggedWav (elsewhere.getChildFile ("deep").getChildFile ("b.wav"), "Artist B", "Title B", "130", "9A");

        bool linked = false;
       #if JUCE_WINDOWS
        // A shortcut (.lnk) to the other folder, and one back to the music folder (a loop).
        linked = elsewhere.createShortcut ("Elsewhere", music.getChildFile ("Elsewhere.lnk"))
              && music.createShortcut ("Music", elsewhere.getChildFile ("Music.lnk"));
       #else
        // A symbolic link to the other folder, and one back to the music folder (a loop).
        linked = elsewhere.createSymbolicLink (music.getChildFile ("elsewhere"), true)
              && music.createSymbolicLink (elsewhere.getChildFile ("music"), true);
       #endif
        expect (linked);

        beginTest ("The walk follows links into other folders and subfolders, once");
        {
            juce::StringArray names;
            Library::forEachAudioFile ({ music }, [&] (const juce::File& f, const juce::File& musicFolder,
                                                     juce::int64, juce::int64)
            {
                names.add (f.getFileName());
                expect (musicFolder == music);
                return true;
            });
            names.sort (true);
            expectEquals (names.joinIntoString (","), juce::String ("a.wav,b.wav"));
        }

        const auto dbFile = root.getSiblingFile ("fluidodj-links-test.db");
        dbFile.deleteFile();
        {
            Database db (dbFile.getFullPathName());
            Library library (db);

            beginTest ("Tracks reached through a link stay after a rescan");
            library.addFolder (music);
            waitForScan (library);
            expectEquals ((int) library.getTracks().size(), 2);
            library.rescan();
            waitForScan (library);
            expectEquals ((int) library.getTracks().size(), 2);

            beginTest ("Removing the music folder removes the linked tracks too");
            library.removeFolder (music);
            expectEquals ((int) library.getTracks().size(), 0);
        }

        dbFile.deleteFile();
        dbFile.getSiblingFile (dbFile.getFileName() + "-wal").deleteFile();
        dbFile.getSiblingFile (dbFile.getFileName() + "-shm").deleteFile();
        root.deleteRecursively (false);
    }
};

static LibraryLinkTests libraryLinkTests;

class HistoryTests : public juce::UnitTest
{
public:
    HistoryTests() : juce::UnitTest ("History", "FluidoDJ") {}

    void runTest() override
    {
        Database db (":memory:");
        const auto t0 = juce::Time (2040, 10, 8, 22, 0); // in the future, so the real clock never interferes

        TrackInfo track;
        track.file   = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("x.mp3");
        track.artist = "DVS1";
        track.title  = "Ecks, \"live\"";

        beginTest ("Plays are recorded in the current session");
        {
            History history (db);
            history.beginSession (t0);
            expect (! history.wasPlayedThisSession (track.file));
            history.recordPlay (track, 1, t0 + juce::RelativeTime::minutes (5));
            expect (history.wasPlayedThisSession (track.file));

            const auto sessions = history.getSessions();
            expectEquals ((int) sessions.size(), 1);
            expectEquals (sessions[0].numPlays, 1);

            const auto plays = history.getPlays (history.getCurrentSession());
            expectEquals ((int) plays.size(), 1);
            expectEquals (plays[0].deck, 1);
            expectEquals (plays[0].artist, juce::String ("DVS1"));
        }

        beginTest ("Reopening within an hour continues the session");
        juce::int64 first = 0;
        {
            History history (db);
            history.beginSession (t0 + juce::RelativeTime::minutes (40));
            first = history.getCurrentSession();
            expect (history.wasPlayedThisSession (track.file), "played marks are restored");
            expectEquals ((int) history.getSessions().size(), 1);
        }

        beginTest ("Reopening later starts a new session");
        {
            History history (db);
            history.beginSession (t0 + juce::RelativeTime::hours (3));
            expect (history.getCurrentSession() != first);
            expect (! history.wasPlayedThisSession (track.file));
            expectEquals ((int) history.getSessions().size(), 2, "the new (empty) current one is listed too");
        }

        beginTest ("Export");
        {
            History history (db);
            const auto plays = history.getPlays (first);
            const auto text = History::toText (plays, t0);
            expect (text.contains ("01. 22:05  DVS1 - Ecks, \"live\""), text);

            const auto csv = History::toCsv (plays);
            expect (csv.startsWith ("Number,Time,Deck,Artist,Title,File"));
            expect (csv.contains ("\"Ecks, \"\"live\"\"\""), "commas and quotes are escaped");
            expect (csv.contains (",B,"), "deck letter");
        }
    }
};

static MusicalKeyTests musicalKeyTests;
static TagReaderTests tagReaderTests;
static LibraryScanTests libraryScanTests;
static HistoryTests historyTests;

} // namespace bati
