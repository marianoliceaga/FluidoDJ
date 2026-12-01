#pragma once

#include "library/TrackInfo.h"

namespace bati
{

/** Reads artist, title, BPM, key, genre and duration from an audio file's tags
    (ID3v2 in MP3/WAV/AIFF, Vorbis comments in FLAC). Never throws: missing or
    unreadable tags just leave the fields empty. */
namespace TagReader
{
    TrackInfo read (const juce::File&);

    /** Writes BPM (TBPM / "BPM"), key (TKEY / "INITIALKEY", musical notation such as
        "Am" or "F#") and genre (TCON / "GENRE") into the file's tags. Empty values (0,
        an invalid key, an empty genre) are left as they are. Returns false if the file
        could not be saved (read-only, in use, unsupported). */
    bool writeTags (const juce::File&, double bpm, const MusicalKey&, const juce::String& genre = {});
}

} // namespace bati
