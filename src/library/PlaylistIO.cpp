#include "library/PlaylistIO.h"

#include "library/CollectionImporter.h"

namespace bati::PlaylistIO
{

//== M3U =========================================================================
juce::Array<juce::File> parseM3u (const juce::String& text, const juce::File& folder)
{
    juce::Array<juce::File> files;

    for (auto line : juce::StringArray::fromLines (text))
    {
        line = line.trim();
        if (line.isEmpty() || line.startsWithChar ('#'))
            continue;

        if (line.startsWithIgnoreCase ("file:"))
        {
            files.add (CollectionImporter::fileFromUrl (line));
            continue;
        }

        if (line.contains ("://")) // a stream address: not a file
            continue;

       #if ! JUCE_WINDOWS
        line = line.replaceCharacter ('\\', '/');
       #endif

        files.add (juce::File::isAbsolutePath (line) ? juce::File (line) : folder.getChildFile (line));
    }

    return files;
}

juce::Array<juce::File> readM3u (const juce::File& file)
{
    juce::MemoryBlock data;
    if (! file.loadFileAsData (data))
        return {};

    // M3U8 and most M3U files are UTF-8; older Windows ones are in the ANSI code page
    // (taken as Latin-1 / Windows-1252 here).
    juce::String text;
    auto* bytes = static_cast<const char*> (data.getData());
    auto size = data.getSize();

    if (size >= 3 && (unsigned char) bytes[0] == 0xef && (unsigned char) bytes[1] == 0xbb && (unsigned char) bytes[2] == 0xbf)
    {
        bytes += 3;
        size -= 3;
    }

    if (juce::CharPointer_UTF8::isValidString (bytes, (int) size))
    {
        text = juce::String::fromUTF8 (bytes, (int) size);
    }
    else
    {
        for (size_t i = 0; i < size; ++i)
            text += (juce::juce_wchar) (unsigned char) bytes[i];
    }

    return parseM3u (text, file.getParentDirectory());
}

juce::String toM3u (const std::vector<TrackInfo>& tracks)
{
    juce::String text ("#EXTM3U\r\n");

    for (const auto& t : tracks)
    {
        if (t.isStreamed() || t.file == juce::File())
            continue;

        text << "#EXTINF:" << (t.duration > 0.0 ? juce::roundToInt (t.duration) : -1) << "," << t.getDisplayName() << "\r\n"
             << t.file.getFullPathName() << "\r\n";
    }

    return text;
}

//== Traktor =====================================================================
juce::String traktorKey (const juce::File& file)
{
    auto folder = file.getParentDirectory().getFullPathName().replaceCharacter ('\\', '/');
    juce::String volume;

    if (folder.length() >= 2 && folder[1] == ':')
    {
        volume = folder.substring (0, 2);
        folder = folder.substring (2);
    }

    juce::StringArray parts;
    parts.addTokens (folder, "/", {});
    parts.removeEmptyStrings();

    return volume + "/:" + parts.joinIntoString ("/:") + (parts.isEmpty() ? "" : "/:") + file.getFileName();
}

juce::File fileFromTraktorKey (const juce::String& key)
{
    // Split on the two-character separator "/:".
    juce::StringArray parts;
    for (auto rest = key;;)
    {
        const auto at = rest.indexOf ("/:");
        if (at < 0) { parts.add (rest); break; }
        parts.add (rest.substring (0, at));
        rest = rest.substring (at + 2);
    }

    if (parts.size() < 2 || parts[parts.size() - 1].isEmpty())
        return {};

    const auto volume = parts[0];
    parts.remove (0);

    if (volume.endsWithChar (':')) // "D:"
        return juce::File (volume + "\\" + parts.joinIntoString ("\\"));

   #if JUCE_WINDOWS
    return {};
   #else
    // "Macintosh HD": the startup disk, or the disk of that name under /Volumes.
    const juce::File onStartup ("/" + parts.joinIntoString ("/"));
    if (volume.isNotEmpty() && ! onStartup.exists())
        if (const juce::File other ("/Volumes/" + volume + "/" + parts.joinIntoString ("/")); other.exists())
            return other;
    return onStartup;
   #endif
}

namespace
{
    void readNode (const juce::XmlElement& node, PlaylistTree& into)
    {
        const auto* subnodes = node.getChildByName ("SUBNODES");
        if (subnodes == nullptr)
            return;

        for (auto* child : subnodes->getChildWithTagNameIterator ("NODE"))
        {
            const auto type = child->getStringAttribute ("TYPE");
            const auto name = child->getStringAttribute ("NAME");

            if (type == "FOLDER")
            {
                PlaylistTree folder;
                folder.name = name;
                folder.folder = true;
                readNode (*child, folder);
                into.children.push_back (std::move (folder));
            }
            else if (type == "PLAYLIST" || type == "SMARTLIST")
            {
                if (name == "_LOOPS" || name == "_RECORDINGS")
                    continue;

                const auto* list = child->getChildByName ("PLAYLIST");
                if (list == nullptr || type == "SMARTLIST")
                    continue; // smartlists hold a search, not tracks

                PlaylistTree playlist;
                playlist.name = name;

                for (auto* entry : list->getChildWithTagNameIterator ("ENTRY"))
                    if (const auto* key = entry->getChildByName ("PRIMARYKEY"))
                        if (key->getStringAttribute ("TYPE", "TRACK") == "TRACK")
                            if (const auto f = fileFromTraktorKey (key->getStringAttribute ("KEY")); f != juce::File())
                                playlist.tracks.add (f);

                into.children.push_back (std::move (playlist));
            }
        }
    }

