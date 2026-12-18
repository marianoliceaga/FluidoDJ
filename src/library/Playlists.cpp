#include "library/Playlists.h"

#include <algorithm>
#include <set>

namespace bati
{

juce::Array<juce::File> PlaylistTree::getAllTracks() const
{
    juce::Array<juce::File> all;
    all.addArray (tracks);

    for (const auto& child : children)
        for (const auto& f : child.getAllTracks())
            all.addIfNotAlreadyThere (f);

    return all;
}

Playlists::Playlists (Database& database)
    : db (database)
{
    db.execute ("CREATE TABLE IF NOT EXISTS playlist_nodes (id INTEGER PRIMARY KEY, parent INTEGER, name TEXT, folder INTEGER);");
    db.execute ("CREATE TABLE IF NOT EXISTS playlist_entries (playlist INTEGER, position INTEGER, path TEXT,"
                " PRIMARY KEY (playlist, position));");
}

std::vector<Playlists::Node> Playlists::getChildren (juce::int64 parent) const
{
    std::vector<Node> nodes;
    Database::Statement query (db, "SELECT id, parent, name, folder FROM playlist_nodes WHERE parent = ?;");
    query.bind (1, parent);

    while (query.step())
        nodes.push_back ({ query.getInt (0), query.getInt (1), query.getString (2), query.getInt (3) != 0 });

    std::sort (nodes.begin(), nodes.end(), [] (const Node& a, const Node& b)
    {
        if (a.folder != b.folder)
            return a.folder;
        const auto c = a.name.compareNatural (b.name);
        return c != 0 ? c < 0 : a.id < b.id;
    });

    return nodes;
}

std::optional<Playlists::Node> Playlists::getNode (juce::int64 id) const
{
    Database::Statement query (db, "SELECT id, parent, name, folder FROM playlist_nodes WHERE id = ?;");
    query.bind (1, id);

    if (query.step())
        return Node { query.getInt (0), query.getInt (1), query.getString (2), query.getInt (3) != 0 };

    return std::nullopt;
}

juce::String Playlists::uniqueName (juce::int64 parent, const juce::String& name, juce::int64 except) const
{
    const auto base = name.trim().isNotEmpty() ? name.trim() : juce::String ("Playlist");
    juce::StringArray taken;
    for (const auto& n : getChildren (parent))
        if (n.id != except)
            taken.add (n.name.toLowerCase());

    auto candidate = base;
    for (int i = 2; taken.contains (candidate.toLowerCase()); ++i)
        candidate = base + " " + juce::String (i);

    return candidate;
}

juce::int64 Playlists::create (juce::int64 parent, const juce::String& name, bool folder, bool notify)
{
    if (parent != 0)
    {
        const auto p = getNode (parent);
        if (! p || ! p->folder)
            return 0;
    }

    Database::Statement (db, "INSERT INTO playlist_nodes (parent, name, folder) VALUES (?, ?, ?);")
        .bind (1, parent)
        .bind (2, uniqueName (parent, name))
        .bind (3, (juce::int64) (folder ? 1 : 0))
        .run();

    const auto id = db.lastInsertId();
    if (notify)
        sendChangeMessage();
    return id;
}

juce::int64 Playlists::createPlaylist (juce::int64 parent, const juce::String& name) { return create (parent, name, false, true); }
juce::int64 Playlists::createFolder (juce::int64 parent, const juce::String& name)   { return create (parent, name, true, true); }

bool Playlists::rename (juce::int64 id, const juce::String& name)
{
    const auto node = getNode (id);
    if (! node || name.trim().isEmpty())
        return false;

    Database::Statement (db, "UPDATE playlist_nodes SET name = ? WHERE id = ?;")
        .bind (1, uniqueName (node->parent, name, id))
        .bind (2, id)
        .run();
    sendChangeMessage();
    return true;
}

void Playlists::remove (juce::int64 id)
{
    // Collect the node and everything under it.
    std::vector<juce::int64> doomed { id };
    for (size_t i = 0; i < doomed.size(); ++i)
        for (const auto& child : getChildren (doomed[i]))
            doomed.push_back (child.id);

    db.transaction ([&]
    {
        Database::Statement node (db, "DELETE FROM playlist_nodes WHERE id = ?;");
        Database::Statement entries (db, "DELETE FROM playlist_entries WHERE playlist = ?;");

        for (const auto d : doomed)
        {
            node.bind (1, d).run();
            node.reset();
            entries.bind (1, d).run();
            entries.reset();
        }
    });

    sendChangeMessage();
}

bool Playlists::isInside (juce::int64 node, juce::int64 ancestor) const
{
    for (auto current = node; current != 0;)
    {
        if (current == ancestor)
            return true;

        const auto n = getNode (current);
        if (! n)
            return false;
        current = n->parent;
    }

    return ancestor == 0;
}

bool Playlists::move (juce::int64 id, juce::int64 newParent)
{
    const auto node = getNode (id);
    if (! node || node->parent == newParent)
        return false;

    if (newParent != 0)
    {
        const auto parent = getNode (newParent);
        if (! parent || ! parent->folder || isInside (newParent, id))
            return false;
    }

    Database::Statement (db, "UPDATE playlist_nodes SET parent = ?, name = ? WHERE id = ?;")
        .bind (1, newParent)
        .bind (2, uniqueName (newParent, node->name, id))
        .bind (3, id)
        .run();
    sendChangeMessage();
    return true;
}

//==============================================================================
juce::Array<juce::File> Playlists::getTracks (juce::int64 playlist) const
{
    juce::Array<juce::File> files;
    Database::Statement query (db, "SELECT path FROM playlist_entries WHERE playlist = ? ORDER BY position;");
    query.bind (1, playlist);

    while (query.step())
        files.add (juce::File (query.getString (0)));

    return files;
}

int Playlists::getNumTracks (juce::int64 playlist) const
{
    Database::Statement query (db, "SELECT COUNT(*) FROM playlist_entries WHERE playlist = ?;");
    query.bind (1, playlist);
    return query.step() ? (int) query.getInt (0) : 0;
}

void Playlists::writeTracks (juce::int64 playlist, const juce::Array<juce::File>& files)
{
    db.transaction ([&]
    {
        Database::Statement (db, "DELETE FROM playlist_entries WHERE playlist = ?;").bind (1, playlist).run();
        Database::Statement insert (db, "INSERT INTO playlist_entries (playlist, position, path) VALUES (?, ?, ?);");
        std::set<juce::String> seen;
        juce::int64 position = 0;

        for (const auto& f : files)
        {
            const auto path = f.getFullPathName();
            if (path.isEmpty() || ! seen.insert (path).second)
                continue;

            insert.bind (1, playlist).bind (2, position++).bind (3, path).run();
            insert.reset();
        }
    });
}

void Playlists::setTracks (juce::int64 playlist, const juce::Array<juce::File>& files)
{
    writeTracks (playlist, files);
    sendChangeMessage();
}

int Playlists::addTracks (juce::int64 playlist, const juce::Array<juce::File>& files, int insertAt)
{
    const auto node = getNode (playlist);
    if (! node || node->folder)
        return 0;

    auto current = getTracks (playlist);
    juce::Array<juce::File> added;
    for (const auto& f : files)
        if (! current.contains (f) && ! added.contains (f) && f != juce::File())
            added.add (f);

    if (added.isEmpty())
        return 0;

    if (! juce::isPositiveAndBelow (insertAt, current.size() + 1))
        insertAt = current.size();

    for (int i = 0; i < added.size(); ++i)
        current.insert (insertAt + i, added[i]);

    setTracks (playlist, current);
    return added.size();
}

void Playlists::removeEntries (juce::int64 playlist, std::vector<int> positions)
{
    auto current = getTracks (playlist);
    std::sort (positions.begin(), positions.end());
    positions.erase (std::unique (positions.begin(), positions.end()), positions.end());

    for (auto it = positions.rbegin(); it != positions.rend(); ++it)
        if (juce::isPositiveAndBelow (*it, current.size()))
            current.remove (*it);

    setTracks (playlist, current);
}

juce::Array<juce::File> Playlists::moved (const juce::Array<juce::File>& tracks, std::vector<int> positions, int insertBefore)
{
    std::sort (positions.begin(), positions.end());
    positions.erase (std::unique (positions.begin(), positions.end()), positions.end());
    positions.erase (std::remove_if (positions.begin(), positions.end(),
                                     [&] (int p) { return ! juce::isPositiveAndBelow (p, tracks.size()); }),
                     positions.end());

    insertBefore = juce::jlimit (0, tracks.size(), insertBefore);

    juce::Array<juce::File> moving, rest;
    int target = insertBefore;

    for (int i = 0; i < tracks.size(); ++i)
    {
        if (std::binary_search (positions.begin(), positions.end(), i))
        {
            moving.add (tracks[i]);
            if (i < insertBefore)
                --target; // the gap it leaves is before the drop point
        }
        else
        {
            rest.add (tracks[i]);
        }
    }

    for (int i = 0; i < moving.size(); ++i)
        rest.insert (target + i, moving[i]);

    return rest;
}

void Playlists::moveEntries (juce::int64 playlist, std::vector<int> positions, int insertBefore)
{
    setTracks (playlist, moved (getTracks (playlist), std::move (positions), insertBefore));
}

//==============================================================================
PlaylistTree Playlists::exportTree (juce::int64 id) const
{
    PlaylistTree tree;
    const auto node = getNode (id);
    if (! node)
        return tree;

    tree.name = node->name;
    tree.folder = node->folder;

    if (node->folder)
        for (const auto& child : getChildren (id))
            tree.children.push_back (exportTree (child.id));
    else
        tree.tracks = getTracks (id);

    return tree;
}

juce::int64 Playlists::importNode (juce::int64 parent, const PlaylistTree& tree)
{
    const auto id = create (parent, tree.name, tree.folder, false);
    if (id == 0)
        return 0;

    if (tree.folder)
        for (const auto& child : tree.children)
            importNode (id, child);
    else
        writeTracks (id, tree.tracks);

    return id;
}

juce::int64 Playlists::importTree (juce::int64 parent, const PlaylistTree& tree)
{
    juce::int64 id = 0;
    db.transaction ([&] { id = importNode (parent, tree); });
    sendChangeMessage();
    return id;
}

} // namespace bati
