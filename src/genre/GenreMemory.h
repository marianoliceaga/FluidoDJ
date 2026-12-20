#pragma once

#include "library/Database.h"
#include "library/TrackInfo.h"

#include <juce_core/juce_core.h>

#include <unordered_map>
#include <vector>

namespace bati::genre
{

/** What the app learns from the user's own Collection: CLAP embeddings of tracks (kept in
    the database, table genre_embeddings) and the family of the genre each track came with
    or was given by hand. A new track's family is voted by its closest tracks
    (k nearest neighbours by cosine), so detection follows the user's own labels.

    Only genres that came with the file or were set by hand count (TrackInfo::genreSource
    empty); the app's own guesses and online lookups never teach it.

    remember(), forget() and updateLabels() run on the message thread (they write to the
    database); vote() and the queries may run on any thread. */
class GenreMemory
{
public:
    /** Embeddings made with another encoder are ignored (and replaced as tracks are
        analysed again). */
    GenreMemory (Database&, int embeddingVersion);

    void remember (const juce::File&, const std::vector<float>& embedding);
    void forget (const juce::File&);
    bool hasEmbedding (const juce::File&) const;

    /** Takes the families of the Collection's own genres (call when the library changes). */
    void updateLabels (const std::vector<TrackInfo>&);

    /** Tracks with an own genre in a family, and how many of them have an embedding. */
    struct Counts { int labelled = 0, learned = 0; };
    Counts counts() const;

    /** Labelled tracks still to embed, picked so every family gets up to perFamily
        examples, spread over artists. */
    juce::Array<juce::File> tracksToLearn (int perFamily) const;

    struct Vote
    {
        std::vector<std::pair<juce::String, double>> families; // family -> share, best first
        int neighbours = 0;
        bool isEmpty() const { return families.empty(); }
    };

    /** The families of the closest learned tracks, weighted by similarity. Empty when
        fewer than minExamples tracks are learned. `except` leaves a track out (itself). */
    Vote vote (const std::vector<float>& embedding, const juce::File& except = {}) const;

    static constexpr int neighbourCount = 15;
    static constexpr int minExamples = 30;

private:
    struct Entry
    {
        std::vector<float> unit;   // normalised embedding
        juce::String family;       // empty = not labelled
        juce::String artist;
    };

    Database& db;
    const int version;
    mutable juce::CriticalSection lock;
    std::unordered_map<juce::String, Entry> entries; // by full path, labelled or embedded
};

} // namespace bati::genre
