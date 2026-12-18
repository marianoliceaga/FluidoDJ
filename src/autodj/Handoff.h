#pragma once

#include "autodj/AutoDjTypes.h"

#include <set>

/** Take Over and Back to AlbumWall: who gets the track, which deck AlbumWall listens to
    when it comes back, and the track it picks to follow what the DJ played. */
namespace bati::autodj
{

/** The deck that gets AlbumWall's track on Take Over: the one not playing; when neither
    plays, the focused one; when both play, none (-1). */
int takeOverDeck (bool playingA, bool playingB, int focusedDeck);

/** The deck AlbumWall takes over again on Back to AlbumWall: the only one playing; with
    both playing, the sync master if it plays, otherwise the one heard louder (`heard` is
    each deck's gain to the master). -1 when none plays. */
int backSourceDeck (bool playingA, bool playingB, int masterDeck, float heardA, float heardB);

/** What a deck is playing, as AlbumWall hears it. */
struct Heard
{
    /** Tempo heard (the track's BPM moved by the deck's tempo); 0 when unknown. */
    double bpm = 0.0;
    /** Key heard; invalid when unknown. */
    MusicalKey key;
    /** Normalised style names of its genre and its family; empty when unknown. */
    juce::StringArray styles;
};

/** The styles AlbumWall gives a genre: the genre and its family, normalised. */
juce::StringArray stylesOfGenre (const juce::String& genre);

/** How far apart two style lists are: 0 when they share a family (or either is unknown),
    0.4 when they are neighbours, 1.2 otherwise. */
double styleDistance (const juce::StringArray& a, const juce::StringArray& b);

/** The track that best follows what is heard: close in tempo (half or double time when
    `allowHalfDouble`), a compatible key and the same family of styles, pulled a little
    towards where the session's curve is. Tracks without a BPM, unplayable or in
    `exclude` are left out. Null when nothing is left. */
TrackPtr chooseFollower (const TrackPool& pool, const Heard& heard, const TargetPoint& target,
                         const std::set<juce::String>& exclude, bool allowHalfDouble = true);

/** The tempo factor (1, 0.5 or 2) that brings `bpm` closest to `to`. */
double closestTempoFactor (double bpm, double to, bool allowHalfDouble);

} // namespace bati::autodj
