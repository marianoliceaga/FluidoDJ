#include "library/CollectionExporter.h"

namespace bati::CollectionExporter
{

namespace
{
    bool isLocal (const Track& t) { return ! t.info.isStreamed() && t.info.file != juce::File(); }

    juce::String number (double value, int decimals) { return juce::String (value, decimals); }
}

int pitchClassOf (const MusicalKey& key)
{
    if (key.isValid())
        for (int p = 0; p < 12; ++p)
            if (MusicalKey::fromPitchClass (p, key.major) == key)
                return p;

    return -1;
}

juce::String fileToUrl (const juce::File& file)
{
    auto path = file.getFullPathName().replaceCharacter ('\\', '/');

    if (! path.startsWithChar ('/'))
        path = "/" + path; // "C:/Music" -> "/C:/Music"

    // Percent-encode everything but unreserved characters, '/' and ':' (UTF-8 bytes).
    juce::String encoded;
    const juce::MemoryBlock utf8 (path.toRawUTF8(), path.getNumBytesAsUTF8());

    for (size_t i = 0; i < utf8.getSize(); ++i)
    {
        const auto c = (unsigned char) utf8[i];

        if (juce::CharacterFunctions::isLetterOrDigit ((char) c) && c < 128)
            encoded << (char) c;
        else if (juce::String ("-_.~/:").containsChar ((juce::juce_wchar) c))
            encoded << (char) c;
        else
            encoded << "%" << juce::String::toHexString ((int) c).paddedLeft ('0', 2).toUpperCase();
    }

    return "file://localhost" + encoded;
}

//==============================================================================
std::unique_ptr<juce::XmlElement> toTraktor (const std::vector<Track>& tracks)
{
    auto nml = std::make_unique<juce::XmlElement> ("NML");
    nml->setAttribute ("VERSION", 19);

    auto* head = nml->createNewChildElement ("HEAD");
    head->setAttribute ("COMPANY", "www.native-instruments.com");
    head->setAttribute ("PROGRAM", "Traktor");

    auto* collection = nml->createNewChildElement ("COLLECTION");
    int count = 0;

    for (const auto& t : tracks)
    {
        if (! isLocal (t))
            continue;

        const auto& info = t.info;
        auto* entry = collection->createNewChildElement ("ENTRY");
        entry->setAttribute ("TITLE", info.getTitleOrFileName());
        if (info.artist.isNotEmpty())
            entry->setAttribute ("ARTIST", info.artist);

        // VOLUME="D:" DIR="/:Music/:House/:" FILE="track.mp3"
        auto folder = info.file.getParentDirectory().getFullPathName().replaceCharacter ('\\', '/');
        juce::String volume;

        if (folder.length() >= 2 && folder[1] == ':')
        {
            volume = folder.substring (0, 2);
            folder = folder.substring (2);
        }

        juce::StringArray parts;
        parts.addTokens (folder, "/", {});
        parts.removeEmptyStrings();

        auto* location = entry->createNewChildElement ("LOCATION");
        location->setAttribute ("DIR", "/:" + parts.joinIntoString ("/:") + (parts.isEmpty() ? "" : "/:"));
        location->setAttribute ("FILE", info.file.getFileName());
        location->setAttribute ("VOLUME", volume);
        location->setAttribute ("VOLUMEID", volume);

        auto* infoElement = entry->createNewChildElement ("INFO");
        if (info.genre.isNotEmpty())
            infoElement->setAttribute ("GENRE", info.genre);
        if (info.duration > 0.0)
            infoElement->setAttribute ("PLAYTIME", juce::roundToInt (info.duration));
        if (info.key.isValid())
            infoElement->setAttribute ("KEY", info.key.toString (KeyNotation::musical));

        if (info.bpm > 0.0)
        {
            auto* tempo = entry->createNewChildElement ("TEMPO");
            tempo->setAttribute ("BPM", number (info.bpm, 6));
            tempo->setAttribute ("BPM_QUALITY", "100.000000");
        }

        // MUSICAL_KEY VALUE: 0-11 = C..B major, 12-23 = C..B minor.
        if (const auto pitch = pitchClassOf (info.key); pitch >= 0)
            entry->createNewChildElement ("MUSICAL_KEY")->setAttribute ("VALUE", pitch + (info.key.major ? 0 : 12));

        auto addCue = [entry] (const juce::String& name, int type, double seconds, int hotcue)
        {
            auto* cue = entry->createNewChildElement ("CUE_V2");
            cue->setAttribute ("NAME", name);
            cue->setAttribute ("DISPL_ORDER", 0);
            cue->setAttribute ("TYPE", type);
            cue->setAttribute ("START", number (seconds * 1000.0, 6)); // milliseconds
            cue->setAttribute ("LEN", "0.000000");
            cue->setAttribute ("REPEATS", -1);
            cue->setAttribute ("HOTCUE", hotcue);
        };

        // How Traktor 4 stores its flexible grids is not documented, so a tempo that varies
        // goes out as its average and first downbeat.
        //
        // Grid marker (TYPE 4) on no hotcue button, then the hotcues (TYPE 0).
        if (info.firstBeat >= 0.0 && info.bpm > 0.0)
            addCue ("AutoGrid", 4, info.firstBeat, -1);

        for (int slot = 0; slot < (int) t.hotcues.size(); ++slot)
            if (t.hotcues[(size_t) slot] >= 0.0)
                addCue ("n.n.", 0, t.hotcues[(size_t) slot], slot);

        ++count;
    }

    collection->setAttribute ("ENTRIES", count);

    auto* root = nml->createNewChildElement ("PLAYLISTS")->createNewChildElement ("NODE");
    root->setAttribute ("TYPE", "FOLDER");
    root->setAttribute ("NAME", "$ROOT");
    root->createNewChildElement ("SUBNODES")->setAttribute ("COUNT", 0);

    return nml;
}

//==============================================================================
std::unique_ptr<juce::XmlElement> toRekordbox (const std::vector<Track>& tracks)
{
    auto root = std::make_unique<juce::XmlElement> ("DJ_PLAYLISTS");
    root->setAttribute ("Version", "1.0.0");

    auto* product = root->createNewChildElement ("PRODUCT");
    product->setAttribute ("Name", "FluidoDJ");
    product->setAttribute ("Version",
                          #ifdef JUCE_APPLICATION_VERSION_STRING
                           JUCE_APPLICATION_VERSION_STRING
                          #else
                           ""
                          #endif
                          );
    product->setAttribute ("Company", "ideapixel");

    auto* collection = root->createNewChildElement ("COLLECTION");
    int count = 0;

    for (const auto& t : tracks)
    {
        if (! isLocal (t))
            continue;

        const auto& info = t.info;
        auto* track = collection->createNewChildElement ("TRACK");
        track->setAttribute ("TrackID", ++count);
        track->setAttribute ("Name", info.getTitleOrFileName());
        track->setAttribute ("Artist", info.artist);
        track->setAttribute ("Genre", info.genre);
        track->setAttribute ("Kind", info.file.getFileExtension().trimCharactersAtStart (".").toUpperCase() + " File");
        track->setAttribute ("Size", juce::String (info.size));
        track->setAttribute ("TotalTime", juce::roundToInt (info.duration));
        track->setAttribute ("AverageBpm", number (juce::jmax (0.0, info.bpm), 2));
        track->setAttribute ("Tonality", info.key.isValid() ? info.key.toString (KeyNotation::musical) : juce::String());
        track->setAttribute ("Location", fileToUrl (info.file));

        // One TEMPO per marker: a steady tempo has only one.
        const auto grid = info.getGrid();
        for (const auto& marker : grid.getMarkers())
        {
            auto* tempo = track->createNewChildElement ("TEMPO");
            tempo->setAttribute ("Inizio", number (marker.seconds, 3));
            tempo->setAttribute ("Bpm", number (marker.bpm, 2));
            tempo->setAttribute ("Metro", "4/4");
            tempo->setAttribute ("Battito", marker.beatInBar + 1);
        }

        // Hotcues: POSITION_MARK Type 0 (cue) with Num = hotcue button (0 = A).
        for (int slot = 0; slot < (int) t.hotcues.size(); ++slot)
        {
            if (t.hotcues[(size_t) slot] < 0.0)
                continue;

            auto* mark = track->createNewChildElement ("POSITION_MARK");
            mark->setAttribute ("Name", "");
            mark->setAttribute ("Type", 0);
            mark->setAttribute ("Start", number (t.hotcues[(size_t) slot], 3));
            mark->setAttribute ("Num", slot);
        }
    }

    collection->setAttribute ("Entries", count);

    auto* node = root->createNewChildElement ("PLAYLISTS")->createNewChildElement ("NODE");
    node->setAttribute ("Type", 0);
    node->setAttribute ("Name", "ROOT");
    node->setAttribute ("Count", 0);

    return root;
}

int write (const std::vector<Track>& tracks, Format format, const juce::File& file)
{
    const auto xml = format == Format::traktor ? toTraktor (tracks) : toRekordbox (tracks);
    const auto* collection = xml->getChildByName ("COLLECTION");
    const auto count = collection->getIntAttribute (format == Format::traktor ? "ENTRIES" : "Entries");

    juce::XmlElement::TextFormat options;
    if (format == Format::traktor)
        options.customHeader = "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"no\" ?>";

    return xml->writeTo (file, options) ? count : -1;
}

} // namespace bati::CollectionExporter
