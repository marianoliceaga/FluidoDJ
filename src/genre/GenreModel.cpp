#include "genre/GenreModel.h"

#include "genre/GenreFeatures.h"

#include <algorithm>
#include <cmath>
#include <map>

namespace bati::genre
{

juce::String tagTextForFamily (const juce::String& family)
{
    static const std::map<juce::String, juce::String> tags {
        { "House", "House" },
        { "Minimal", "Minimal" },
        { "Disco y afines", "Disco" },
        { "Techno", "Techno" },
        { "Trance", "Trance" },
        { "Breakbeats", "Breakbeats" },
        { "Electro", "Electro" },
        { "UK Bass y Club", "UK Garage" },
        { "Drum & Bass", "Drum & Bass" },
        { "Hard Dance", "Hardstyle" },
        { "EDM y Crossover", "EDM" },
        { "Latino y urbano", "Latin" },
        { "Afro y global", "Afrobeats" },
        { "Hip-hop y R&B", "Hip-Hop" },
        { "Pop", "Pop" },
        { "Rock", "Rock" },
        { "Punk, Emo y Post-punk", "Punk" },
        { "Metal", "Metal" },
        { "Synth y Dark Wave", "Synthwave" },
        { "Soul y Funk", "Soul" },
        { "Jazz y Blues", "Jazz" },
        { "Folk y Country", "Folk" },
        { "Ambient y Downtempo", "Ambient" },
        { "IDM y Experimental", "IDM" },
        { "Cumbia y Cuarteto", "Cumbia" },
        { "Tropical y Caribe", "Salsa" },
        { "Folklore y Tango", "Folklore" },
        { "Regional mexicano", "Regional Mexicano" },
        { "Brasil", "MPB" },
        { "Reggae y Ska", "Reggae" },
        { juce::String::fromUTF8 ("Tango Electr\xc3\xb3nico"), juce::String::fromUTF8 ("Tango Electr\xc3\xb3nico") },
    };
    const auto it = tags.find (family);
    return it != tags.end() ? it->second : juce::String();
}

juce::String Prediction::tagText() const { return tagTextForFamily (family); }

bool isModelAvailable()
{
    const auto& m = modelData();
    return m.realMusic && m.featureVersion == featureVersion && ! m.classes.empty()
        && (int) m.mean.size() == numFeatures();
}

Prediction predict (const std::vector<float>& features, const ModelData& m)
{
    return m.featureVersion == featureVersion ? runModel (features, m) : Prediction {};
}

std::vector<std::pair<juce::String, double>> runModelProbabilities (const std::vector<float>& features, const ModelData& m)
{
    const auto inputs = (int) m.mean.size();
    const auto classes = (int) m.classes.size();
    if (classes == 0 || (int) features.size() != inputs)
        return {};

    std::vector<float> x ((size_t) inputs);
    for (int i = 0; i < inputs; ++i)
        x[(size_t) i] = (features[(size_t) i] - m.mean[(size_t) i]) / (m.scale[(size_t) i] > 0.0f ? m.scale[(size_t) i] : 1.0f);

    // Hidden layer (ReLU), unless the model is a plain softmax regression.
    if (m.hidden > 0)
    {
        std::vector<float> h ((size_t) m.hidden);
        for (int j = 0; j < m.hidden; ++j)
        {
            auto sum = m.b1[(size_t) j];
            for (int i = 0; i < inputs; ++i)
                sum += x[(size_t) i] * m.w1[(size_t) (i * m.hidden + j)];
            h[(size_t) j] = juce::jmax (0.0f, sum);
        }
        x = std::move (h);
    }

    const auto width = (int) x.size();
    std::vector<double> logits ((size_t) classes);
    for (int c = 0; c < classes; ++c)
    {
        double sum = m.b2[(size_t) c];
        for (int i = 0; i < width; ++i)
            sum += x[(size_t) i] * m.w2[(size_t) (i * classes + c)];
        logits[(size_t) c] = sum;
    }

    const auto top = *std::max_element (logits.begin(), logits.end());
    double total = 0.0;
    for (auto& l : logits)
        total += (l = std::exp (l - top));

    std::vector<std::pair<juce::String, double>> out;
    for (int c = 0; c < classes; ++c)
        out.emplace_back (juce::String::fromUTF8 (m.classes[(size_t) c]), logits[(size_t) c] / total);
    std::sort (out.begin(), out.end(), [] (const auto& a, const auto& b) { return a.second > b.second; });
    return out;
}

Prediction runModel (const std::vector<float>& features, const ModelData& m)
{
    const auto probabilities = runModelProbabilities (features, m);
    if (probabilities.empty())
        return {};

    Prediction p;
    p.family = probabilities.front().first;
    p.confidence = probabilities.front().second;
    p.sure = p.confidence >= m.writeThreshold;
    return p;
}

} // namespace bati::genre
