#pragma once

#include <juce_core/juce_core.h>

#include "library/MusicalKey.h"
#include "library/TempoMap.h"

#include <vector>

namespace bati
{

/** Reads the track list of another DJ app's exported collection:
    iTunes / Music "Library.xml", Traktor "collection.nml" and Rekordbox XML. */
namespace CollectionImporter
{
    enum class Source { iTunes, traktor, rekordbox };

    struct Track
    {
        juce::File file;
        double bpm = 0.0;        // 0 = unknown
        MusicalKey key;          // invalid = unknown
        double firstBeat = -1.0; // seconds, -1 = unknown
        TempoMap tempoMap;       // Rekordbox: several tempos; empty for a steady one
        double duration = 0.0;   // seconds, 0 = unknown
    };

    /** Guesses the source from the file's contents; returns false if it is none of them. */
    bool detect (const juce::XmlElement&, Source&);

    /** Parses a collection file. Empty when the file can't be read. */
    std::vector<Track> read (const juce::File&, Source&, juce::String& error);

    std::vector<Track> readITunes (const juce::XmlElement&);
    std::vector<Track> readTraktor (const juce::XmlElement&);
    std::vector<Track> readRekordbox (const juce::XmlElement&);

    /** "file://localhost/C:/Music/a%20b.mp3" -> C:\Music\a b.mp3 */
    juce::File fileFromUrl (const juce::String&);

    juce::String getSourceName (Source);
}

} // namespace bati
