#include "genre/ClapText.h"

#include "genre/ClapGenre.h"

#include <algorithm>
#include <cmath>
#include <map>

namespace bati::genre::clap
{

ZeroShot zeroShot (const std::vector<float>& embedding)
{
    const auto& genres = textGenres();
    if ((int) embedding.size() != embeddingSize || genres.empty())
        return {};

    double norm = 0.0;
    for (auto v : embedding)
        norm += (double) v * v;
    norm = std::sqrt (norm);
    if (norm <= 0.0)
        return {};

    std::vector<double> logits (genres.size());
    for (size_t g = 0; g < genres.size(); ++g)
    {
        const auto& t = genres[g];
        double dot = 0.0;
        for (int i = 0; i < embeddingSize && i < (int) t.values.size(); ++i)
            dot += (double) embedding[(size_t) i] * t.values[(size_t) i];
        logits[g] = textLogitScale() * dot * t.scale / norm;
    }

    const auto top = *std::max_element (logits.begin(), logits.end());
    double total = 0.0;
    for (auto& l : logits)
        total += (l = std::exp (l - top));

    ZeroShot z;
    std::map<juce::String, double> families;
    size_t best = 0;
    for (size_t g = 0; g < genres.size(); ++g)
    {
        logits[g] /= total;
        families[juce::String::fromUTF8 (genres[g].family)] += logits[g];
        if (logits[g] > logits[best])
            best = g;
    }

    z.genre = juce::String::fromUTF8 (genres[best].name);
    z.genreProbability = logits[best];
    z.families.assign (families.begin(), families.end());
    std::sort (z.families.begin(), z.families.end(), [] (const auto& a, const auto& b) { return a.second > b.second; });
    return z;
}

} // namespace bati::genre::clap
