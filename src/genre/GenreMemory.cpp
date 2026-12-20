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

    // int8 with one scale: 512 bytes a track instead of 2 KB, cosine error < 0.001.
    juce::MemoryBlock pack (const std::vector<float>& unit, float& scale)
    {
        float peak = 0.0f;
        for (auto x : unit)
            peak = std::max (peak, std::abs (x));
        scale = peak > 0.0f ? peak / 127.0f : 1.0f;

        juce::MemoryBlock block (unit.size());
        auto* bytes = static_cast<signed char*> (block.getData());
        for (size_t i = 0; i < unit.size(); ++i)
            bytes[i] = (signed char) juce::roundToInt (unit[i] / scale);
        return block;
    }

    std::vector<float> unpack (const juce::MemoryBlock& block, float scale)
    {
        std::vector<float> v (block.getSize());
        const auto* bytes = static_cast<const signed char*> (block.getData());
        for (size_t i = 0; i < v.size(); ++i)
            v[i] = bytes[i] * scale;
        return normalised (v);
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
    auto unit = normalised (embedding);
    if (unit.empty())
        return;

    float scale = 1.0f;
    const auto block = pack (unit, scale);
    Database::Statement insert (db, "INSERT OR REPLACE INTO genre_embeddings (path, version, scale, data)"
                                    " VALUES (?, ?, ?, ?);");
    insert.bind (1, file.getFullPathName()).bind (2, (juce::int64) version).bind (3, (double) scale).bind (4, block);
    insert.run();

    const juce::ScopedLock sl (lock);
    entries[file.getFullPathName()].unit = unpack (block, scale); // what a restart would read
}

void GenreMemory::forget (const juce::File& file)
{
    Database::Statement remove (db, "DELETE FROM genre_embeddings WHERE path = ?;");
    remove.bind (1, file.getFullPathName());
    remove.run();

    const juce::ScopedLock sl (lock);
    entries.erase (file.getFullPathName());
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
    const auto unit = normalised (embedding);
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
            for (size_t i = 0; i < unit.size(); ++i)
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

} // namespace bati::genre
