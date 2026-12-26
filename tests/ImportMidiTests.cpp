#include <juce_audio_formats/juce_audio_formats.h>

#include "control/MidiMapping.h"
#include "library/CollectionExporter.h"
#include "library/CollectionImporter.h"
#include "library/Library.h"

namespace bati
{

class ImportMidiTests : public juce::UnitTest
{
public:
    ImportMidiTests() : juce::UnitTest ("Import and MIDI", "FluidoDJ") {}

    static std::unique_ptr<juce::XmlElement> xml (const char* text) { return juce::XmlDocument::parse (juce::String (text)); }

    void runTest() override
    {
        // Collections hold the paths of the system they were made on: drive letters on
        // Windows, paths from the root on macOS (and Linux).
       #if JUCE_WINDOWS
        const juce::String urlRoot ("file://localhost/C:/Music/"), fileRoot ("C:\\Music\\"), separator ("\\");
        const juce::String traktorVolume ("C:"), traktorDir ("/:Music/:House/:");
       #else
        const juce::String urlRoot ("file://localhost/Music/"), fileRoot ("/Music/"), separator ("/");
        const juce::String traktorVolume ("Macintosh HD"), traktorDir ("/:Music/:House/:");
       #endif

        beginTest ("File URLs");
        expectEquals (CollectionImporter::fileFromUrl (urlRoot + "My%20Song.mp3").getFullPathName(), fileRoot + "My Song.mp3");
       #if JUCE_WINDOWS
        expectEquals (CollectionImporter::fileFromUrl ("file:///D:/a/b.wav").getFullPathName(), juce::String ("D:\\a\\b.wav"));
       #else
        expectEquals (CollectionImporter::fileFromUrl ("file:///a/b.wav").getFullPathName(), juce::String ("/a/b.wav"));
       #endif

        beginTest ("iTunes");
        {
            auto root = xml ((R"(<plist version="1.0"><dict>
                <key>Major Version</key><integer>1</integer>
                <key>Tracks</key><dict>
                  <key>101</key><dict><key>Track ID</key><integer>101</integer><key>BPM</key><integer>124</integer>
                    <key>Location</key><string>)" + urlRoot + R"(a.mp3</string></dict>
                  <key>102</key><dict><key>Location</key><string>)" + urlRoot + R"(b.mp3</string></dict>
                </dict></dict></plist>)").toRawUTF8());
            CollectionImporter::Source source;
            expect (CollectionImporter::detect (*root, source) && source == CollectionImporter::Source::iTunes);
            const auto tracks = CollectionImporter::readITunes (*root);
            expectEquals ((int) tracks.size(), 2);
            if (tracks.size() != 2)
                return;
            expectEquals (tracks[0].file.getFullPathName(), fileRoot + "a.mp3");
            expectEquals (tracks[0].bpm, 124.0);
            expectEquals (tracks[1].bpm, 0.0);
        }

        beginTest ("Traktor");
        {
            auto root = xml ((R"(<NML VERSION="19"><COLLECTION ENTRIES="1">
                <ENTRY TITLE="x"><LOCATION DIR=")" + traktorDir + R"(" FILE="t.mp3" VOLUME=")" + traktorVolume + R"("></LOCATION>
                  <TEMPO BPM="127.998" BPM_QUALITY="100"></TEMPO><MUSICAL_KEY VALUE="21"></MUSICAL_KEY>
                  <CUE_V2 NAME="Beat Marker" TYPE="0" START="0"></CUE_V2>
                  <CUE_V2 NAME="AutoGrid" TYPE="4" START="152.4"></CUE_V2></ENTRY>
                </COLLECTION></NML>)").toRawUTF8());
            const auto tracks = CollectionImporter::readTraktor (*root);
            expectEquals ((int) tracks.size(), 1);
            if (tracks.size() != 1)
                return;
            expectEquals (tracks[0].file.getFullPathName(), fileRoot + "House" + separator + "t.mp3");
            expectWithinAbsoluteError (tracks[0].bpm, 127.998, 1e-9);
            expect (tracks[0].key == MusicalKey::fromPitchClass (9, false), "21 = A minor");
            expectWithinAbsoluteError (tracks[0].firstBeat, 0.1524, 1e-9);
        }

        beginTest ("Rekordbox");
        {
            auto root = xml ((R"(<DJ_PLAYLISTS Version="1.0.0"><COLLECTION Entries="1">
                <TRACK TrackID="1" Location=")" + urlRoot + R"(r%20b.wav" AverageBpm="122.00" Tonality="Fm">
                  <TEMPO Inizio="0.081" Bpm="122.00" Metro="4/4" Battito="1"/></TRACK>
                </COLLECTION></DJ_PLAYLISTS>)").toRawUTF8());
            const auto tracks = CollectionImporter::readRekordbox (*root);
            expectEquals ((int) tracks.size(), 1);
            if (tracks.size() != 1)
                return;
            expectEquals (tracks[0].file.getFullPathName(), fileRoot + "r b.wav");
            expectEquals (tracks[0].bpm, 122.0);
            expect (tracks[0].key == MusicalKey::fromPitchClass (5, false), "F minor");
            expectWithinAbsoluteError (tracks[0].firstBeat, 0.081, 1e-9);

            // A marker on beat 3 at 0.5 s: beat 1 was two beats before, so the grid's
            // first downbeat is one bar later than that (0.5 - 2 x 0.5 + 2 at 120 BPM).
            auto onThree = xml ((R"(<DJ_PLAYLISTS Version="1.0.0"><COLLECTION Entries="1">
                <TRACK TrackID="2" Location=")" + urlRoot + R"(three.wav" AverageBpm="120.00">
                  <TEMPO Inizio="0.5" Bpm="120.00" Metro="4/4" Battito="3"/></TRACK>
                </COLLECTION></DJ_PLAYLISTS>)").toRawUTF8());
            const auto three = CollectionImporter::readRekordbox (*onThree);
            if (three.size() == 1)
                expectWithinAbsoluteError (three[0].firstBeat, 1.5, 1e-9, "anchored on beat 1");
        }

        beginTest ("Rekordbox with several tempos");
        {
            const auto entry = [&] (const char* tempos)
            {
                return xml (("<DJ_PLAYLISTS><COLLECTION><TRACK Location=\"" + urlRoot + "live.mp3\" AverageBpm=\"110.00\" TotalTime=\"60\">"
                              + tempos + "</TRACK></COLLECTION></DJ_PLAYLISTS>").toRawUTF8());
            };

            // 40 beats at 120 from 0.5 s, then 100 BPM from a beat 3.
            const auto live = CollectionImporter::readRekordbox (*entry (
                "<TEMPO Inizio=\"0.500\" Bpm=\"120.00\" Metro=\"4/4\" Battito=\"1\"/>"
                "<TEMPO Inizio=\"20.500\" Bpm=\"100.00\" Metro=\"4/4\" Battito=\"3\"/>"));
            expectEquals ((int) live.size(), 1);
            expect (live[0].tempoMap.isVariable());
            expectWithinAbsoluteError (live[0].firstBeat, 0.5, 1e-6);
            expectWithinAbsoluteError (live[0].tempoMap.bpmAt (30.0), 100.0, 1e-6);
            expectEquals (live[0].tempoMap.beatInBar (40), 2);

            // The same tempo started again half way is still a fixed grid.
            const auto steady = CollectionImporter::readRekordbox (*entry (
                "<TEMPO Inizio=\"0.500\" Bpm=\"110.00\" Metro=\"4/4\" Battito=\"1\"/>"
                "<TEMPO Inizio=\"22.318\" Bpm=\"110.00\" Metro=\"4/4\" Battito=\"1\"/>"));
            expect (! steady[0].tempoMap.isVariable());
            expectWithinAbsoluteError (steady[0].bpm, 110.0, 1e-6);

            // Out and back.
            CollectionExporter::Track out;
            out.info.file = juce::File (fileRoot + "live.mp3");
            out.info.duration = 60.0;
            out.info.setGrid (live[0].tempoMap, 60.0);
            out.hotcues.fill (-1.0);
            const auto back = CollectionImporter::readRekordbox (*CollectionExporter::toRekordbox ({ out }));
            expect (back.size() == 1 && back[0].tempoMap == live[0].tempoMap);
        }

        beginTest ("Library import only fills what is missing");
        {
            const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("FluidoDJImportTest");
            folder.deleteRecursively();
            folder.createDirectory();
            const auto known = folder.getChildFile ("known.wav");
            const auto fresh = folder.getChildFile ("fresh.wav");

            for (auto f : { known, fresh })
            {
                juce::WavAudioFormat wav;
                std::unique_ptr<juce::OutputStream> out (f.createOutputStream().release());
                auto writer = wav.createWriterFor (out, juce::AudioFormatWriterOptions{}.withSampleRate (44100.0).withNumChannels (1));
                juce::AudioBuffer<float> silence (1, 4410);
                silence.clear();
                writer->writeFromAudioSampleBuffer (silence, 0, 4410);
            }

            Database db (":memory:");
            Library library (db);
            library.importTracksNow ({ { known, 0.0, {}, -1.0 } });
            library.applyAnalysis (known, 126.0, {}, 0.2);

            const std::vector<CollectionImporter::Track> list {
                { known, 128.0, MusicalKey::fromPitchClass (0, true), 0.5 },
                { fresh, 120.0, MusicalKey::fromPitchClass (9, false), 0.25 },
                { folder.getChildFile ("gone.mp3"), 130.0, {}, -1.0 } };

            const auto r = library.importTracksNow (list);
            expectEquals (r.added, 1);
            expectEquals (r.completed, 1, "the known track gets its key");
            expectEquals (r.missing, 1);

            const auto* k = library.findTrack (known);
            expect (k != nullptr);
            if (k != nullptr)
            {
                expectEquals (k->bpm, 126.0, "own BPM kept");
                expectEquals (k->firstBeat, 0.2, "own grid kept");
                expect (k->key == MusicalKey::fromPitchClass (0, true), "missing key filled");
            }

            const auto* f = library.findTrack (fresh);
            expect (f != nullptr);
            if (f != nullptr)
            {
                expectEquals (f->bpm, 120.0);
                expectEquals (f->firstBeat, 0.25);
            }

            folder.deleteRecursively();
        }

        beginTest ("MIDI mappings");
        {
            MidiMap map;
            MidiMapping play;
            play.device = "Ctrl";
            play.channel = 1;
            play.isNote = true;
            play.number = 36;
            play.target = { "deck.play", 0 };
            map.set (play);

            MidiMapping volume;
            volume.device = "Ctrl";
            volume.channel = 1;
            volume.isNote = false;
            volume.number = 7;
            volume.mode = MidiMapping::Mode::absolute;
            volume.target = { "mixer.volume", 1 };
            map.set (volume);

            expectEquals ((int) map.findForMessage ("Ctrl", juce::MidiMessage::noteOn (1, 36, (juce::uint8) 100)).size(), 1);
            expectEquals ((int) map.findForMessage ("Ctrl", juce::MidiMessage::noteOn (2, 36, (juce::uint8) 100)).size(), 0, "other channel");
            expectEquals ((int) map.findForMessage ("Other", juce::MidiMessage::noteOn (1, 36, (juce::uint8) 100)).size(), 0, "other device");
            expectEquals ((int) map.findForMessage ("Ctrl", juce::MidiMessage::controllerEvent (1, 7, 64)).size(), 1);

            auto replaced = play;
            replaced.number = 37;
            map.set (replaced);
            expectEquals ((int) map.getMappings().size(), 2, "a target has one control");

            MidiMap loaded;
            loaded.fromXml (*map.toXml());
            expectEquals ((int) loaded.getMappings().size(), 2);
            expect (loaded.findForTarget ({ "mixer.volume", 1 })->mode == MidiMapping::Mode::absolute);
            expectEquals (loaded.findForTarget ({ "deck.play", 0 })->number, 37);

            expect (MidiTarget::fromString ("fx.wet@1") == MidiTarget { "fx.wet", 1 });
            expect (MidiTarget::fromString ("global.record") == MidiTarget { "global.record", -1 });
            expect (MidiParams::isParameter ("deck.tempo") && ! MidiParams::isParameter ("deck.play"));
        }

        beginTest ("Export to Traktor and Rekordbox, and import back");
        {
            const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("FluidoDJExport");
            dir.deleteRecursively();
            dir.createDirectory();

            CollectionExporter::Track local;
            local.info.file = dir.getChildFile ("Tango Electr" + juce::String (juce::CharPointer_UTF8 ("\xc3\xb3")) + "nico")
                                 .getChildFile ("Sin Rumbo & Co #1.mp3");
            local.info.artist = "Otros Aires";
            local.info.title = "Sin Rumbo";
            local.info.genre = "Tango";
            local.info.bpm = 124.5;
            local.info.firstBeat = 0.256;
            local.info.key = MusicalKey::parse ("8A");
            local.hotcues.fill (-1.0);
            local.hotcues[0] = 1.5;
            local.hotcues[3] = 62.25;

            CollectionExporter::Track bare;
            bare.info.file = dir.getChildFile ("no tags.wav");
            bare.hotcues.fill (-1.0);

            CollectionExporter::Track streamed = bare;
            streamed.info.source = "Audius";

            const std::vector<CollectionExporter::Track> tracks { local, bare, streamed };

            expectEquals (CollectionExporter::pitchClassOf (MusicalKey::parse ("Am")), 9);
            expectEquals (CollectionExporter::pitchClassOf (MusicalKey::parse ("F#")), 6);
            expectEquals (CollectionExporter::pitchClassOf ({}), -1);
            expectEquals (CollectionExporter::fileToUrl (dir.getChildFile ("a b.mp3")).fromFirstOccurrenceOf ("FluidoDJExport", true, false),
                          juce::String ("FluidoDJExport/a%20b.mp3"));

            for (const auto format : { CollectionExporter::Format::traktor, CollectionExporter::Format::rekordbox })
            {
                const auto file = dir.getChildFile (format == CollectionExporter::Format::traktor ? "collection.nml" : "rekordbox.xml");
                expectEquals (CollectionExporter::write (tracks, format, file), 2, "streamed tracks are left out");

                CollectionImporter::Source source;
                juce::String error;
                const auto back = CollectionImporter::read (file, source, error);
                expect (error.isEmpty(), error);
                expect (source == (format == CollectionExporter::Format::traktor ? CollectionImporter::Source::traktor
                                                                                 : CollectionImporter::Source::rekordbox));
                expectEquals ((int) back.size(), 2);

                if (back.size() == 2)
                {
                    expectEquals (back[0].file.getFullPathName(), local.info.file.getFullPathName());
                    expectWithinAbsoluteError (back[0].bpm, 124.5, 0.01);
                    expect (back[0].key == local.info.key, back[0].key.toCamelot());
                    expectWithinAbsoluteError (back[0].firstBeat, 0.256, 0.001);
                    expectEquals (back[1].file.getFullPathName(), bare.info.file.getFullPathName());
                    expect (back[1].bpm <= 0.0 && ! back[1].key.isValid() && back[1].firstBeat < 0.0);
                }

                const auto root = juce::XmlDocument::parse (file);
                expect (root != nullptr);
                if (root != nullptr)
                {
                    const auto text = root->toString();
                    expect (text.contains (format == CollectionExporter::Format::traktor ? "HOTCUE=\"3\"" : "Num=\"3\""), "hotcues are kept");
                    expect (text.contains ("Otros Aires"));
                }
            }

            dir.deleteRecursively();
        }

        beginTest ("Knob or encoder");
        expect (MidiMapping::detectContinuousMode ({ 60, 61, 62, 63 }) == MidiMapping::Mode::absolute);
        expect (MidiMapping::detectContinuousMode ({ 1, 1, 1, 2 }) == MidiMapping::Mode::relative);
        expect (MidiMapping::detectContinuousMode ({ 127, 127, 127 }) == MidiMapping::Mode::relative);
        expectEquals (MidiMapping::relativeSteps (1), 1);
        expectEquals (MidiMapping::relativeSteps (127), -1);
    }
};

static ImportMidiTests importMidiTests;

} // namespace bati
