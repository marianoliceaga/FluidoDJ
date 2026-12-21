#pragma once

#include <juce_core/juce_core.h>

#include <vector>

/** Zero-shot genres: CLAP puts audio and text in the same space, so a track's audio
    embedding (genre/ClapGenre.h) can be compared with the text of every genre the app
    knows ("Synth-pop music", "Cumbia villera music", ...), with no example tracks.

    The text embeddings are made once by tools/genre/clap_text.py from
    tools/genre/genres.csv (genre,family) into ClapTextData.cpp; the app never runs CLAP's
    text encoder. */
namespace bati::genre::clap
{

/** One genre's text embedding, stored as int8 (value * scale), normalised to length 1. */
struct TextGenre
{
    const char* name;
    const char* family;
    float scale;
    std::vector<signed char> values; // embeddingSize of them
};

const std::vector<TextGenre>& textGenres();

/** CLAP's temperature for audio-text similarities (exp of logit_scale_a). */
float textLogitScale();

struct ZeroShot
{
    juce::String genre;         // the closest genre ("Synth-pop"), empty without an embedding
    double genreProbability = 0.0;
    std::vector<std::pair<juce::String, double>> families; // family -> summed probability, best first
};

/** Compares an audio embedding with every genre's text; the families add up their
    genres' probabilities. Empty for an embedding of the wrong size. */
ZeroShot zeroShot (const std::vector<float>& embedding);

} // namespace bati::genre::clap
