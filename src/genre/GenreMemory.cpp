#include "genre/GenreMemory.h"

#include "genre/StyleCatalog.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <random>

namespace bati::genre
{

namespace
{
    constexpr size_t chunk = 512; // one CLAP embedding

    /** What is kept and compared: the first embedding (the spread windows' mean) normalised,
        anything after it (how much the windows vary) as it comes. */
    std::vector<float> prepared (const std::vector<float>& v)
    {
        const auto head = std::min (chunk, v.size());
        double norm = 0.0;
        for (size_t i = 0; i < head; ++i)
            norm += (double) v[i] * v[i];
        norm = std::sqrt (norm);
        if (norm <= 0.0)
            return {};

        auto out = v;
        for (size_t i = 0; i < head; ++i)
            out[i] = (float) (v[i] / norm);
        return out;
    }

    std::vector<float> normalised (const std::vector<float>& v)
    {
        double norm = 0.0;
        for (auto x : v)
            norm += (double) x * x;
        norm = std::sqrt (norm);
        if (norm <= 0.0)
            return {};

        std::vector<float> out (v.size());
        for (size_t i = 0; i < v.size(); ++i)
            out[i] = (float) (v[i] / norm);
        return out;
    }

    // int8, each 512 numbers with its own scale (a float before them): 1 KB a track
    // instead of 4 KB, cosine error < 0.001. The scale column is -1 for this layout; a
    // positive one is the older layout (one scale, no header).
    juce::MemoryBlock pack (const std::vector<float>& v)
    {
        juce::MemoryOutputStream out;
        for (size_t from = 0; from < v.size(); from += chunk)
        {
            const auto to = std::min (v.size(), from + chunk);
            float peak = 0.0f;
            for (size_t i = from; i < to; ++i)
                peak = std::max (peak, std::abs (v[i]));
            const auto scale = peak > 0.0f ? peak / 127.0f : 1.0f;
            out.writeFloat (scale);
            for (size_t i = from; i < to; ++i)
                out.writeByte ((char) juce::roundToInt (v[i] / scale));
        }
        return out.getMemoryBlock();
    }

