#pragma once

#include "library/CollectionExporter.h"
#include "library/Playlists.h"

namespace bati
{

/** Playlists in other apps' formats: M3U / M3U8 and Traktor NML. */
namespace PlaylistIO
{
    //== M3U ======================================================================
    /** The files listed in an M3U or M3U8 file (relative paths are taken from the
        playlist's folder; file:// URLs are accepted). Missing files are kept. */
    juce::Array<juce::File> readM3u (const juce::File&);
    juce::Array<juce::File> parseM3u (const juce::String& text, const juce::File& folder);

    /** "#EXTM3U" with an "#EXTINF" line (length, "Artist - Title") per track. */
    juce::String toM3u (const std::vector<TrackInfo>&);

    //== Traktor ==================================================================
    /** The playlists and folders of a Traktor NML file, inside a folder named name.
        Traktor's own "_LOOPS" and "_RECORDINGS" lists are left out. */
    PlaylistTree readTraktor (const juce::XmlElement& nml, const juce::String& name);

    /** An NML file with the tracks in its collection (tags, BPM, key, grid, hotcues) and
        the tree under its playlists. */
    std::unique_ptr<juce::XmlElement> toTraktor (const PlaylistTree&, const std::vector<CollectionExporter::Track>&);

    /** Traktor's PRIMARYKEY of a file: "D:/:Music/:House/:track.mp3". */
    juce::String traktorKey (const juce::File&);
    juce::File fileFromTraktorKey (const juce::String&);
}

} // namespace bati
