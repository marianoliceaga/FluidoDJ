#pragma once

#include "library/TrackInfo.h"

namespace bati
{

/** Reads artist, title, BPM, key and duration from an audio file's tags
    (ID3v2 in MP3/WAV/AIFF, Vorbis comments in FLAC). Never throws: missing or
    unreadable tags just leave the fields empty. */
namespace TagReader
{
    TrackInfo read (const juce::File&);

    /** Writes BPM (TBPM / "BPM") and key (TKEY / "INITIALKEY", musical notation such
        as "Am" or "F#") into the file's tags. Returns false if the file could not be
        saved (read-only, in use, unsupported). */
    bool writeBpmAndKey (const juce::File&, double bpm, const MusicalKey&);
}

} // namespace bati
