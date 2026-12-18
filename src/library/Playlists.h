#pragma once

#include <juce_events/juce_events.h>

#include "library/Database.h"

#include <optional>
#include <vector>

namespace bati
{

/** A playlist or folder tree as it travels between files and the database (import and
    export): folders hold nodes, playlists hold tracks in their order. */
struct PlaylistTree
{
    juce::String name;
    bool folder = false;
    std::vector<PlaylistTree> children;  // folders
    juce::Array<juce::File> tracks;      // playlists

    /** Every track of a playlist, or of every playlist under a folder (repeats kept once). */
    juce::Array<juce::File> getAllTracks() const;
};

/** The user's playlists and playlist folders, as in Traktor's browser tree. Playlists hold
    file paths in a manual order; a file shows up at most once in a playlist. Kept in the
    library database. Sends a change message whenever anything changes. */
class Playlists : public juce::ChangeBroadcaster
{
public:
    struct Node
    {
        juce::int64 id = 0;
        juce::int64 parent = 0;   // 0 = the top of the tree
        juce::String name;
        bool folder = false;
    };

    explicit Playlists (Database&);

    /** The nodes inside a folder (0 = the top), folders first, then by name. */
    std::vector<Node> getChildren (juce::int64 parent) const;
    std::optional<Node> getNode (juce::int64 id) const;

    /** Creates a playlist or folder; the name is made unique among its siblings
        ("New playlist 2"). Returns its id, or 0 if the parent is not a folder. */
    juce::int64 createPlaylist (juce::int64 parent, const juce::String& name);
    juce::int64 createFolder (juce::int64 parent, const juce::String& name);

    /** False if the name is empty. */
    bool rename (juce::int64 id, const juce::String& name);

    /** Deletes a node, and for a folder everything inside it. Files are never touched. */
    void remove (juce::int64 id);

    /** Moves a node into another folder (0 = the top). False for a move into itself or
        into one of its own subfolders, or into a playlist. */
    bool move (juce::int64 id, juce::int64 newParent);

    /** True if node is ancestor or inside it. */
    bool isInside (juce::int64 node, juce::int64 ancestor) const;

    //== Tracks of a playlist =======================================================
    juce::Array<juce::File> getTracks (juce::int64 playlist) const;
    int getNumTracks (juce::int64 playlist) const;

    /** Adds files at a position (-1 = the end); files already in the playlist are skipped.
        Returns how many were added. */
    int addTracks (juce::int64 playlist, const juce::Array<juce::File>&, int insertAt = -1);

    /** Removes the entries at these positions (0-based). */
    void removeEntries (juce::int64 playlist, std::vector<int> positions);

    /** Moves the entries at these positions, keeping their order, so that they start
        where the entry at insertBefore was (size = the end). */
    void moveEntries (juce::int64 playlist, std::vector<int> positions, int insertBefore);

    /** Replaces a playlist's tracks (duplicates dropped). */
    void setTracks (juce::int64 playlist, const juce::Array<juce::File>&);

    //== Import and export =========================================================
    /** The node with everything under it. */
    PlaylistTree exportTree (juce::int64 id) const;

    /** Adds the tree inside a folder (0 = the top); names are made unique among their
        siblings. Returns the id of the new top node. */
    juce::int64 importTree (juce::int64 parent, const PlaylistTree&);

    /** Pure helper for moveEntries (tests). */
    static juce::Array<juce::File> moved (const juce::Array<juce::File>&, std::vector<int> positions, int insertBefore);

private:
    juce::int64 create (juce::int64 parent, const juce::String& name, bool folder, bool notify);
    juce::String uniqueName (juce::int64 parent, const juce::String& name, juce::int64 except = 0) const;
    void writeTracks (juce::int64 playlist, const juce::Array<juce::File>&);
    juce::int64 importNode (juce::int64 parent, const PlaylistTree&);

    Database& db;

    JUCE_DECLARE_NON_COPYABLE (Playlists)
};

} // namespace bati
