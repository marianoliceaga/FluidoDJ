#pragma once

#include <juce_core/juce_core.h>

#include "library/MusicalKey.h"
#include "library/TempoMap.h"
#include "library/TrackMarks.h"

namespace bati
{

/** What the library knows about one audio file. */
struct TrackInfo
{
    juce::File file;
    juce::String artist, title, album;
    double bpm = 0.0;        // 0 = unknown
    double firstBeat = -1.0; // beat grid anchor in seconds, -1 = unknown (analysis only)
    // The grid of a track whose tempo varies; empty for a steady one. When set, bpm is its
    // average and firstBeat its first downbeat, so code that only knows the fixed grid
    // still has something sensible.
    TempoMap tempoMap;
    MusicalKey key;
    juce::String genre;      // as the tags or the source write it ("Deep House")
    // Where a genre the app found came from and its page there, for the attribution
    // link: "Discogs", "FluidoDJ" (the offline model, sure) or "FluidoDJ?" (the model's
    // guess, not sure enough to write to the file). Empty for the file's own genre.
    juce::String genreSource, genreUrl;

    // Phrases (intro, drop...) and where the vocals are; not known until analysed.
    PhraseMap phrases;
    VocalMap vocals;

    /** Takes what is known of new phrases and vocals. Phrases corrected by hand only give
        way to others corrected by hand. */
    void takeMarks (const PhraseMap& newPhrases, const VocalMap& newVocals)
    {
        if (newPhrases.isKnown() && (newPhrases.isEdited() || ! phrases.isEdited()))
            phrases = newPhrases;
        if (newVocals.isKnown())
            vocals = newVocals;
    }

    bool hasGrid() const { return bpm > 0.0 && firstBeat >= 0.0; }

    /** The beat grid, fixed or variable; empty when unknown. */
    TempoMap getGrid() const { return tempoMap.isVariable() ? tempoMap : TempoMap::fixed (bpm, firstBeat); }

    /** Takes a grid: its markers when the tempo varies, the tempo and first downbeat
        otherwise. `trackSeconds` is needed for the average tempo. */
    void setGrid (const TempoMap& grid, double trackSeconds)
    {
        if (grid.isEmpty())
            return;

        bpm = grid.averageBpm (trackSeconds);
        firstBeat = grid.firstDownbeat();
        tempoMap = grid.isVariable() ? grid : TempoMap {};
    }

    /** The BPM as the library shows it ("118.2", "~118.2" for the average of a tempo that
        varies). */
    juce::String getDisplayBpm() const
    {
        return bpm > 0.0 ? (tempoMap.isVariable() ? "~" : "") + juce::String (bpm, 1) : juce::String();
    }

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