    std::vector<float> unpack (const juce::MemoryBlock& block, float scale)
    {
        const auto* bytes = static_cast<const signed char*> (block.getData());
        std::vector<float> v;
        if (scale > 0.0f)
        {
            for (size_t i = 0; i < block.getSize(); ++i)
                v.push_back (bytes[i] * scale);
            return normalised (v);
        }

        juce::MemoryInputStream in (block, false);
        while (in.getNumBytesRemaining() > 4)
        {
            const auto s = in.readFloat();
            const auto n = (size_t) std::min ((juce::int64) chunk, in.getNumBytesRemaining());
            for (size_t i = 0; i < n; ++i)
                v.push_back ((float) (signed char) in.readByte() * s);
        }
        return prepared (v);
    }
}

GenreMemory::GenreMemory (Database& database, int embeddingVersion)
    : db (database), version (embeddingVersion)
{
    db.execute ("CREATE TABLE IF NOT EXISTS genre_embeddings (path TEXT PRIMARY KEY, version INTEGER,"
                " scale REAL, data BLOB);");

    Database::Statement select (db, "SELECT path, scale, data FROM genre_embeddings WHERE version = ?;");
    select.bind (1, (juce::int64) version);
    while (select.step())
        entries[select.getString (0)].unit = unpack (select.getBlob (2), (float) select.getDouble (1));
}

void GenreMemory::remember (const juce::File& file, const std::vector<float>& embedding)
{
    const auto unit = prepared (embedding);
    if (unit.empty())
        return;

    const auto block = pack (unit);
    Database::Statement insert (db, "INSERT OR REPLACE INTO genre_embeddings (path, version, scale, data)"
                                    " VALUES (?, ?, ?, ?);");
    insert.bind (1, file.getFullPathName()).bind (2, (juce::int64) version).bind (3, -1.0).bind (4, block);
    insert.run();

    const juce::ScopedLock sl (lock);
    entries[file.getFullPathName()].unit = unpack (block, -1.0f); // what a restart would read
    ++changes;
}

void GenreMemory::forget (const juce::File& file)
{
    Database::Statement remove (db, "DELETE FROM genre_embeddings WHERE path = ?;");
    remove.bind (1, file.getFullPathName());
    remove.run();

    const juce::ScopedLock sl (lock);
    entries.erase (file.getFullPathName());
    ++changes;
}

bool GenreMemory::hasEmbedding (const juce::File& file) const
{
    const juce::ScopedLock sl (lock);
    const auto it = entries.find (file.getFullPathName());
    return it != entries.end() && ! it->second.unit.empty();
}

void GenreMemory::updateLabels (const std::vector<TrackInfo>& tracks)
{
    std::unordered_map<juce::String, std::pair<juce::String, juce::String>> labels;
    for (const auto& t : tracks)
        if (t.genreSource.isEmpty() && t.genre.isNotEmpty())
            if (const auto family = styles::genreFamily (t.genre); family.isNotEmpty() && family != styles::otherFamily)
                labels[t.file.getFullPathName()] = { family, t.artist.trim().toLowerCase() };

    const juce::ScopedLock sl (lock);
    for (auto it = entries.begin(); it != entries.end();)
    {
        it->second.family = {};
        if (it->second.unit.empty())
            it = entries.erase (it);
        else
            ++it;
    }
    for (auto& [path, label] : labels)
    {
        auto& e = entries[path];
        e.family = label.first;
        e.artist = label.second;
    }
    ++changes;
}

GenreMemory::Counts GenreMemory::counts() const
{
    const juce::ScopedLock sl (lock);
    Counts c;
    for (const auto& [path, e] : entries)
        if (e.family.isNotEmpty())
        {
            ++c.labelled;
            if (! e.unit.empty())
                ++c.learned;
        }
    return c;
}

juce::Array<juce::File> GenreMemory::tracksToLearn (int perFamily) const
{
    // family -> artist -> paths still to embed, and how many the family already has
    std::map<juce::String, std::map<juce::String, juce::StringArray>> todo;
    std::map<juce::String, int> have;
    {
        const juce::ScopedLock sl (lock);
        for (const auto& [path, e] : entries)
        {
            if (e.family.isEmpty())
                continue;
            if (! e.unit.empty())
                ++have[e.family];
            else
                todo[e.family][e.artist].add (path);
        }
    }

    juce::Array<juce::File> out;
    std::mt19937 rng (1);
    for (auto& [family, artists] : todo)
    {
        std::vector<juce::StringArray> groups;
        for (auto& [artist, paths] : artists)
        {
            paths.sort (false);
            groups.push_back (paths);
        }
        std::shuffle (groups.begin(), groups.end(), rng);

        // one track per artist per round, so a big discography doesn't fill the family
        auto room = perFamily - have[family];
        for (size_t round = 0; room > 0; ++round)
        {
            bool any = false;
            for (auto& g : groups)
                if ((int) round < g.size() && room > 0)
                {
                    out.add (juce::File (g[(int) round]));
                    --room;
                    any = true;
                }
            if (! any)
                break;
        }
    }
    return out;
}

GenreMemory::Vote GenreMemory::vote (const std::vector<float>& embedding, const juce::File& except) const
{
    // Closeness is the cosine of the first embedding only (the spread windows' mean).
    const auto unit = prepared (embedding);
    if (unit.empty())
        return {};

    const auto skip = except.getFullPathName();
    std::vector<std::pair<double, const juce::String*>> sims;
    {
        const juce::ScopedLock sl (lock);
        sims.reserve (entries.size());
        for (const auto& [path, e] : entries)
        {
            if (e.family.isEmpty() || e.unit.size() != unit.size() || (skip.isNotEmpty() && path == skip))
                continue;
            double dot = 0.0;
            for (size_t i = 0, n = std::min (chunk, unit.size()); i < n; ++i)
                dot += (double) unit[i] * e.unit[i];
            sims.emplace_back (dot, &e.family);
        }

        if ((int) sims.size() < minExamples)
            return {};

        const auto k = std::min ((size_t) neighbourCount, sims.size());
        std::partial_sort (sims.begin(), sims.begin() + (ptrdiff_t) k, sims.end(),
                           [] (const auto& a, const auto& b) { return a.first > b.first; });

        std::map<juce::String, double> shares;
        double total = 0.0;
        for (size_t i = 0; i < k; ++i)
        {
            const auto w = std::exp (10.0 * sims[i].first);
            shares[*sims[i].second] += w;
            total += w;
        }

        Vote v;
        v.neighbours = (int) k;
        for (const auto& [family, w] : shares)
            v.families.emplace_back (family, w / total);
        std::sort (v.families.begin(), v.families.end(), [] (const auto& a, const auto& b) { return a.second > b.second; });
        return v;
    }
}

bool GenreMemory::trainIfChanged()
{
    // A copy of the examples, so training doesn't hold the lock.
    std::vector<std::vector<float>> xs;
    std::vector<juce::String> labels;
    int changesNow = 0;
    {
        const juce::ScopedLock sl (lock);
        if (changes == trainedAt)
            return false;
        changesNow = changes;
        for (const auto& [path, e] : entries)
            if (e.family.isNotEmpty() && ! e.unit.empty())
            {
                xs.push_back (e.unit);
                labels.push_back (e.family);
            }
    }

    std::vector<juce::String> families;
    for (const auto& l : labels)
        if (std::find (families.begin(), families.end(), l) == families.end())
            families.push_back (l);
    std::sort (families.begin(), families.end());

    std::shared_ptr<Classifier> trained;
    if ((int) xs.size() >= minExamples && families.size() >= 2)
    {
        const auto n = xs.size();
        const auto d = xs.front().size();
        const auto c = families.size();
        std::vector<int> y (n);
        std::vector<double> count (c, 0.0);
        for (size_t i = 0; i < n; ++i)
        {
            y[i] = (int) (std::find (families.begin(), families.end(), labels[i]) - families.begin());
            count[(size_t) y[i]] += 1.0;
        }

        // Each family weighs the same, whatever its size.
        std::vector<double> sampleWeight (n);
        for (size_t i = 0; i < n; ++i)
            sampleWeight[i] = (double) n / ((double) c * count[(size_t) y[i]]) / (double) n;

        // Full-batch gradient descent with Adam (the same steps as tools/genre/eval_genre.py's
        // "PC classifier"). L2 keeps small families from being memorised.
        std::vector<double> w (c * d, 0.0), b (c, 0.0), mw (w.size(), 0.0), vw (w.size(), 0.0), mb (c, 0.0), vb (c, 0.0);
        std::vector<double> gw (w.size()), gb (c), logits (c);
        const double rate = 0.01, l2 = 1e-4, beta1 = 0.9, beta2 = 0.999;
        for (int step = 1; step <= 200; ++step)
        {
            std::fill (gw.begin(), gw.end(), 0.0);
            std::fill (gb.begin(), gb.end(), 0.0);
            for (size_t i = 0; i < n; ++i)
            {
                const auto& x = xs[i];
                for (size_t k = 0; k < c; ++k)
                {
                    double sum = b[k];
                    const auto* row = &w[k * d];
                    for (size_t j = 0; j < d; ++j)
                        sum += row[j] * x[j];
                    logits[k] = sum;
                }
                const auto top = *std::max_element (logits.begin(), logits.end());
                double total = 0.0;
                for (auto& l : logits)
                    total += (l = std::exp (l - top));
                for (size_t k = 0; k < c; ++k)
                {
                    const auto g = sampleWeight[i] * (logits[k] / total - (k == (size_t) y[i] ? 1.0 : 0.0));
                    gb[k] += g;
                    auto* row = &gw[k * d];
                    for (size_t j = 0; j < d; ++j)
                        row[j] += g * x[j];
                }
            }

            const auto bias1 = 1.0 - std::pow (beta1, step), bias2 = 1.0 - std::pow (beta2, step);
            for (size_t q = 0; q < w.size(); ++q)
            {
                const auto g = gw[q] + l2 * w[q];
                mw[q] = beta1 * mw[q] + (1 - beta1) * g;
                vw[q] = beta2 * vw[q] + (1 - beta2) * g * g;
                w[q] -= rate * (mw[q] / bias1) / (std::sqrt (vw[q] / bias2) + 1e-8);
            }
            for (size_t k = 0; k < c; ++k)
            {
                mb[k] = beta1 * mb[k] + (1 - beta1) * gb[k];
                vb[k] = beta2 * vb[k] + (1 - beta2) * gb[k] * gb[k];
                b[k] -= rate * (mb[k] / bias1) / (std::sqrt (vb[k] / bias2) + 1e-8);
            }
        }

        trained = std::make_shared<Classifier>();
        trained->families = families;
        trained->weights.resize (w.size());
        trained->bias.resize (c);
        for (size_t q = 0; q < w.size(); ++q)
            trained->weights[q] = (float) w[q];
        for (size_t k = 0; k < c; ++k)
            trained->bias[k] = (float) b[k];
    }

    const juce::ScopedLock sl (lock);
    classifier = trained;
    trainedAt = changesNow;
    return true;
}

GenreMemory::Vote GenreMemory::classify (const std::vector<float>& embedding) const
{
    std::shared_ptr<const Classifier> model;
    {
        const juce::ScopedLock sl (lock);
        model = classifier;
    }
    const auto unit = prepared (embedding);
    if (model == nullptr || unit.empty())
        return {};

    const auto c = model->families.size();
    const auto d = model->weights.size() / c;
    if (d != unit.size())
        return {};

    std::vector<double> logits (c);
    for (size_t k = 0; k < c; ++k)
    {
        double sum = model->bias[k];
        for (size_t j = 0; j < d; ++j)
            sum += (double) model->weights[k * d + j] * unit[j];
        logits[k] = sum;
    }
    const auto top = *std::max_element (logits.begin(), logits.end());
    double total = 0.0;
    for (auto& l : logits)
        total += (l = std::exp (l - top));

    Vote v;
    for (size_t k = 0; k < c; ++k)
        v.families.emplace_back (model->families[k], logits[k] / total);
    std::sort (v.families.begin(), v.families.end(), [] (const auto& a, const auto& b) { return a.second > b.second; });
    return v;
}

} // namespace bati::genre
