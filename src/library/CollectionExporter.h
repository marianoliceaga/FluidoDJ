#pragma once

#include <juce_core/juce_core.h>

#include "library/TrackInfo.h"

#include <array>
#include <vector>

namespace bati
{

/** Writes the collection in another DJ app's format, so it can be opened there or
    imported back: Traktor "collection.nml" and Rekordbox XML. Each track carries its
    tags, BPM, key, beat grid anchor and hotcues. Streamed tracks are left out. */
namespace CollectionExporter
{
    enum class Format { traktor, rekordbox };

    struct Track
    {
        TrackInfo info;
        std::array<double, 8> hotcues; // seconds, -1 = empty
    };

    std::unique_ptr<juce::XmlElement> toTraktor (const std::vector<Track>&);
    std::unique_ptr<juce::XmlElement> toRekordbox (const std::vector<Track>&);

    /** Writes the file; returns how many tracks it holds, or -1 if it couldn't be written. */
    int write (const std::vector<Track>&, Format, const juce::File&);

    /** C:\Music\a b.mp3 -> "file://localhost/C:/Music/a%20b.mp3" */
    juce::String fileToUrl (const juce::File&);

    /** Tonic as a pitch class (C = 0), or -1 for an unknown key. */
    int pitchClassOf (const MusicalKey&);
}

} // namespace bati