    void writeNode (const PlaylistTree& tree, juce::XmlElement& subnodes)
    {
        auto* node = subnodes.createNewChildElement ("NODE");
        node->setAttribute ("TYPE", tree.folder ? "FOLDER" : "PLAYLIST");
        node->setAttribute ("NAME", tree.name);

        if (tree.folder)
        {
            auto* children = node->createNewChildElement ("SUBNODES");
            children->setAttribute ("COUNT", (int) tree.children.size());
            for (const auto& child : tree.children)
                writeNode (child, *children);
            return;
        }

        auto* list = node->createNewChildElement ("PLAYLIST");
        list->setAttribute ("ENTRIES", tree.tracks.size());
        list->setAttribute ("TYPE", "LIST");
        list->setAttribute ("UUID", juce::Uuid().toString());

        for (const auto& f : tree.tracks)
        {
            auto* key = list->createNewChildElement ("ENTRY")->createNewChildElement ("PRIMARYKEY");
            key->setAttribute ("TYPE", "TRACK");
            key->setAttribute ("KEY", traktorKey (f));
        }
    }
}

PlaylistTree readTraktor (const juce::XmlElement& nml, const juce::String& name)
{
    PlaylistTree tree;
    tree.name = name;
    tree.folder = true;

    if (const auto* playlists = nml.getChildByName ("PLAYLISTS"))
        if (const auto* root = playlists->getChildByName ("NODE"))
            readNode (*root, tree);

    return tree;
}

std::unique_ptr<juce::XmlElement> toTraktor (const PlaylistTree& tree, const std::vector<CollectionExporter::Track>& tracks)
{
    auto nml = CollectionExporter::toTraktor (tracks);

    if (auto* playlists = nml->getChildByName ("PLAYLISTS"))
    {
        if (auto* root = playlists->getChildByName ("NODE"))
        {
            root->deleteAllChildElements();
            auto* subnodes = root->createNewChildElement ("SUBNODES");
            subnodes->setAttribute ("COUNT", 1);
            writeNode (tree, *subnodes);
        }
    }

    return nml;
}

} // namespace bati::PlaylistIO
