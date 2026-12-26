#include "library/CollectionImporter.h"

namespace bati::CollectionImporter
{

namespace
{
    /** FluidoDJ keeps a grid's anchor as the first downbeat, within one bar of the start
        (a marker before the start, or bars later, moves by whole bars). */
    Track anchorOnBar (Track t)
    {
        if (t.firstBeat >= 0.0 && t.bpm > 0.0 && ! t.tempoMap.isVariable())
        {
            const auto bar = 4.0 * 60.0 / t.bpm;
            t.firstBeat = std::fmod (std::fmod (t.firstBeat, bar) + bar, bar);
        }
        return t;
    }

    /** Rekordbox writes a TEMPO for every place its grid starts again, also in tracks with
        a steady tempo. Only markers that leave the first one's grid make a variable one. */
    TempoMap variableGrid (const juce::XmlElement& entry)
    {
        std::vector<TempoMap::Marker> markers;
        for (const auto* tempo : entry.getChildWithTagNameIterator ("TEMPO"))
            markers.push_back ({ tempo->getDoubleAttribute ("Inizio", -1.0), tempo->getDoubleAttribute ("Bpm"),
                                 tempo->getIntAttribute ("Battito", 1) - 1, 0 });

        const TempoMap map (std::move (markers));
        if (! map.isVariable())
            return {};

        const auto& first = map.getMarkers().front();
        const auto whole = (double) map.getMarkers().back().beat * 60.0
                             / (map.getMarkers().back().seconds - first.seconds); // the steady tempo that joins both ends
        for (const auto& m : map.getMarkers())
            if (std::abs (first.seconds + (double) m.beat * 60.0 / whole - m.seconds) > 0.010
                 || std::abs (m.bpm / whole - 1.0) > 0.005
                 || (first.beatInBar + m.beat - m.beatInBar) % 4 != 0)
                return map;
        return {};
    }
}

juce::String getSourceName (Source s)
{
    switch (s)
    {
        case Source::iTunes:    return "iTunes";
        case Source::traktor:   return "Traktor";
        case Source::rekordbox: return "Rekordbox";
    }
    return {};
}

juce::File fileFromUrl (const juce::String& url)
{
    auto path = url;

    if (path.startsWithIgnoreCase ("file://"))
    {
        path = path.substring (7);
        if (path.startsWithIgnoreCase ("localhost"))
            path = path.substring (9);
    }

    path = juce::URL::removeEscapeChars (path);

   #if JUCE_WINDOWS
    // "/C:/Music/..." -> "C:/Music/..."
    if (path.length() > 2 && path[0] == '/' && path[2] == ':')
        path = path.substring (1);
   #endif

    if (! juce::File::isAbsolutePath (path))
        return {};

    return juce::File (path.replaceCharacter ('/', juce::File::getSeparatorChar()));
}

bool detect (const juce::XmlElement& root, Source& source)
{
    if (root.hasTagName ("NML"))                { source = Source::traktor;   return true; }
    if (root.hasTagName ("DJ_PLAYLISTS"))       { source = Source::rekordbox; return true; }
    if (root.hasTagName ("plist"))              { source = Source::iTunes;    return true; }
    return false;
}

std::vector<Track> read (const juce::File& file, Source& source, juce::String& error)
{
    const auto root = juce::XmlDocument::parse (file);

    if (root == nullptr)
    {
        error = TRANS ("The file could not be read as XML.");
        return {};
    }

    if (! detect (*root, source))
    {
        error = TRANS ("This is not an iTunes, Traktor or Rekordbox collection.");
        return {};
    }

    switch (source)
    {
        case Source::iTunes:    return readITunes (*root);
        case Source::traktor:   return readTraktor (*root);
        case Source::rekordbox: return readRekordbox (*root);
    }

    return {};
}

//==============================================================================
std::vector<Track> readITunes (const juce::XmlElement& root)
{
    // plist > dict > key "Tracks" > dict > (key id, dict track)*
    std::vector<Track> result;
    const auto* top = root.getChildByName ("dict");
    if (top == nullptr)
        return result;

    const juce::XmlElement* tracksDict = nullptr;
    for (auto* e = top->getFirstChildElement(); e != nullptr; e = e->getNextElement())
        if (e->hasTagName ("key") && e->getAllSubText() == "Tracks")
            if ((tracksDict = e->getNextElement()) != nullptr && ! tracksDict->hasTagName ("dict"))
                tracksDict = nullptr;

    if (tracksDict == nullptr)
        return result;

    for (auto* entry : tracksDict->getChildWithTagNameIterator ("dict"))
    {
        Track t;

        for (auto* e = entry->getFirstChildElement(); e != nullptr; e = e->getNextElement())
        {
            if (! e->hasTagName ("key"))
                continue;

            const auto name = e->getAllSubText();
            const auto* value = e->getNextElement();
            if (value == nullptr)
                break;

            if (name == "Location")
                t.file = fileFromUrl (value->getAllSubText());
            else if (name == "BPM")
                t.bpm = value->getAllSubText().getDoubleValue();
        }

        if (t.file != juce::File())
            result.push_back (t);
    }

    return result;
}

//==============================================================================
std::vector<Track> readTraktor (const juce::XmlElement& root)
{
    std::vector<Track> result;
    const auto* collection = root.getChildByName ("COLLECTION");
    if (collection == nullptr)
        return result;

    for (auto* entry : collection->getChildWithTagNameIterator ("ENTRY"))
    {
        const auto* location = entry->getChildByName ("LOCATION");
        if (location == nullptr)
            continue;

        const auto volume = location->getStringAttribute ("VOLUME");
        const auto name = location->getStringAttribute ("FILE");
        Track t;

       #if JUCE_WINDOWS
        // VOLUME="C:" DIR="/:Music/:House/:" FILE="track.mp3"
        const auto dir = location->getStringAttribute ("DIR").replace ("/:", "\\");
        if (name.isEmpty() || ! volume.endsWithChar (':'))
            continue;

        t.file = juce::File (volume + dir + (dir.endsWithChar ('\\') ? "" : "\\") + name);
       #else
        // VOLUME="Macintosh HD" DIR="/:Users/:me/:Music/:" FILE="track.mp3": the path is
        // on the startup disk, or on the disk of that name under /Volumes.
        const auto dir = location->getStringAttribute ("DIR").replace ("/:", "/");
        if (name.isEmpty() || ! dir.startsWithChar ('/'))
            continue;

        const auto relative = dir + (dir.endsWithChar ('/') ? "" : "/") + name;
        t.file = juce::File (relative);

        if (volume.isNotEmpty() && ! t.file.existsAsFile())
            if (const juce::File other ("/Volumes/" + volume + relative); other.existsAsFile())
                t.file = other;
       #endif

        if (const auto* tempo = entry->getChildByName ("TEMPO"))
            t.bpm = tempo->getDoubleAttribute ("BPM");

        // MUSICAL_KEY VALUE: 0-11 = C..B major, 12-23 = C..B minor.
        if (const auto* key = entry->getChildByName ("MUSICAL_KEY"))
        {
            const auto value = key->getIntAttribute ("VALUE", -1);
            if (value >= 0 && value < 24)
                t.key = MusicalKey::fromPitchClass (value % 12, value < 12);
        }

        // Grid marker: CUE_V2 TYPE="4", START in milliseconds.
        for (auto* cue : entry->getChildWithTagNameIterator ("CUE_V2"))
        {
            if (cue->getIntAttribute ("TYPE", -1) == 4)
            {
                t.firstBeat = cue->getDoubleAttribute ("START") / 1000.0;
                break;
            }
        }

        result.push_back (anchorOnBar (t));
    }

    return result;
}

//==============================================================================
std::vector<Track> readRekordbox (const juce::XmlElement& root)
{
    std::vector<Track> result;
    const auto* collection = root.getChildByName ("COLLECTION");
    if (collection == nullptr)
        return result;

    for (auto* entry : collection->getChildWithTagNameIterator ("TRACK"))
    {
        Track t;
        t.file = fileFromUrl (entry->getStringAttribute ("Location"));
        if (t.file == juce::File())
            continue;

        t.bpm = entry->getDoubleAttribute ("AverageBpm");
        t.key = MusicalKey::parse (entry->getStringAttribute ("Tonality"));

        // First TEMPO marker: Inizio = position of a beat, in seconds, and Battito = which
        // beat of the bar it is (1-4).
        if (const auto* tempo = entry->getChildByName ("TEMPO"))
        {
            t.firstBeat = tempo->getDoubleAttribute ("Inizio", -1.0);
            if (t.bpm <= 0.0)
                t.bpm = tempo->getDoubleAttribute ("Bpm");

            const auto beat = tempo->getIntAttribute ("Battito", 1);
            if (t.firstBeat >= 0.0 && t.bpm > 0.0 && beat >= 2 && beat <= 4)
            {
                t.firstBeat -= (beat - 1) * 60.0 / t.bpm;
                if (t.firstBeat < 0.0)
                    t.firstBeat += 4.0 * 60.0 / t.bpm;
            }
        }

        t.duration = entry->getDoubleAttribute ("TotalTime");
        t.tempoMap = variableGrid (*entry);
        if (t.tempoMap.isVariable())
        {
            t.bpm = t.tempoMap.averageBpm (t.duration);
            t.firstBeat = t.tempoMap.firstDownbeat();
        }

        result.push_back (anchorOnBar (t));
    }

    return result;
}

} // namespace bati::CollectionImporter
