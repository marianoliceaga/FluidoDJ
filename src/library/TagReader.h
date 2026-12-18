#pragma once

#include "library/TrackInfo.h"

namespace bati
{

/** Reads artist, title, album, BPM, key, genre and duration from an audio file's tags
    (ID3v2 in MP3/WAV/AIFF, Vorbis comments in FLAC). Never throws: missing or
    unreadable tags just leave the fields empty. */
namespace TagReader
{
    TrackInfo read (const juce::File&);

    /** Writes BPM (TBPM / "BPM"), key (TKEY / "INITIALKEY", musical notation such as
        "Am" or "F#") and genre (TCON / "GENRE") into the file's tags. Empty values (0,
        an invalid key, an empty genre) are left as they are. Returns false if the file
        could not be saved (read-only, in use, unsupported).

        With gridBpm > 0 and gridFirstBeat >= 0 the beat grid goes into a field of
        FluidoDJ's own, FLUIDODJ_BEATGRID ("127.9850;0.123456": the exact tempo and the
        first downbeat in seconds), stored as TXXX in ID3v2, a Vorbis comment in FLAC
        and OGG and a freeform atom in M4A. read() takes it back while the file's BPM
        tag still matches it. */
    bool writeTags (const juce::File&, double bpm, const MusicalKey&, const juce::String& genre = {},
                    double gridBpm = 0.0, double gridFirstBeat = -1.0);

    /** The name of the beat grid field. */
    inline constexpr const char* gridField = "FLUIDODJ_BEATGRID";
}

} // namespace bati
