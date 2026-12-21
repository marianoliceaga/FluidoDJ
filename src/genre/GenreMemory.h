#pragma once

#include "library/Database.h"
#include "library/TrackInfo.h"

#include <juce_core/juce_core.h>

#include <memory>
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

    /** The families of the closest learned tracks (cosine of the first 512 numbers),
        weighted by similarity. Empty when
        fewer than minExamples tracks are learned. `except` leaves a track out (itself). */
    Vote vote (const std::vector<float>& embedding, const juce::File& except = {}) const;

    /** A small classifier (softmax regression, families weighted equally) trained on the
        learned tracks: what the Collection says about a new track, as probabilities.
        Empty until train() has run with at least minExamples tracks in two families. */
    Vote classify (const std::vector<float>& embedding) const;

    /** Trains that classifier again when the examples changed since the last time (any
        thread; it takes a few seconds for thousands of tracks). Returns true if it trained. */
    bool trainIfChanged();

    static constexpr int neighbourCount = 15;
    static constexpr int minExamples = 30;

private:
    struct Entry
    {
        std::vector<float> unit;   // the example: its first 512 numbers normalised, the rest as given
        juce::String family;       // empty = not labelled
        juce::String artist;
    };

    Database& db;
    const int version;
    mutable juce::CriticalSection lock;
    std::unordered_map<juce::String, Entry> entries; // by full path, labelled or embedded
    int changes = 0, trainedAt = -1;                 // guarded by lock

    struct Classifier
    {
        std::vector<juce::String> families;
        std::vector<float> weights, bias;  // families x embedding size, families
    };
    std::shared_ptr<const Classifier> classifier;    // guarded by lock
};

} // namespace bati::genre
