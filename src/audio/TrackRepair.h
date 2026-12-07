#pragma once

#include <juce_audio_formats/juce_audio_formats.h>

#include <atomic>

namespace bati
{

/** Repairs audio files that can't be decoded, into a separate "Reparados" folder.

    The original is never touched. The repaired copy is a FLAC whose name comes from
    the original's path, size and date, so it is found again (and only used) while
    the original stays the same. Everything that decodes a track (decks, analysis,
    genre) opens files through openReader(), which uses the copy when there is one.

    A repair tries, in order:
    1. every format by content (a file with the wrong extension, e.g. a WAV named .mp3);
    2. on Windows, the system decoder (Media Foundation: AAC/M4A named .mp3, odd MP3s);
    3. for MP3s, the valid audio frames only: broken tags, junk and damaged parts are
       skipped, and a cut file keeps the part that is there.
*/
namespace TrackRepair
{
    /** %APPDATA%\FluidoDJ\Reparados (created when a copy is written). */
    juce::File getFolder();

    /** Tests write elsewhere; an empty file goes back to the default. */
    void setFolder (const juce::File&);

    /** The repaired copy of the file if there is one for its current version, else {}. */
    juce::File findCopy (const juce::File& original);

    /** A reader for the repaired copy when there is one, else for the file itself. */
    std::unique_ptr<juce::AudioFormatReader> openReader (juce::AudioFormatManager&, const juce::File&);

    struct Result
    {
        bool ok = false;
        juce::File copy;
        juce::String method; // "format", "system" or "frames", for the log
    };

    /** Decodes what can be rescued and writes the copy. Slow: call it off the message thread. */
    Result repair (juce::AudioFormatManager&, const juce::File& original, const std::atomic<bool>* cancel = nullptr);

    /** MP3 bytes reduced to their valid audio frames (no tags, no junk, no VBR header);
        empty if fewer than a few frames were found. */
    juce::MemoryBlock extractMp3Frames (const void* data, size_t size);
}

} // namespace bati
