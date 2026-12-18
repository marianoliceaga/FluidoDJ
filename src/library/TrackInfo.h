#pragma once

#include <juce_core/juce_core.h>

#include "library/MusicalKey.h"

namespace bati
{

/** What the library knows about one audio file. */
struct TrackInfo
{
    juce::File file;
    juce::String artist, title, album;
    double bpm = 0.0;        // 0 = unknown
    double firstBeat = -1.0; // beat grid anchor in seconds, -1 = unknown (analysis only)
    MusicalKey key;
    juce::String genre;      // as the tags or the source write it ("Deep House")
    // Where a genre the app found came from and its page there, for the attribution
    // link: "Discogs", "FluidoDJ" (the offline model, sure) or "FluidoDJ?" (the model's
    // guess, not sure enough to write to the file). Empty for the file's own genre.
    juce::String genreSource, genreUrl;

    /** A guess shown with "?" and never written to the file. */
    bool isGenreGuess() const { return genreSource.endsWithChar ('?'); }

    /** The genre as the library shows it ("House?" for a guess). */
    juce::String getDisplayGenre() const { return isGenreGuess() && genre.isNotEmpty() ? genre + "?" : genre; }
    double duration = 0.0;   // seconds
    juce::int64 modified = 0; // file modification time (ms since epoch)
    juce::int64 size = 0;

    // Streamed tracks: the service ("Audius") and the track's page there. Empty for
    // local files. The file of a streamed track is a temporary download.
    juce::String source, sourceUrl;

    bool isStreamed() const { return source.isNotEmpty(); }

    /** "Artist - Title", or the file name when the tags are missing. */
    juce::String getDisplayName() const
    {
        if (title.isEmpty())
            return file.getFileNameWithoutExtension();

        return artist.isNotEmpty() ? artist + " - " + title : title;
    }

    /** The name of the folder the file is in ("__Otros Aires" for
        D:\\Music\\___TangoElectronico\\__Otros Aires\\track.mp3). Empty for streamed tracks. */
    juce::String getFolderName() const
    {
        return isStreamed() ? juce::String() : file.getParentDirectory().getFileName();
    }

    /** The names of every folder above the file, except the drive's root, separated by spaces
        ("Music ___TangoElectronico __Otros Aires" for
        D:\\Music\\___TangoElectronico\\__Otros Aires\\track.mp3). Empty for streamed tracks. */
    juce::String getFolderPathNames() const
    {
        return isStreamed() ? juce::String() : folderNamesBelowRoot (file.getParentDirectory().getFullPathName());
    }

    /** "D:\\Music\\House" -> "Music House"; "\\\\server\\share\\Music" -> "Music"; "/home/me" -> "home me". */
    static juce::String folderNamesBelowRoot (const juce::String& folderPath)
    {
        juce::StringArray parts;
        parts.addTokens (folderPath, "\\/", {});

        int skip = 0;
        if (folderPath.startsWith ("\\\\") || folderPath.startsWith ("//"))
            skip = 4; // "", "", server, share
        else if (parts.size() > 0 && parts[0].endsWithChar (':'))
            skip = 1; // drive letter

        parts.removeRange (0, skip);
        parts.removeEmptyStrings();
        return parts.joinIntoString (" ");
    }

    juce::String getTitleOrFileName() const
    {
        return title.isNotEmpty() ? title : file.getFileNameWithoutExtension();
    }
};

} // namespace bati
