#include "ui/LibraryPanel.h"

#include "library/CollectionImporter.h"
#include "library/PlaylistIO.h"
#include "library/TagReader.h"
#include "ui/BatiLookAndFeel.h"

namespace bati
{

namespace
{
    constexpr int treeWidth = 220;
    constexpr int toolbarHeight = 30;
    constexpr int footerHeight = 24;
    constexpr int searchDelayMs = 450;
    constexpr int minSearchLength = 2;
    constexpr const char* nodeDragPrefix = "playlistnode:";

    /** "5:07", or "1:02:33" for sets longer than an hour. */
    juce::String formatDuration (double seconds)
    {
        const auto total = juce::roundToInt (seconds);
        const auto rest = juce::String (total % 60).paddedLeft ('0', 2);

        if (total >= 3600)
            return juce::String (total / 3600) + ":" + juce::String ((total / 60) % 60).paddedLeft ('0', 2) + ":" + rest;

        return juce::String (total / 60) + ":" + rest;
    }

    const juce::Colour compatibleTint { 0xff3ddc97 };

    void drawKeyChip (juce::Graphics& g, juce::Rectangle<float> area, const MusicalKey& key, KeyNotation notation, float scale)
    {
        if (! key.isValid())
            return;

        const auto chip = area.reduced (3.0f, 3.0f);
        g.setColour (key.getColour());
        g.fillRoundedRectangle (chip, 4.0f);
        g.setColour (Palette::background);
        g.setFont (juce::FontOptions (12.0f * scale, juce::Font::bold));
        g.drawText (key.toString (notation), chip, juce::Justification::centred);
    }

    void drawCheck (juce::Graphics& g, juce::Rectangle<float> area, juce::Colour colour)
    {
        const auto r = area.withSizeKeepingCentre (10.0f, 10.0f);
        juce::Path tick;
        tick.startNewSubPath (r.getX(), r.getCentreY());
        tick.lineTo (r.getX() + r.getWidth() * 0.4f, r.getBottom());
        tick.lineTo (r.getRight(), r.getY());
        g.setColour (colour);
        g.strokePath (tick, juce::PathStrokeType (2.0f));
    }

    /** The letter of a deck the track is on, in the deck's colour. */
    void drawDeckLetter (juce::Graphics& g, juce::Rectangle<float> area, int deck)
    {
        const auto chip = area.withSizeKeepingCentre (14.0f, 14.0f);
        g.setColour (deck == 0 ? Palette::deckA : Palette::deckB);
        g.fillRoundedRectangle (chip, 3.0f);
        g.setColour (Palette::background);
        g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
        g.drawText (deck == 0 ? "A" : "B", chip, juce::Justification::centred);
    }

    juce::Colour rowColour (int row, bool selected, bool compatible)
    {
        auto colour = row % 2 == 0 ? Palette::background : Palette::background.brighter (0.03f);

        if (compatible)
            colour = colour.interpolatedWith (compatibleTint, 0.13f);

        return selected ? Palette::deckA.withAlpha (0.35f) : colour;
    }

    int compareNumbers (double a, double b) { return a < b ? -1 : (a > b ? 1 : 0); }
}

//== Tree ========================================================================
class LibraryPanel::TreeNode : public juce::TreeViewItem
{
public:
    enum class Kind { root, collection, playlistsRoot, playlistFolder, playlist, explorerRoot, explorerFolder,
                      historyRoot, session, albumWall, streamingRoot, account, trending, search, offline };

    TreeNode (LibraryPanel& p, Kind k) : panel (p), kind (k) {}

    LibraryPanel& panel;
    const Kind kind;
    juce::int64 id = 0;                    // playlist / folder / session
    juce::File file;                       // explorer folders
    StreamingProvider* provider = nullptr; // streaming rows
    juce::String label;                    // fixed names (explorer folders, playlists)
    int count = -1;                        // tracks in a playlist, -1 = not shown

    bool isPlaylistNode() const { return kind == Kind::playlist || kind == Kind::playlistFolder; }
    bool isPlaylistFolder() const { return kind == Kind::playlistFolder || kind == Kind::playlistsRoot; }

    bool mightContainSubItems() override
    {
        switch (kind)
        {
            case Kind::playlistsRoot:
            case Kind::playlistFolder:
            case Kind::historyRoot:
            case Kind::streamingRoot:
            case Kind::explorerRoot:   return true;
            case Kind::explorerFolder: return ! explored || getNumSubItems() > 0;
            default:                   return false;
        }
    }

    bool canBeSelected() const override { return kind != Kind::root && kind != Kind::account; }
    int getItemHeight() const override { return panel.rowHeight; }

    juce::String getUniqueName() const override
    {
        switch (kind)
        {
            case Kind::playlist:
            case Kind::playlistFolder: return "pl" + juce::String (id);
            case Kind::session:        return "s" + juce::String (id);
            case Kind::explorerFolder: return "f" + file.getFullPathName();
            case Kind::account:
            case Kind::trending:
            case Kind::search:
            case Kind::offline:        return juce::String ((int) kind) + (provider != nullptr ? provider->getName() : juce::String());
            default:                   return "k" + juce::String ((int) kind);
        }
    }

    juce::String getText() const
    {
        using namespace juce;
        const auto dot = String::fromUTF8 (" \xc2\xb7 ");

        switch (kind)
        {
            case Kind::root:           return {};
            case Kind::collection:     return TRANS ("Collection") + " (" + String ((int) panel.library.getTracks().size()) + ")";
            case Kind::playlistsRoot:  return TRANS ("Playlists");
            case Kind::explorerRoot:   return TRANS ("Explorer");
            case Kind::historyRoot:    return TRANS ("History");
            case Kind::albumWall:      return "AlbumWall";
            case Kind::streamingRoot:  return "Streaming";
            case Kind::playlistFolder:
            case Kind::explorerFolder: return label;
            case Kind::playlist:       return label + (count >= 0 ? " (" + String (count) + ")" : String());
            case Kind::trending:       return provider->getName() + dot + TRANS ("Trending");
            case Kind::search:         return provider->getName() + dot + TRANS ("Search");
            case Kind::offline:        return provider->getName() + dot + TRANS ("Offline") + " ("
                                            + String ((int) panel.streaming.getOfflineTracks (*provider).size()) + ")";
            case Kind::account:
            {
                const auto account = provider->getAccount();
                auto text = provider->getName() + dot;
                if (! account.signedIn)
                    return text + TRANS ("Sign in");
                return text + (account.user.isNotEmpty() ? account.user : TRANS ("Signed in"))
                            + (account.plan.isNotEmpty() ? " (" + account.plan + ")" : String());
            }
            case Kind::session:
            {
                const auto it = std::find_if (panel.sessions.begin(), panel.sessions.end(), [this] (const auto& s) { return s.id == id; });
                if (it == panel.sessions.end())
                    return {};
                const auto isCurrent = it->id == panel.history.getCurrentSession();
                return (isCurrent ? TRANS ("Current session") : it->started.formatted ("%d/%m/%Y %H:%M"))
                         + " (" + String (it->numPlays) + ")";
            }
        }

        return {};
    }

    void paintItem (juce::Graphics& g, int width, int height) override
    {
        const auto area = juce::Rectangle<int> (0, 0, width, height);

        if (isSelected())
        {
            g.setColour (Palette::accent.withAlpha (0.18f));
            g.fillRect (area);
        }

        const auto topLevel = getParentItem() == panel.treeRoot.get();
        auto colour = Palette::text;
        if (kind == Kind::albumWall)
            colour = Palette::albumWall;
        else if (kind == Kind::account)
            colour = provider->getAccount().signedIn ? Palette::textDim : Palette::accent;
        else if (kind == Kind::session && id != panel.history.getCurrentSession())
            colour = Palette::textDim;

        g.setColour (colour);
        g.setFont (juce::FontOptions ((topLevel ? 14.0f : 13.0f) * panel.textScale, topLevel || kind == Kind::account ? juce::Font::bold : juce::Font::plain));

        auto text = area.reduced (4, 0);
        if (kind == Kind::playlistFolder || kind == Kind::explorerFolder)
        {
            // A small folder shape before the name.
            const auto icon = text.removeFromLeft (16).toFloat().withSizeKeepingCentre (13.0f, 10.0f);
            g.setColour (Palette::textDim);
            g.drawRoundedRectangle (icon, 1.5f, 1.2f);
            g.fillRect (icon.withHeight (2.5f).withWidth (6.0f).translated (0.0f, -1.5f));
            g.setColour (colour);
            text.removeFromLeft (4);
        }

        g.drawText (getText(), text, juce::Justification::centredLeft, true);
    }

    void itemOpennessChanged (bool isNowOpen) override
    {
        if (isNowOpen && (kind == Kind::explorerFolder || kind == Kind::explorerRoot))
            explore();

        if (! panel.updatingTree)
            panel.saveTreeState();
    }

    void itemSelectionChanged (bool isNowSelected) override
    {
        if (isNowSelected && ! panel.updatingTree)
            show();
    }

    void itemClicked (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu())
        {
            if (isPlaylistNode() || kind == Kind::playlistsRoot)
                panel.showPlaylistMenu (id, kind != Kind::playlist);
            else if (kind == Kind::explorerFolder)
                panel.showExplorerMenu (file);
            return;
        }

        if (kind == Kind::account)
            panel.showAccount (*provider);
        else if (isSelected() && (kind == Kind::trending || kind == Kind::offline || kind == Kind::session))
            show(); // clicking the list shown again refreshes it
    }

    /** Shows this node's tracks (or tab) on the right. */
    void show()
    {
        switch (kind)
        {
            case Kind::collection:     panel.showCollection(); break;
            case Kind::playlist:       panel.showPlaylist (id); break;
            case Kind::explorerFolder: panel.showExplorer (file); break;
            case Kind::session:        panel.showSession (id); break;
            case Kind::albumWall:      panel.showAlbumWall(); break;
            case Kind::trending:       panel.showStream (*provider, View::streamTrending); break;
            case Kind::search:         panel.showStream (*provider, View::streamSearch); break;
            case Kind::offline:        panel.showStream (*provider, View::streamOffline); break;
            case Kind::historyRoot:
                if (! panel.sessions.empty())
                    panel.showSession (panel.sessions.front().id);
                break;
            default:                   break;
        }
    }

    /** Explorer: the folders inside (read when first opened). */
    void explore()
    {
        if (explored && kind == Kind::explorerFolder)
            return;

        explored = true;
        clearSubItems();

        juce::Array<juce::File> folders;

        if (kind == Kind::explorerRoot)
        {
            // The music folders, the user's Music folder, then every drive.
            for (const auto& f : panel.library.getFolders())
                folders.addIfNotAlreadyThere (f);
            folders.addIfNotAlreadyThere (juce::File::getSpecialLocation (juce::File::userMusicDirectory));
            juce::Array<juce::File> roots;
            juce::File::findFileSystemRoots (roots);
            for (const auto& r : roots)
                folders.addIfNotAlreadyThere (r);
        }
        else
        {
            for (const auto& entry : juce::RangedDirectoryIterator (file, false, "*", juce::File::findDirectories))
                if (! entry.isHidden())
                    folders.add (entry.getFile());

            std::sort (folders.begin(), folders.end(), [] (const juce::File& a, const juce::File& b)
                       { return a.getFileName().compareNatural (b.getFileName()) < 0; });
        }

        for (const auto& f : folders)
        {
            if (! f.isDirectory())
                continue;

            auto* child = new TreeNode (panel, Kind::explorerFolder);
            child->file = f;
            child->label = kind == Kind::explorerRoot ? f.getFullPathName() : f.getFileName();
            addSubItem (child);
        }

        treeHasChanged();
    }

    juce::var getDragSourceDescription() override
    {
        return isPlaylistNode() ? juce::var (juce::String (nodeDragPrefix) + juce::String (id)) : juce::var();
    }

    bool isInterestedInDragSource (const juce::DragAndDropTarget::SourceDetails& details) override
    {
        const auto text = details.description.toString();

        if (text.startsWith (dragPrefix))
            return kind == Kind::playlist;

        if (text.startsWith (nodeDragPrefix) && isPlaylistFolder())
        {
            const auto moving = text.fromFirstOccurrenceOf (nodeDragPrefix, false, false).getLargeIntValue();
            return id == 0 || ! panel.playlists.isInside (id, moving);
        }

        return false;
    }

    void itemDropped (const juce::DragAndDropTarget::SourceDetails& details, int) override
    {
        const auto text = details.description.toString();

        if (text.startsWith (nodeDragPrefix))
        {
            panel.playlists.move (text.fromFirstOccurrenceOf (nodeDragPrefix, false, false).getLargeIntValue(), id);
            return;
        }

        if (kind != Kind::playlist)
            return;

        // Rows dragged from the track table bring every selected track; other tables one.
        const auto* source = details.sourceComponent.get();
        const auto fromTracks = source != nullptr && (source == &panel.collectionTable || panel.collectionTable.isParentOf (source));
        const auto files = fromTracks ? panel.getSelectedFiles()
                                      : juce::Array<juce::File> { juce::File (text.fromFirstOccurrenceOf (dragPrefix, false, false)) };
        panel.addToPlaylist (id, files);
    }

private:
    bool explored = false;
};

//== Track table header: column chooser with "Restore default columns" ===========
class LibraryPanel::TrackHeader : public juce::TableHeaderComponent
{
public:
    explicit TrackHeader (LibraryPanel& p) : panel (p) {}

    static constexpr int restoreDefaults = 0x7f00;

    void addMenuItems (juce::PopupMenu& menu, int columnIdClicked) override
    {
        juce::TableHeaderComponent::addMenuItems (menu, columnIdClicked);
        menu.addSeparator();
        menu.addItem (restoreDefaults, TRANS ("Restore default columns"));
    }

    void reactToMenuItem (int menuReturnId, int columnIdClicked) override
    {
        if (menuReturnId == restoreDefaults)
        {
            setDefaults();
            panel.retranslate();
            panel.applyViewColumns();
        }
        else
            juce::TableHeaderComponent::reactToMenuItem (menuReturnId, columnIdClicked);
    }

    /** Traktor-like defaults: Title, Artist, Album, Genre, BPM, Key, Length, Last played. */
    void setDefaults()
    {
        removeAllColumns();

        using F = juce::TableHeaderComponent::ColumnPropertyFlags;
        const int choosable = F::visible | F::resizable | F::sortable | F::draggable | F::appearsOnColumnMenu;
        const int hidden = choosable & ~F::visible;

        addColumn ({}, colPlayed, 46, 46, 46, F::visible);
        addColumn ("#", colIndex, 44, 36, 80, F::resizable | F::sortable); // shown in playlists only
        addColumn ("Title", colTitle, 300, 60, 3000, choosable);
        addColumn ("Artist", colArtist, 200, 60, 2000, choosable);
        addColumn ("Album", colAlbum, 180, 60, 2000, choosable);
        addColumn ("Genre", colGenre, 130, 60, 400, choosable);
        addColumn ("BPM", colBpm, 64, 50, 120, choosable);
        addColumn ("Key", colKey, 58, 50, 100, choosable);
        addColumn ("Length", colDuration, 64, 50, 110, choosable);
        addColumn ("Last played", colLastPlayed, 120, 60, 200, choosable);
        addColumn ("Folder", colFolder, 160, 60, 1000, hidden);
        addColumn ("File name", colFileName, 220, 60, 2000, hidden);
        setSortColumnId (colArtist, true);
    }

private:
    LibraryPanel& panel;
};

//== Track table (Collection, playlists, Explorer) ================================
class LibraryPanel::CollectionModel : public juce::TableListBoxModel
{
public:
    explicit CollectionModel (LibraryPanel& p) : panel (p) {}

    int getNumRows() override { return (int) panel.visible.size(); }

    const TrackInfo& trackAt (int row) const { return panel.rows[(size_t) panel.visible[(size_t) row]]; }

    void paintRowBackground (juce::Graphics& g, int row, int, int, bool selected) override
    {
        if (! juce::isPositiveAndBelow (row, getNumRows()))
            return;

        const auto& track = trackAt (row);
        g.fillAll (rowColour (row, selected, panel.referenceKey.isValid() && track.key.isCompatibleWith (panel.referenceKey)));
    }

    void paintCell (juce::Graphics& g, int row, int column, int width, int height, bool) override
    {
        if (! juce::isPositiveAndBelow (row, getNumRows()))
            return;

        const auto& track = trackAt (row);
        const auto path = track.file.getFullPathName();
        const auto played = panel.history.wasPlayedThisSession (track.file);
        const auto area = juce::Rectangle<float> (0.0f, 0.0f, (float) width, (float) height);
        const auto textColour = played ? Palette::textDim : Palette::text;
        const auto text = area.reduced (4.0f, 0.0f);

        g.setFont (juce::FontOptions (14.0f * panel.textScale));
        g.setColour (textColour);

        switch (column)
        {
            case colPlayed:
            {
                // Played tick, then the decks it is on.
                auto marks = area.reduced (2.0f, 0.0f);
                const auto tickArea = marks.removeFromLeft (14.0f);
                if (played)
                    drawCheck (g, tickArea, Palette::accent);
                for (int deck = 0; deck < 2; ++deck)
                {
                    const auto slot = marks.removeFromLeft (15.0f);
                    if (panel.deckFiles[(size_t) deck] == path)
                        drawDeckLetter (g, slot, deck);
                }
                break;
            }

            case colIndex:
                g.setColour (Palette::textDim);
                g.drawText (juce::String (panel.visible[(size_t) row] + 1), area.reduced (6.0f, 0.0f), juce::Justification::centredRight);
                break;

            case colFolder:   g.drawText (track.getFolderName(), text, juce::Justification::centredLeft, true); break;
            case colArtist:   g.drawText (track.artist, text, juce::Justification::centredLeft, true); break;
            case colTitle:    g.drawText (track.getTitleOrFileName(), text, juce::Justification::centredLeft, true); break;
            case colAlbum:    g.drawText (track.album, text, juce::Justification::centredLeft, true); break;
            case colFileName: g.drawText (track.file.getFileName(), text, juce::Justification::centredLeft, true); break;

            case colBpm:
                if (track.bpm > 0.0)
                    g.drawText (track.getDisplayBpm(), area.reduced (6.0f, 0.0f), juce::Justification::centredRight);
                break;

            case colKey:
                drawKeyChip (g, area, track.key, panel.settings.getKeyNotation(), panel.textScale);
                break;

            case colDuration:
                if (track.duration > 0.0)
                    g.drawText (formatDuration (track.duration), area.reduced (8.0f, 0.0f), juce::Justification::centredRight);
                break;

            case colGenre:
                if (track.isGenreGuess())
                    g.setColour (Palette::textDim);
                g.drawText (track.getDisplayGenre(), text, juce::Justification::centredLeft, true);
                break;

            case colLastPlayed:
                if (const auto it = panel.lastPlayed.find (path); it != panel.lastPlayed.end())
                {
                    g.setColour (Palette::textDim);
                    g.drawText (juce::Time (it->second).formatted ("%d/%m/%Y"), text, juce::Justification::centredLeft, true);
                }
                break;

            default:
                break;
        }
    }

    void sortOrderChanged (int, bool) override
    {
        panel.refilter();
    }

    void cellDoubleClicked (int, int, const juce::MouseEvent&) override
    {
        panel.loadSelected (panel.focus.get());
    }

    void cellClicked (int row, int, const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu())
            panel.showTrackMenu (row);
    }

    void selectedRowsChanged (int) override
    {
        panel.updateGenreCredit();
    }

    juce::var getDragSourceDescription (const juce::SparseSet<int>& selected) override
    {
        if (selected.isEmpty() || ! juce::isPositiveAndBelow (selected[0], getNumRows()))
            return {};

        return juce::String (dragPrefix) + trackAt (selected[0]).file.getFullPathName();
    }

private:
    LibraryPanel& panel;
};
//== Streaming results ===========================================================
class LibraryPanel::StreamModel : public juce::TableListBoxModel
{
public:
    explicit StreamModel (LibraryPanel& p) : panel (p) {}

    int getNumRows() override { return (int) panel.streamVisible.size(); }

    const StreamingTrack& trackAt (int row) const { return panel.streamResults[(size_t) panel.streamVisible[(size_t) row]]; }

    void paintRowBackground (juce::Graphics& g, int row, int, int, bool selected) override
    {
        if (! juce::isPositiveAndBelow (row, getNumRows()))
            return;

        const auto& track = trackAt (row);
        g.fillAll (rowColour (row, selected, panel.referenceKey.isValid() && track.key.isCompatibleWith (panel.referenceKey)));
    }

    void paintCell (juce::Graphics& g, int row, int column, int width, int height, bool) override
    {
        if (! juce::isPositiveAndBelow (row, getNumRows()))
            return;

        const auto& track = trackAt (row);
        const auto played = panel.history.wasPlayedThisSession (track.pageUrl);
        const auto area = juce::Rectangle<float> (0.0f, 0.0f, (float) width, (float) height);

        g.setFont (juce::FontOptions (14.0f * panel.textScale));
        g.setColour (played || ! track.playable ? Palette::textDim : Palette::text);

        switch (column)
        {
            case colPlayed:
                if (played)
                    drawCheck (g, area, Palette::accent);
                break;

            case colArtist:
                g.drawText (track.artist, area.reduced (4.0f, 0.0f), juce::Justification::centredLeft, true);
                break;

            case colTitle:
                g.drawText (track.playable ? track.title : track.title + "  (" + TRANS ("not streamable") + ")",
                            area.reduced (4.0f, 0.0f), juce::Justification::centredLeft, true);
                break;

            case colBpm:
                if (track.bpm > 0.0)
                    g.drawText (juce::String (track.bpm, 1), area.reduced (6.0f, 0.0f), juce::Justification::centredRight);
                break;

            case colKey:
                drawKeyChip (g, area, track.key, panel.settings.getKeyNotation(), panel.textScale);
                break;

            case colDuration:
                if (track.duration > 0.0)
                    g.drawText (formatDuration (track.duration), area.reduced (8.0f, 0.0f), juce::Justification::centredRight);
                break;

            case colGenre:
                g.drawText (track.genre, area.reduced (4.0f, 0.0f), juce::Justification::centredLeft, true);
                break;

            case colLicence:
                g.setColour (Palette::textDim);
                g.drawText (track.licence, area.reduced (4.0f, 0.0f), juce::Justification::centredLeft, true);
                break;

            default:
                break;
        }
    }

    void sortOrderChanged (int column, bool forwards) override
    {
        panel.streamSortColumn = column;
        panel.streamSortForwards = forwards;
        panel.refilterStream();
    }

    void cellDoubleClicked (int, int, const juce::MouseEvent&) override
    {
        panel.loadSelected (panel.focus.get());
    }

    void cellClicked (int row, int, const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu())
            panel.showStreamMenu (row);
    }

    juce::var getDragSourceDescription (const juce::SparseSet<int>& rows) override
    {
        if (rows.isEmpty() || ! juce::isPositiveAndBelow (rows[0], getNumRows()) || ! trackAt (rows[0]).playable)
            return {};

        return juce::String (StreamingService::dragPrefix) + trackAt (rows[0]).getUid();
    }

private:
    LibraryPanel& panel;
};

//== History table ===============================================================
class LibraryPanel::HistoryModel : public juce::TableListBoxModel
{
public:
    explicit HistoryModel (LibraryPanel& p) : panel (p) {}

    int getNumRows() override { return (int) panel.plays.size(); }

    void paintRowBackground (juce::Graphics& g, int row, int, int, bool selected) override
    {
        g.fillAll (rowColour (row, selected, false));
    }

    void paintCell (juce::Graphics& g, int row, int column, int width, int height, bool) override
    {
        if (! juce::isPositiveAndBelow (row, getNumRows()))
            return;

        const auto& play = panel.plays[(size_t) row];
        auto area = juce::Rectangle<float> (0.0f, 0.0f, (float) width, (float) height).reduced (4.0f, 0.0f);
        g.setFont (juce::FontOptions (14.0f * panel.textScale));

        switch (column)
        {
            case hTime:
                g.setColour (Palette::textDim);
                g.drawText (play.time.formatted ("%H:%M"), area, juce::Justification::centredLeft);
                break;

            case hDeck:
                g.setColour (play.deck == 0 ? Palette::deckA : Palette::deckB);
                g.drawText (play.deck == 0 ? "A" : "B", area, juce::Justification::centred);
                break;

            case hArtist:
                g.setColour (Palette::text);
                g.drawText (play.artist, area, juce::Justification::centredLeft, true);
                break;

            case hTitle:
            {
                // Streamed tracks name their service after the title.
                if (play.source.isNotEmpty())
                {
                    const auto tag = juce::String::fromUTF8 ("\xc2\xb7 ") + play.source;
                    const auto tagWidth = juce::jmin (area.getWidth() * 0.4f,
                                                      juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), tag) + 12.0f);
                    g.setColour (Palette::textDim);
                    g.drawText (tag, area.removeFromRight (tagWidth), juce::Justification::centredRight, true);
                }

                g.setColour (Palette::text);
                g.drawText (play.title, area, juce::Justification::centredLeft, true);
                break;
            }

            default:
                break;
        }
    }

    void cellDoubleClicked (int, int, const juce::MouseEvent&) override
    {
        panel.loadSelected (panel.focus.get());
    }

    juce::var getDragSourceDescription (const juce::SparseSet<int>& rows) override
    {
        if (rows.isEmpty() || ! juce::isPositiveAndBelow (rows[0], getNumRows())
            || panel.plays[(size_t) rows[0]].file == juce::File())
            return {};

        return juce::String (dragPrefix) + panel.plays[(size_t) rows[0]].file.getFullPathName();
    }

private:
    LibraryPanel& panel;
};

//== LibraryPanel ================================================================
LibraryPanel::LibraryPanel (Library& lib, History& hist, AudioEngine& e, DeckFocus& f, Settings& s, Localisation& l,
                            AnalysisQueue& a, StreamingService& st)
    : library (lib), playlists (lib.getPlaylists()), history (hist), engine (e), focus (f), settings (s), localisation (l),
      analysis (a), streaming (st),
      collectionModel (std::make_unique<CollectionModel> (*this)),
      historyModel (std::make_unique<HistoryModel> (*this)),
      streamModel (std::make_unique<StreamModel> (*this))
{
    tree.setColour (juce::TreeView::backgroundColourId, Palette::panel);
    tree.setColour (juce::TreeView::linesColourId, Palette::outline);
    tree.setRootItemVisible (false);
    tree.setDefaultOpenness (false);
    tree.setIndentSize (14);
    tree.setWantsKeyboardFocus (false); // the main window keeps the keys (DJ shortcuts)

    for (auto* table : { &collectionTable, &historyTable, &streamTable })
    {
        table->setColour (juce::ListBox::backgroundColourId, Palette::background);
        table->setMultipleSelectionEnabled (false);
        table->getHeader().setStretchToFitActive (true);
        addChildComponent (table);
    }

    // The track table: a header with a column chooser, restored as the user left it.
    {
        auto header = std::make_unique<TrackHeader> (*this);
        header->setStretchToFitActive (true);
        header->setDefaults();
        collectionTable.setHeader (std::move (header));
        auto& h = collectionTable.getHeader();
        h.setStretchToFitActive (true);

        if (const auto saved = settings.getLibraryColumns(); saved.isNotEmpty())
            h.restoreFromString (saved);

        h.setColumnVisible (colIndex, false);
        if (h.getSortColumnId() == colIndex || h.getSortColumnId() == 0 || ! h.isColumnVisible (h.getSortColumnId()))
            h.setSortColumnId (colArtist, true);

        otherSortColumn = h.getSortColumnId();
        otherSortForwards = h.isSortedForwards();
        savedColumns = h.toString();
        h.addListener (this);
    }

    collectionTable.setModel (collectionModel.get());
    collectionTable.setMultipleSelectionEnabled (true); // Ctrl / Shift + click
    historyTable.setModel (historyModel.get());
    streamTable.setModel (streamModel.get());

    using F = juce::TableHeaderComponent::ColumnPropertyFlags;
    const int sortable = F::visible | F::resizable | F::sortable;

    auto& streamHeader = streamTable.getHeader();
    streamHeader.addColumn ({}, colPlayed, 26, 26, 26, F::visible);
    streamHeader.addColumn ("Artist", colArtist, 200, 60, 2000, sortable);
    streamHeader.addColumn ("Title", colTitle, 300, 60, 3000, sortable);
    streamHeader.addColumn ("BPM", colBpm, 70, 50, 120, sortable);
    streamHeader.addColumn ("Key", colKey, 60, 50, 100, sortable);
    streamHeader.addColumn ("Time", colDuration, 64, 50, 110, sortable);
    streamHeader.addColumn ("Genre", colGenre, 120, 60, 400, sortable);
    streamHeader.addColumn ("Licence", colLicence, 90, 60, 160, sortable);

    auto& historyHeader = historyTable.getHeader();
    historyHeader.addColumn ("Time", hTime, 60, 50, 80, F::visible | F::resizable);
    historyHeader.addColumn ("Deck", hDeck, 50, 40, 60, F::visible | F::resizable);
    historyHeader.addColumn ("Artist", hArtist, 240, 60, 2000, F::visible | F::resizable);
    historyHeader.addColumn ("Title", hTitle, 340, 60, 3000, F::visible | F::resizable);

    search.setFont (juce::FontOptions (14.0f));
    search.setColour (juce::TextEditor::backgroundColourId, Palette::background);
    search.setColour (juce::TextEditor::outlineColourId, Palette::outline);
    search.setColour (juce::TextEditor::focusedOutlineColourId, Palette::accent);
    search.addListener (this);
    search.addKeyListener (this);

    fieldBox.onChange = [this] { if (showingTracks()) refilter(); };

    compatibleButton.setClickingTogglesState (true);
    compatibleButton.setColour (juce::TextButton::buttonOnColourId, compatibleTint.darker (0.3f));
    compatibleButton.onClick = [this] { showingStream() ? refilterStream() : refilter(); };

    exportTextButton.onClick = [this] { exportSession (false); };
    exportCsvButton.onClick  = [this] { exportSession (true); };
    addFolderButton.onClick  = [this] { chooseFolder(); };
    moreButton.onClick       = [this] { requestStream (true); };
    genreBox.onChange        = [this] { if (view == View::streamTrending) requestStream (false); };

    status.setColour (juce::Label::textColourId, Palette::textDim);
    status.setJustificationType (juce::Justification::centredRight);
    emptyMessage.setColour (juce::Label::textColourId, Palette::textDim);
    emptyMessage.setJustificationType (juce::Justification::centred);
    streamNotice.setColour (juce::Label::textColourId, Palette::textDim);
    streamNotice.setFont (juce::FontOptions (12.0f));
    streamNotice.setMinimumHorizontalScale (0.8f);

    for (auto* link : { &termsLink, &privacyLink, &genreCredit })
    {
        link->setFont (juce::FontOptions (12.0f), false, juce::Justification::centredRight);
        link->setColour (juce::HyperlinkButton::textColourId, Palette::accent);
    }

    for (auto* c : std::initializer_list<juce::Component*> { &tree, &search, &fieldBox, &compatibleButton, &status })
        addAndMakeVisible (c);

    for (auto* c : std::initializer_list<juce::Component*> { &exportTextButton, &exportCsvButton, &addFolderButton, &emptyMessage,
                                                             &moreButton, &genreBox, &streamNotice, &termsLink, &privacyLink,
                                                             &genreCredit })
        addChildComponent (c);

    for (auto* source : std::initializer_list<juce::ChangeBroadcaster*> { &library, &playlists, &history, &focus, &settings,
                                                                          &localisation, &engine.getDeck (0), &engine.getDeck (1),
                                                                          &analysis })
        source->addChangeListener (this);

    applyTextSize();

    streaming.onDownloadFailed = [this] (int deck, const juce::String& error)
    {
        loadError = TRANS ("Could not download the track for deck") + " " + juce::String (deck == 0 ? "A" : "B")
                      + " (" + error + ")";
        updateStatus();
    };

    streaming.onAccountsChanged = [this]
    {
        rebuildStreaming();
        if (view == View::streamOffline)
            requestStream (false);
    };

    engine.onLoadRefused = [this] (int deck)
    {
        loadError = TRANS ("Deck {deck} is playing: pause it to load another track")
                        .replace ("{deck}", deck == 0 ? "A" : "B");
        updateStatus();
    };

    engine.onLoadFailed = [this] (int deck, const juce::File& file)
    {
        const auto why = ! file.existsAsFile() ? TRANS ("the file is missing")
                       : ! engine.canLoad (file) ? TRANS ("this file type is not supported")
                       : engine.isRepairing (file) ? TRANS ("the file is damaged or its encoding is not supported. Repairing a copy in the background...")
                       : engine.couldNotRepair (file) ? TRANS ("the file is damaged and could not be repaired")
                       : TRANS ("the file is damaged or its encoding is not supported");
        loadError = TRANS ("Could not load {file} on deck {deck}: {why}")
                        .replace ("{file}", file.getFileName())
                        .replace ("{deck}", deck == 0 ? "A" : "B")
                        .replace ("{why}", why);
        updateStatus();
    };

    engine.onRepairFinished = [this] (const juce::File& file, bool repaired)
    {
        loadError = (repaired ? TRANS ("Repaired: {file}. You can load it now.")
                              : TRANS ("Could not repair {file}: there is no audio to rescue in it."))
                        .replace ("{file}", file.getFileName());
        updateStatus();
    };

    sessions = history.getSessions();
    lastPlayed = history.getLastPlayed();
    updateDeckFiles();
    buildTree();
    retranslate();
    updateReferenceKey();
    showCollection();
}

LibraryPanel::~LibraryPanel()
{
    streaming.onDownloadFailed = nullptr;
    streaming.onAccountsChanged = nullptr;
    engine.onLoadRefused = nullptr;
    engine.onLoadFailed = nullptr;
    engine.onRepairFinished = nullptr;

    for (auto* source : std::initializer_list<juce::ChangeBroadcaster*> { &library, &playlists, &history, &focus, &settings,
                                                                          &localisation, &engine.getDeck (0), &engine.getDeck (1),
                                                                          &analysis })
        source->removeChangeListener (this);

    collectionTable.getHeader().removeListener (this);
    search.removeKeyListener (this);
    collectionTable.setModel (nullptr);
    historyTable.setModel (nullptr);
    streamTable.setModel (nullptr);
    tree.setRootItem (nullptr);
}

void LibraryPanel::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    paintCard (g, bounds);

    g.setColour (Palette::outline);
    g.fillRect ((float) treeWidth + 9.0f, 8.0f, 1.0f, bounds.getHeight() - 16.0f);
}

void LibraryPanel::paintOverChildren (juce::Graphics& g)
{
    // Where dragged playlist tracks will go.
    if (dropRow < 0 || ! collectionTable.isVisible())
        return;

    const auto rowCount = collectionTable.getNumRows();
    auto y = rowCount == 0 ? collectionTable.getHeaderHeight()
           : dropRow < rowCount ? collectionTable.getRowPosition (dropRow, true).getY()
                                : collectionTable.getRowPosition (rowCount - 1, true).getBottom();
    y = juce::jlimit (collectionTable.getHeaderHeight(), collectionTable.getHeight() - 2, y);

    g.setColour (Palette::accent);
    g.fillRect ((float) collectionTable.getX(), (float) (collectionTable.getY() + y - 1), (float) collectionTable.getWidth(), 2.0f);
}

void LibraryPanel::applyTextSize()
{
    // Small = the old size; Medium and Large grow the text and the rows with it.
    static constexpr float fontSizes[] { 14.0f, 16.0f, 18.0f };
    static constexpr int rowHeights[] { 24, 28, 31 };
    const auto index = (size_t) settings.getLibraryTextSize();
    const auto newScale = fontSizes[index] / 14.0f;

    if (juce::exactlyEqual (newScale, textScale) && collectionTable.getRowHeight() == rowHeights[index])
        return;

    textScale = newScale;
    rowHeight = rowHeights[index];

    for (auto* table : { &collectionTable, &historyTable, &streamTable })
        table->setRowHeight (rowHeight);

    if (treeRoot != nullptr)
        treeRoot->treeHasChanged(); // item heights changed
    tree.repaint();
}

void LibraryPanel::resized()
{
    auto area = getLocalBounds().reduced (8);
    tree.setBounds (area.removeFromLeft (treeWidth));
    area.removeFromLeft (10);

    if (view == View::albumWall && albumWallPanel != nullptr)
    {
        for (auto* c : std::initializer_list<juce::Component*> { &collectionTable, &historyTable, &streamTable })
            c->setBounds (area);
        albumWallPanel->setBounds (area);
        return;
    }

    auto toolbar = area.removeFromTop (toolbarHeight);

    if (fieldBox.isVisible())
    {
        fieldBox.setBounds (toolbar.removeFromLeft (110));
        toolbar.removeFromLeft (4);
    }

    search.setBounds (toolbar.removeFromLeft (juce::jmin (300, toolbar.getWidth() / 3)));
    toolbar.removeFromLeft (8);
    compatibleButton.setBounds (toolbar.removeFromLeft (140));
    toolbar.removeFromLeft (8);

    if (view == View::streamTrending)
    {
        genreBox.setBounds (toolbar.removeFromLeft (170));
        toolbar.removeFromLeft (8);
    }
    else if (view == View::streamSearch)
    {
        moreButton.setBounds (toolbar.removeFromLeft (130));
        toolbar.removeFromLeft (8);
    }

    exportCsvButton.setBounds (toolbar.removeFromRight (110));
    toolbar.removeFromRight (6);
    exportTextButton.setBounds (toolbar.removeFromRight (110));
    toolbar.removeFromRight (8);
    status.setBounds (toolbar);

    if (showingStream())
    {
        // Attribution under the results: licence notice, then the service's terms.
        auto footer = area.removeFromBottom (footerHeight);

        for (auto* link : { &privacyLink, &termsLink })
        {
            link->setSize (10, footerHeight);
            link->changeWidthToFitText();
            link->setBounds (footer.removeFromRight (link->getWidth()));
            footer.removeFromRight (8);
        }

        streamNotice.setBounds (footer);
    }
    else if (genreCredit.isVisible())
    {
        auto footer = area.removeFromBottom (footerHeight);
        genreCredit.setSize (10, footerHeight);
        genreCredit.changeWidthToFitText();
        genreCredit.setBounds (footer.removeFromRight (genreCredit.getWidth()));
    }

    area.removeFromTop (6);
    collectionTable.setBounds (area);
    historyTable.setBounds (area);
    streamTable.setBounds (area);

    // Below the table header.
    auto body = area.withTrimmedTop (collectionTable.getHeaderHeight());
    auto message = body.withSizeKeepingCentre (body.getWidth(), juce::jmin (body.getHeight(), 70));
    emptyMessage.setBounds (message.removeFromTop (30));
    addFolderButton.setBounds (message.withSizeKeepingCentre (220, juce::jmin (30, message.getHeight())));
}

//== Updates =====================================================================
void LibraryPanel::changeListenerCallback (juce::ChangeBroadcaster* source)
{
    if (source == &library)
    {
        if (view == View::collection || view == View::playlist || view == View::explorer)
            reloadRows();
        tree.repaint();
    }
    else if (source == &playlists)
    {
        rebuildPlaylists();
        if (view == View::playlist)
        {
            if (playlists.getNode (selectedPlaylist))
                reloadRows();
            else
                showCollection(); // the playlist shown was deleted
        }
    }
    else if (source == &history)
    {
        lastPlayed = history.getLastPlayed();
        sessions = history.getSessions();
        rebuildSessions();
        if (view == View::session)
            showSession (selectedSession);
        collectionTable.repaint();
        streamTable.repaint();
    }
    else if (source == &localisation)
    {
        retranslate();
    }
    else if (source == &settings)
    {
        applyTextSize();
        collectionTable.repaint();
        streamTable.repaint();
    }
    else if (source == &analysis)
    {
        updateStatus();
    }
    else
    {
        updateReferenceKey(); // focus or a deck's track changed
        updateDeckFiles();

        // A new load (from any place) replaces the last load's error message.
        if (loadError.isNotEmpty() && (engine.getDeck (0).isLoading() || engine.getDeck (1).isLoading()))
        {
            loadError.clear();
            updateStatus();
        }
    }
}

void LibraryPanel::updateDeckFiles()
{
    std::array<juce::String, 2> files;
    for (int d = 0; d < 2; ++d)
        if (const auto track = engine.getDeck (d).getTrack(); track != nullptr && ! track->info.isStreamed())
            files[(size_t) d] = track->file.getFullPathName();

    if (files != deckFiles)
    {
        deckFiles = files;
        collectionTable.repaint();
    }
}

void LibraryPanel::tableColumnsChanged (juce::TableHeaderComponent*)
{
    tableColumnsResized (nullptr);
}

void LibraryPanel::tableColumnsResized (juce::TableHeaderComponent*)
{
    const auto state = collectionTable.getHeader().toString();
    if (state != savedColumns)
    {
        savedColumns = state;
        settings.setLibraryColumns (state);
    }
}

void LibraryPanel::updateGenreCredit()
{
    const auto row = collectionTable.getSelectedRow();
    const TrackInfo* track = nullptr;
    if (showingTracks() && juce::isPositiveAndBelow (row, (int) visible.size()))
        track = &rows[(size_t) visible[(size_t) row]];

    const auto show = track != nullptr && track->genreSource == "Discogs" && track->genreUrl.isNotEmpty();
    if (show)
    {
        // Discogs' wording, kept in English as their terms give it.
        genreCredit.setButtonText (TRANS ("Genre") + " \"" + track->genre + "\": Data provided by Discogs.");
        genreCredit.setURL (juce::URL (track->genreUrl));
    }

    if (show != genreCredit.isVisible())
    {
        genreCredit.setVisible (show);
        resized();
    }
    else if (show)
    {
        resized(); // the text, and so the width, may have changed
    }
}

void LibraryPanel::retranslate()
{
    auto& header = collectionTable.getHeader();
    header.setColumnName (colArtist, TRANS ("Artist"));
    header.setColumnName (colTitle, TRANS ("Title"));
    header.setColumnName (colAlbum, TRANS ("Album"));
    header.setColumnName (colKey, TRANS ("Key"));
    header.setColumnName (colDuration, TRANS ("Length"));
    header.setColumnName (colGenre, TRANS ("Genre"));
    header.setColumnName (colLastPlayed, TRANS ("Last played"));
    header.setColumnName (colFolder, TRANS ("Folder"));
    header.setColumnName (colFileName, TRANS ("File name"));

    auto& streamHeader = streamTable.getHeader();
    streamHeader.setColumnName (colArtist, TRANS ("Artist"));
    streamHeader.setColumnName (colTitle, TRANS ("Title"));
    streamHeader.setColumnName (colKey, TRANS ("Key"));
    streamHeader.setColumnName (colDuration, TRANS ("Length"));
    streamHeader.setColumnName (colGenre, TRANS ("Genre"));
    streamHeader.setColumnName (colLicence, TRANS ("Licence"));

    auto& historyHeader = historyTable.getHeader();
    historyHeader.setColumnName (hTime, TRANS ("Time"));
    historyHeader.setColumnName (hDeck, TRANS ("Deck"));
    historyHeader.setColumnName (hArtist, TRANS ("Artist"));
    historyHeader.setColumnName (hTitle, TRANS ("Title"));

    // Search field filter.
    const auto field = fieldBox.getSelectedId();
    fieldBox.clear (juce::dontSendNotification);
    fieldBox.addItem (TRANS ("All fields"), (int) Field::all);
    fieldBox.addItem (TRANS ("Title"), (int) Field::title);
    fieldBox.addItem (TRANS ("Artist"), (int) Field::artist);
    fieldBox.addItem (TRANS ("Album"), (int) Field::album);
    fieldBox.addItem (TRANS ("Genre"), (int) Field::genre);
    fieldBox.addItem ("BPM", (int) Field::bpm);
    fieldBox.addItem (TRANS ("Key"), (int) Field::key);
    fieldBox.addItem (TRANS ("Folder"), (int) Field::folder);
    fieldBox.setSelectedId (field > 0 ? field : (int) Field::all, juce::dontSendNotification);
    fieldBox.setTooltip (TRANS ("Search in all fields or in one only (BPM: 128, or a range such as 120-125)"));

    search.setTextToShowWhenEmpty ((view == View::streamSearch && streamProvider != nullptr
                                        ? TRANS ("Search on") + " " + streamProvider->getName()
                                        : TRANS ("Search"))
                                       + " (Ctrl+F)",
                                   Palette::textDim);
    compatibleButton.setButtonText (TRANS ("Compatible only"));
    compatibleButton.setTooltip (TRANS ("Show only tracks harmonically compatible with the focused deck"));
    exportTextButton.setButtonText (TRANS ("Export text"));
    exportCsvButton.setButtonText (TRANS ("Export CSV"));
    addFolderButton.setButtonText (TRANS ("Add music folder..."));
    moreButton.setButtonText (TRANS ("More results"));
    genreBox.setTooltip (TRANS ("Genre"));

    if (genreBox.getNumItems() > 0)
        genreBox.changeItemText (1, TRANS ("All genres"));

    if (streamProvider != nullptr)
    {
        streamNotice.setText (TRANS (streamProvider->getLicenceNotice()), juce::dontSendNotification);
        termsLink.setButtonText (streamProvider->getName() + " " + TRANS (streamProvider->getTermsLabel()));
        termsLink.setURL (streamProvider->getTermsUrl());
        privacyLink.setButtonText (streamProvider->getName() + " " + TRANS ("privacy policy"));
        privacyLink.setURL (streamProvider->getPrivacyUrl());
    }

    tree.repaint();
    updateStatus();
}

void LibraryPanel::updateReferenceKey()
{
    const auto track = engine.getDeck (focus.get()).getTrack();
    const auto key = track != nullptr ? track->info.key : MusicalKey {};

    if (key != referenceKey)
    {
        referenceKey = key;

        if (compatibleButton.getToggleState())
        {
            refilter();
            refilterStream();
        }
        else
        {
            collectionTable.repaint();
            streamTable.repaint();
        }
    }
}

//== Tracks of the chosen node ===================================================
std::vector<TrackInfo> LibraryPanel::tracksFor (const juce::Array<juce::File>& files) const
{
    std::vector<TrackInfo> result;
    result.reserve ((size_t) files.size());

    for (const auto& f : files)
    {
        if (const auto* known = library.findTrack (f))
        {
            result.push_back (*known);
        }
        else if (const auto it = explorerCache.find (f.getFullPathName()); it != explorerCache.end())
        {
            result.push_back (it->second);
        }
        else
        {
            TrackInfo t;
            t.file = f;
            result.push_back (std::move (t));
        }
    }

    return result;
}

void LibraryPanel::reloadRows()
{
    switch (view)
    {
        case View::collection:
            rows = library.getTracks();
            break;

        case View::playlist:
            rows = tracksFor (playlists.getTracks (selectedPlaylist));
            break;

        case View::explorer:
        {
            juce::Array<juce::File> files;
            for (const auto& entry : juce::RangedDirectoryIterator (explorerFolder, false, Library::getSupportedWildcard(),
                                                                    juce::File::findFiles))
                if (! entry.isHidden())
                    files.add (entry.getFile());

            std::sort (files.begin(), files.end(), [] (const juce::File& a, const juce::File& b)
                       { return a.getFileName().compareNatural (b.getFileName()) < 0; });

            rows = tracksFor (files);

            // Files outside the Collection: their tags are read in the background.
            juce::Array<juce::File> unknown;
            for (const auto& f : files)
                if (library.findTrack (f) == nullptr && explorerCache.count (f.getFullPathName()) == 0)
                    unknown.add (f);

            if (! unknown.isEmpty())
            {
                const auto generation = ++explorerGeneration;
                juce::Component::SafePointer<LibraryPanel> safeThis (this);

                juce::Thread::launch ([safeThis, unknown, generation]
                {
                    std::vector<TrackInfo> infos;
                    for (const auto& f : unknown)
                        infos.push_back (TagReader::read (f));

                    juce::MessageManager::callAsync ([safeThis, infos = std::move (infos), generation]
                    {
                        if (safeThis == nullptr || safeThis->explorerGeneration != generation || safeThis->view != View::explorer)
                            return;

                        for (const auto& info : infos)
                            safeThis->explorerCache[info.file.getFullPathName()] = info;

                        safeThis->reloadRows();
                    });
                });
            }
            break;
        }

        case View::streamTrending:
        case View::streamSearch:
        case View::streamOffline:
        case View::session:
        case View::albumWall:
            rows.clear();
            break;
    }

    refilter();
}

bool LibraryPanel::matchesSearch (const TrackInfo& t, const juce::StringArray& words, Field field) const
{
    if (words.isEmpty())
        return true;

    const auto containsAll = [&words] (const juce::String& text)
    {
        const auto lower = text.toLowerCase();
        for (const auto& w : words)
            if (! lower.contains (w))
                return false;
        return true;
    };

    switch (field)
    {
        case Field::title:  return containsAll (t.getTitleOrFileName());
        case Field::artist: return containsAll (t.artist);
        case Field::album:  return containsAll (t.album);
        case Field::genre:  return containsAll (t.getDisplayGenre());
        case Field::folder: return containsAll (t.getFolderPathNames());

        case Field::bpm:
        {
            // "128" matches 128.0 to 128.9 (and "12" 120 to 129.9); "120-125" a range.
            const auto text = words.joinIntoString ("");
            if (t.bpm <= 0.0)
                return false;

            if (text.containsChar ('-'))
            {
                const auto low = text.upToFirstOccurrenceOf ("-", false, false).replaceCharacter (',', '.').getDoubleValue();
                auto high = text.fromFirstOccurrenceOf ("-", false, false).replaceCharacter (',', '.').getDoubleValue();
                if (high <= 0.0)
                    high = 1000.0;
                return t.bpm >= low && t.bpm < high + 1.0;
            }

            return juce::String (t.bpm, 1).startsWith (text.replaceCharacter (',', '.'));
        }

        case Field::key:
        {
            if (! t.key.isValid())
                return false;
            const auto text = words.joinIntoString (" ");
            if (const auto wanted = MusicalKey::parse (text); wanted.isValid())
                return wanted == t.key;
            return t.key.toString (settings.getKeyNotation()).toLowerCase().startsWith (text);
        }

        case Field::all:
            break;
    }

    return containsAll (t.artist + " " + t.title + " " + t.album + " " + t.genre + " " + t.file.getFileName() + " "
                        + t.getFolderPathNames());
}

void LibraryPanel::refilter()
{
    if (! showingTracks())
        return;

    const auto selectedFiles = getSelectedFiles();

    juce::StringArray words;
    words.addTokens (search.getText().toLowerCase(), true);
    words.removeEmptyStrings();

    const auto field = fieldBox.getSelectedId() > 0 ? (Field) fieldBox.getSelectedId() : Field::all;
    const auto compatibleOnly = compatibleButton.getToggleState() && referenceKey.isValid();

    visible.clear();
    for (int i = 0; i < (int) rows.size(); ++i)
    {
        const auto& t = rows[(size_t) i];

        if (compatibleOnly && ! t.key.isCompatibleWith (referenceKey))
            continue;

        if (matchesSearch (t, words, field))
            visible.push_back (i);
    }

    const auto& header = collectionTable.getHeader();
    const auto sortColumn = header.getSortColumnId();
    const auto forwards = header.isSortedForwards();

    const auto compare = [&] (int a, int b)
    {
        const auto& x = rows[(size_t) a];
        const auto& y = rows[(size_t) b];
        int result = 0;

        switch (sortColumn)
        {
            case colIndex:
            case 0:             result = a - b; break;
            case colTitle:      result = x.getTitleOrFileName().compareNatural (y.getTitleOrFileName()); break;
            case colAlbum:      result = x.album.compareNatural (y.album); break;
            case colBpm:        result = compareNumbers (x.bpm, y.bpm); break;
            case colKey:        result = x.key.sortIndex() - y.key.sortIndex(); break;
            case colDuration:   result = compareNumbers (x.duration, y.duration); break;
            case colGenre:      result = x.genre.compareNatural (y.genre); break;
            case colFolder:     result = x.getFolderName().compareNatural (y.getFolderName()); break;
            case colFileName:   result = x.file.getFileName().compareNatural (y.file.getFileName()); break;
            case colLastPlayed:
            {
                const auto when = [this] (const TrackInfo& t)
                {
                    const auto it = lastPlayed.find (t.file.getFullPathName());
                    return it != lastPlayed.end() ? it->second : (juce::int64) 0;
                };
                result = compareNumbers ((double) when (x), (double) when (y));
                break;
            }
            default:            result = x.artist.compareNatural (y.artist); break;
        }

        if (result == 0)
            result = x.getTitleOrFileName().compareNatural (y.getTitleOrFileName());
        if (result == 0)
            result = a - b;

        return forwards ? result < 0 : result > 0;
    };

    std::stable_sort (visible.begin(), visible.end(), compare);

    collectionTable.updateContent();

    // Keep the same tracks selected while they are still shown.
    juce::SparseSet<int> keep;
    for (int r = 0; r < (int) visible.size(); ++r)
        if (selectedFiles.contains (rows[(size_t) visible[(size_t) r]].file))
            keep.addRange ({ r, r + 1 });

    if (! keep.isEmpty())
        collectionTable.setSelectedRows (keep, juce::dontSendNotification);
    else if (! visible.empty() && words.size() > 0)
        collectionTable.selectRow (0); // searching: select the first match
    else
        collectionTable.deselectAllRows();

    collectionTable.repaint();
    updateGenreCredit();
    updateStatus();
}

bool LibraryPanel::canReorderPlaylist() const
{
    const auto& header = collectionTable.getHeader();
    return view == View::playlist && header.getSortColumnId() == colIndex && header.isSortedForwards();
}

void LibraryPanel::applyViewColumns()
{
    auto& h = collectionTable.getHeader();

    if (view == View::playlist)
    {
        if (h.getSortColumnId() != colIndex)
        {
            otherSortColumn = h.getSortColumnId();
            otherSortForwards = h.isSortedForwards();
        }

        h.setColumnVisible (colIndex, true);
        h.setSortColumnId (colIndex, true); // the playlist's own order
    }
    else
    {
        h.setColumnVisible (colIndex, false);

        if (h.getSortColumnId() == colIndex || h.getSortColumnId() == 0)
            h.setSortColumnId (otherSortColumn > 0 && otherSortColumn != colIndex ? otherSortColumn : (int) colArtist,
                               otherSortForwards);
    }
}

void LibraryPanel::updateStatus()
{
    const auto noFolders = library.getFolders().isEmpty();
    addFolderButton.setVisible (noFolders && view == View::collection);

    // Analysis progress stands out in bold bright yellow; everything else is dim.
    const auto highlight = [this] (bool on)
    {
        status.setColour (juce::Label::textColourId, on ? Palette::busy : Palette::textDim);
        status.setFont (juce::FontOptions (15.0f, on ? juce::Font::bold : juce::Font::plain));
    };
    highlight (false);

    if (showingStream())
    {
        const auto name = streamProvider != nullptr ? streamProvider->getName() : juce::String();
        juce::String message;

        if (streamProvider != nullptr && needsSignIn (*streamProvider))
            message = TRANS ("Sign in to {service} to use your subscription").replace ("{service}", name);
        else if (view == View::streamOffline && streamResults.empty())
            message = TRANS ("No offline tracks yet. Right-click a track and choose Save for offline.");
        else if (streamBusy && streamResults.empty())
            message = TRANS ("Loading...");
        else if (streamError.isNotEmpty())
            message = name + ": " + TRANS ("could not connect") + " (" + streamError + ")";
        else if (view == View::streamSearch && streamQuery.isEmpty())
            message = TRANS ("Type an artist, a title or a genre to search on") + " " + name;
        else if (streamResults.empty() && ! streamBusy)
            message = TRANS ("No results");

        emptyMessage.setText (message, juce::dontSendNotification);
        emptyMessage.setVisible (message.isNotEmpty() && streamVisible.empty());

        auto text = streamBusy ? TRANS ("Loading...")
                               : juce::String ((int) streamVisible.size()) + " / " + juce::String ((int) streamResults.size())
                                   + " " + TRANS ("tracks");

        if (loadError.isNotEmpty())
            text = loadError;

        status.setText (text, juce::dontSendNotification);
        return;
    }

    juce::String message;
    if (view == View::collection && noFolders)
        message = TRANS ("No music folders yet. Add one here or in Preferences > Library.");
    else if (view == View::playlist && rows.empty())
        message = TRANS ("This playlist is empty. Drag tracks onto it in the tree, or right-click tracks > Add to playlist.");
    else if (view == View::explorer && rows.empty())
        message = TRANS ("No audio files in this folder");

    emptyMessage.setText (message, juce::dontSendNotification);
    emptyMessage.setVisible (message.isNotEmpty() && showingTracks());

    const auto count = juce::String ((int) visible.size()) + " / " + juce::String ((int) rows.size()) + " " + TRANS ("tracks");

    if (view == View::session)
        status.setText (juce::String ((int) plays.size()) + " " + TRANS ("tracks played"), juce::dontSendNotification);
    else if (loadError.isNotEmpty())
        status.setText (loadError, juce::dontSendNotification);
    else if (analysis.isBusy())
    {
        highlight (true);
        status.setText (TRANS ("Analysing BPM/Key/Genre...") + " " + juce::String (analysis.getDone()) + " / "
                          + juce::String (analysis.getTotal()), juce::dontSendNotification);
    }
    else if (library.isScanning())
        status.setText (TRANS ("Scanning...") + " " + juce::String (library.getScannedCount()), juce::dontSendNotification);
    else if (analysis.getWriteFailures() > 0)
        status.setText (count + "  |  " + juce::String (analysis.getWriteFailures()) + " "
                          + TRANS ("files could not be tagged (read-only?)"),
                        juce::dontSendNotification);
    else
        status.setText (count, juce::dontSendNotification);
}

//== Tree ========================================================================
void LibraryPanel::buildTree()
{
    {
        const juce::ScopedValueSetter<bool> guard (updatingTree, true);
        using Kind = TreeNode::Kind;

        tree.setRootItem (nullptr);
        treeRoot = std::make_unique<TreeNode> (*this, Kind::root);

        const auto add = [this] (Kind kind)
        {
            auto* node = new TreeNode (*this, kind);
            treeRoot->addSubItem (node);
            return node;
        };

        collectionNode = add (Kind::collection);
        playlistsNode = add (Kind::playlistsRoot);
        explorerNode = add (Kind::explorerRoot);
        historyNode = add (Kind::historyRoot);
        albumWallNode = albumWallPanel != nullptr ? add (Kind::albumWall) : nullptr;
        streamingNode = streaming.getProviders().empty() ? nullptr : add (Kind::streamingRoot);

        tree.setRootItem (treeRoot.get());
        treeRoot->setOpen (true);

        rebuildPlaylists();
        rebuildSessions();
        rebuildStreaming();

        if (const auto state = juce::parseXML (settings.getLibraryTree()))
        {
            tree.restoreOpennessState (*state, false);
        }
        else
        {
            playlistsNode->setOpen (true);
            historyNode->setOpen (true);
            if (streamingNode != nullptr)
                streamingNode->setOpen (true);
        }
    }

    selectTreeNodeForView();
}

void LibraryPanel::saveTreeState()
{
    if (const auto state = tree.getOpennessState (false))
        settings.setLibraryTree (state->toString (juce::XmlElement::TextFormat().singleLine().withoutHeader()));
}

void LibraryPanel::rebuildPlaylists()
{
    if (playlistsNode == nullptr)
        return;

    {
        const juce::ScopedValueSetter<bool> guard (updatingTree, true);
        const auto state = playlistsNode->getOpennessState();
        playlistsNode->clearSubItems();

        std::function<void (TreeNode*, juce::int64)> fill = [&] (TreeNode* parent, juce::int64 folder)
        {
            for (const auto& n : playlists.getChildren (folder))
            {
                auto* item = new TreeNode (*this, n.folder ? TreeNode::Kind::playlistFolder : TreeNode::Kind::playlist);
                item->id = n.id;
                item->label = n.name;
                if (! n.folder)
                    item->count = playlists.getNumTracks (n.id);
                parent->addSubItem (item);
                if (n.folder)
                    fill (item, n.id);
            }
        };

        fill (playlistsNode, 0);

        if (state != nullptr)
            playlistsNode->restoreOpennessState (*state);
    }

    selectTreeNodeForView();
}

void LibraryPanel::rebuildSessions()
{
    if (historyNode == nullptr)
        return;

    {
        const juce::ScopedValueSetter<bool> guard (updatingTree, true);
        historyNode->clearSubItems();

        for (const auto& s : sessions)
        {
            auto* item = new TreeNode (*this, TreeNode::Kind::session);
            item->id = s.id;
            historyNode->addSubItem (item);
        }
    }

    selectTreeNodeForView();
}

void LibraryPanel::rebuildStreaming()
{
    if (streamingNode == nullptr)
        return;

    {
        const juce::ScopedValueSetter<bool> guard (updatingTree, true);
        streamingNode->clearSubItems();
        using Kind = TreeNode::Kind;

        for (const auto& provider : streaming.getProviders())
        {
            const auto add = [&] (Kind kind)
            {
                auto* item = new TreeNode (*this, kind);
                item->provider = provider.get();
                streamingNode->addSubItem (item);
            };

            if (provider->needsAccount())
                add (Kind::account);

            add (Kind::trending);
            add (Kind::search);

            if (provider->getAccount().offlineLimit > 0)
                add (Kind::offline);
        }
    }

    selectTreeNodeForView();
}

void LibraryPanel::selectTreeNodeForView()
{
    if (treeRoot == nullptr)
        return;

    const juce::ScopedValueSetter<bool> guard (updatingTree, true);
    using Kind = TreeNode::Kind;

    const auto matches = [this] (const TreeNode& n)
    {
        switch (view)
        {
            case View::collection:     return n.kind == Kind::collection;
            case View::playlist:       return n.kind == Kind::playlist && n.id == selectedPlaylist;
            case View::explorer:       return n.kind == Kind::explorerFolder && n.file == explorerFolder;
            case View::session:        return n.kind == Kind::session && n.id == selectedSession;
            case View::albumWall:      return n.kind == Kind::albumWall;
            case View::streamTrending: return n.kind == Kind::trending && n.provider == streamProvider;
            case View::streamSearch:   return n.kind == Kind::search && n.provider == streamProvider;
            case View::streamOffline:  return n.kind == Kind::offline && n.provider == streamProvider;
        }
        return false;
    };

    std::function<TreeNode* (juce::TreeViewItem&)> find = [&] (juce::TreeViewItem& item) -> TreeNode*
    {
        for (int i = 0; i < item.getNumSubItems(); ++i)
        {
            auto* child = dynamic_cast<TreeNode*> (item.getSubItem (i));
            if (child == nullptr)
                continue;
            if (matches (*child))
                return child;
            if (auto* found = find (*child))
                return found;
        }
        return nullptr;
    };

    if (auto* node = find (*treeRoot))
    {
        if (! node->isSelected())
            node->setSelected (true, true);
    }
    else
    {
        tree.clearSelectedItems();
    }

    tree.repaint();
}

void LibraryPanel::moveTreeSelection (int delta)
{
    if (treeRoot == nullptr || delta == 0)
        return;

    auto* current = tree.getSelectedItem (0);
    auto row = current != nullptr ? current->getRowNumberInTree() : -1;
    const auto rowsInTree = tree.getNumRowsInTree();
    const auto step = delta > 0 ? 1 : -1;
    juce::TreeViewItem* target = nullptr;

    for (int moves = std::abs (delta); moves > 0;)
    {
        row += step;
        if (row < 0 || row >= rowsInTree)
            break;

        if (auto* item = tree.getItemOnRow (row); item != nullptr && item->canBeSelected())
        {
            target = item;
            --moves;
        }
    }

    if (target != nullptr)
    {
        target->setSelected (true, true); // shows it
        tree.scrollToKeepItemVisible (target);
    }
}

void LibraryPanel::openTreeNode (int open)
{
    auto* item = tree.getSelectedItem (0);
    if (item == nullptr)
    {
        moveTreeSelection (1);
        return;
    }

    const auto folder = item->mightContainSubItems();
    const auto wantOpen = open == 1 || (open == -1 && ! (folder && item->isOpen()));

    if (wantOpen)
    {
        if (! folder)
            return;

        if (! item->isOpen())
        {
            item->setOpen (true);
        }
        else if (open == 1)
        {
            // Already open: go into it.
            for (int i = 0; i < item->getNumSubItems(); ++i)
            {
                if (auto* child = item->getSubItem (i); child->canBeSelected())
                {
                    child->setSelected (true, true);
                    tree.scrollToKeepItemVisible (child);
                    break;
                }
            }
        }
    }
    else if (folder && item->isOpen())
    {
        item->setOpen (false);
    }
    else if (open == 0)
    {
        // Closing something closed: go up to the folder it is in.
        if (auto* parent = item->getParentItem(); parent != nullptr && parent != treeRoot.get())
        {
            parent->setSelected (true, true);
            tree.scrollToKeepItemVisible (parent);
        }
    }
}

//== Views =======================================================================
/** Shows the components of the current view and lays them out. */
void LibraryPanel::updateView()
{
    const auto wall = view == View::albumWall;
    if (albumWallPanel != nullptr)
        albumWallPanel->setVisible (wall);
    for (auto* c : std::initializer_list<juce::Component*> { &search, &status })
        c->setVisible (! wall);

    collectionTable.setVisible (showingTracks());
    historyTable.setVisible (view == View::session);
    streamTable.setVisible (showingStream());

    search.setEnabled (view != View::session);
    fieldBox.setVisible (showingTracks());
    compatibleButton.setVisible (view != View::session && ! wall);
    exportTextButton.setVisible (view == View::session);
    exportCsvButton.setVisible (view == View::session);
    genreBox.setVisible (view == View::streamTrending);
    moreButton.setVisible (view == View::streamSearch && streamHasMore);
    moreButton.setEnabled (! streamBusy);

    for (auto* c : std::initializer_list<juce::Component*> { &streamNotice, &termsLink, &privacyLink })
        c->setVisible (showingStream());
    updateGenreCredit();

    retranslate();
    resized();
}

void LibraryPanel::leaveView()
{
    savedSearch[view] = search.getText();
    dropRow = -1;
    stopTimer();
}

void LibraryPanel::showCollection()
{
    leaveView();
    view = View::collection;
    search.setText (savedSearch[view], false);
    applyViewColumns();
    updateView();
    reloadRows();
    selectTreeNodeForView();
}

void LibraryPanel::showPlaylist (juce::int64 id)
{
    leaveView();
    view = View::playlist;
    selectedPlaylist = id;
    search.setText (savedSearch[view], false);
    applyViewColumns();
    collectionTable.deselectAllRows();
    updateView();
    reloadRows();
    selectTreeNodeForView();
}

void LibraryPanel::showExplorer (const juce::File& folder)
{
    leaveView();
    view = View::explorer;

    if (folder != explorerFolder)
    {
        explorerFolder = folder;
        explorerCache.clear();
        ++explorerGeneration;
        collectionTable.deselectAllRows();
    }

    search.setText (savedSearch[view], false);
    applyViewColumns();
    updateView();
    reloadRows();
    selectTreeNodeForView();
}

void LibraryPanel::showSession (juce::int64 session)
{
    leaveView();
    view = View::session;
    selectedSession = session;
    plays = history.getPlays (session);
    historyTable.updateContent();
    historyTable.repaint();
    updateView();
    selectTreeNodeForView();
}

void LibraryPanel::setAlbumWallPanel (juce::Component* panel)
{
    albumWallPanel = panel;
    if (panel != nullptr)
        addChildComponent (panel);
    buildTree();
    updateView();
}

void LibraryPanel::showAlbumWall()
{
    if (albumWallPanel == nullptr)
        return;

    leaveView();
    view = View::albumWall;
    updateView();
    selectTreeNodeForView();
}

juce::TableListBox& LibraryPanel::currentTable()
{
    switch (view)
    {
        case View::albumWall:      break;
        case View::session:        return historyTable;
        case View::streamTrending:
        case View::streamSearch:
        case View::streamOffline:  return streamTable;
        case View::collection:
        case View::playlist:
        case View::explorer:       break;
    }

    return collectionTable;
}

juce::File LibraryPanel::getSelectedFile() const
{
    if (showingTracks())
    {
        const auto row = collectionTable.getSelectedRow();
        return juce::isPositiveAndBelow (row, (int) visible.size()) ? rows[(size_t) visible[(size_t) row]].file : juce::File();
    }

    if (view == View::session)
    {
        const auto row = historyTable.getSelectedRow();
        return juce::isPositiveAndBelow (row, (int) plays.size()) ? plays[(size_t) row].file : juce::File();
    }

    return {};
}

juce::Array<juce::File> LibraryPanel::getSelectedFiles() const
{
    juce::Array<juce::File> files;
    if (! showingTracks())
        return files;

    const auto selected = collectionTable.getSelectedRows();

    for (int i = 0; i < selected.size(); ++i)
        if (juce::isPositiveAndBelow (selected[i], (int) visible.size()))
            files.add (rows[(size_t) visible[(size_t) selected[i]]].file);

    return files;
}

std::vector<int> LibraryPanel::getSelectedPositions() const
{
    std::vector<int> positions;
    const auto selected = collectionTable.getSelectedRows();

    for (int i = 0; i < selected.size(); ++i)
        if (juce::isPositiveAndBelow (selected[i], (int) visible.size()))
            positions.push_back (visible[(size_t) selected[i]]);

    return positions;
}

//== Menus =======================================================================
void LibraryPanel::addPlaylistItems (juce::PopupMenu& menu, juce::int64 parent, int& nextId, std::map<int, juce::int64>& ids)
{
    for (const auto& n : playlists.getChildren (parent))
    {
        if (n.folder)
        {
            juce::PopupMenu sub;
            addPlaylistItems (sub, n.id, nextId, ids);
            menu.addSubMenu (n.name, sub, sub.getNumItems() > 0);
        }
        else
        {
            ids[nextId] = n.id;
            menu.addItem (nextId++, n.name, ! (view == View::playlist && n.id == selectedPlaylist));
        }
    }
}

void LibraryPanel::showTrackMenu (int row)
{
    // Right-clicking outside the selection selects just that track.
    if (! collectionTable.isRowSelected (row))
        collectionTable.selectRow (row);

    const auto selected = getSelectedFiles();

    juce::Array<juce::File> missing;
    for (const auto& t : library.getTracks())
        if (lacksAnalysis (t))
            missing.add (t.file);

    // The list shown (as filtered by the search) without a beat grid.
    juce::Array<juce::File> withoutGrid;
    for (const auto index : visible)
    {
        const auto& t = rows[(size_t) index];
        const auto* known = library.findTrack (t.file);
        const auto& info = known != nullptr ? *known : t;
        if (info.bpm <= 0.0 || info.firstBeat < 0.0)
            withoutGrid.add (t.file);
    }

    enum { analyseSelected = 1, analyseMissing, analyseFolder, analyseGrids, findVariableTempo, cancel, loadA, loadB, removeSelected, removeFromPlaylist,
           newPlaylist, showFolder, otherGenre, firstPlaylist = 1000, firstGenre = 5000 };

    const auto countText = selected.size() == 1 ? juce::String()
                                                : " (" + juce::String (selected.size()) + " " + TRANS ("tracks") + ")";

    juce::PopupMenu menu;
    menu.addItem (analyseSelected, TRANS ("Analyse BPM/Key/Genre") + countText, ! selected.isEmpty());
    menu.addItem (analyseMissing, TRANS ("Analyse all tracks without BPM/Key/Genre/Grid/Phrases/Vocals") + " (" + juce::String (missing.size()) + ")",
                  ! missing.isEmpty());
    menu.addItem (analyseGrids, TRANS ("Analyse the grids of all tracks") + " (" + juce::String (withoutGrid.size()) + ")",
                  ! withoutGrid.isEmpty());
    menu.addItem (findVariableTempo, TRANS ("Find variable tempo") + countText, ! selected.isEmpty());
    menu.addItem (analyseFolder, TRANS ("Analyse a folder and its subfolders..."));

    if (analysis.isBusy())
        menu.addItem (cancel, TRANS ("Cancel analysis"));

    // Genre by hand: a family, then one of its styles. It goes into the files' tags and
    // teaches the genre detection (genre/GenreMemory.h).
    std::map<int, juce::String> genreIds;
    juce::PopupMenu genres;
    {
        int id = firstGenre;
        for (const auto& group : styles::suggestions())
        {
            if (group.family == styles::otherFamily)
                continue;
            juce::PopupMenu sub;
            for (const auto& style : group.styles)
            {
                genreIds[id] = style;
                sub.addItem (id++, style);
            }
            genres.addSubMenu (group.family, sub);
        }
        genres.addSeparator();
        genres.addItem (otherGenre, TRANS ("Other genre..."));
    }
    menu.addSubMenu (TRANS ("Set genre") + countText, genres, ! selected.isEmpty());

    menu.addSeparator();
    menu.addItem (loadA, TRANS ("Load on deck A"), selected.size() == 1);
    menu.addItem (loadB, TRANS ("Load on deck B"), selected.size() == 1);

    // Playlists, as a menu following the tree's folders.
    std::map<int, juce::int64> playlistIds;
    int nextId = firstPlaylist;
    juce::PopupMenu toPlaylist;
    addPlaylistItems (toPlaylist, 0, nextId, playlistIds);
    if (toPlaylist.getNumItems() > 0)
        toPlaylist.addSeparator();
    toPlaylist.addItem (newPlaylist, TRANS ("New playlist..."));

    menu.addSeparator();
    menu.addSubMenu (TRANS ("Add to playlist") + countText, toPlaylist, ! selected.isEmpty());
    menu.addItem (showFolder, TRANS ("Show in Explorer"), selected.size() == 1 && view != View::explorer);

    menu.addSeparator();
    if (view == View::playlist)
        menu.addItem (removeFromPlaylist, TRANS ("Remove from playlist") + countText, ! selected.isEmpty());
    if (view == View::collection)
        menu.addItem (removeSelected, TRANS ("Remove from Collection") + countText, ! selected.isEmpty());

    juce::Component::SafePointer<LibraryPanel> safeThis (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition(),
                        [safeThis, selected, missing, withoutGrid, playlistIds, genreIds] (int result)
    {
        if (safeThis == nullptr)
            return;

        if (const auto it = playlistIds.find (result); it != playlistIds.end())
        {
            safeThis->addToPlaylist (it->second, selected);
        }
        else if (const auto g = genreIds.find (result); g != genreIds.end())
        {
            safeThis->setGenre (selected, g->second);
        }
        else switch (result)
        {
            case analyseSelected:    safeThis->analysis.add (selected, AnalysisQueue::Mode::replace); break;
            case analyseMissing:     safeThis->analysis.add (missing); break;
            case analyseGrids:       safeThis->analysis.add (withoutGrid, AnalysisQueue::Mode::gridOnly); break;
            case findVariableTempo:  safeThis->analysis.add (selected, AnalysisQueue::Mode::findVariable); break;
            case analyseFolder:      safeThis->chooseFolderToAnalyse(); break;
            case cancel:             safeThis->analysis.cancelAll(); break;
            case loadA:              safeThis->loadSelected (0); break;
            case loadB:              safeThis->loadSelected (1); break;
            case removeSelected:     safeThis->removeSelectedTracks(); return; // the dialog gives focus back
            case removeFromPlaylist: safeThis->removeSelectedTracks(); break;
            case showFolder:
                if (! selected.isEmpty())
                {
                    if (safeThis->explorerNode != nullptr)
                        safeThis->explorerNode->setOpen (true);
                    safeThis->showExplorer (selected[0].getParentDirectory());
                }
                break;
            case otherGenre:
                safeThis->askName (TRANS ("Genre"), {}, [safeThis, selected] (juce::String genre)
                {
                    if (safeThis != nullptr)
                        safeThis->setGenre (selected, genre);
                });
                return;
            case newPlaylist:
                safeThis->askName (TRANS ("New playlist"), TRANS ("New playlist"), [safeThis, selected] (juce::String name)
                {
                    if (safeThis == nullptr)
                        return;
                    if (safeThis->playlistsNode != nullptr)
                        safeThis->playlistsNode->setOpen (true);
                    const auto id = safeThis->playlists.createPlaylist (0, name);
                    safeThis->addToPlaylist (id, selected);
                });
                return;
            default:                 break;
        }

        if (safeThis->onReturnFocus != nullptr)
            safeThis->onReturnFocus();
    });
}

void LibraryPanel::setGenre (const juce::Array<juce::File>& files, const juce::String& genre)
{
    // The tags are written in the background (many files can take a while); the library
    // takes each genre as the file's own, so it counts as an example for the detection.
    juce::Component::SafePointer<LibraryPanel> safeThis (this);
    juce::Thread::launch ([safeThis, files, genre]
    {
        juce::Array<juce::File> written;
        for (const auto& f : files)
            if (f.existsAsFile() && TagReader::writeTags (f, 0.0, {}, genre))
                written.add (f);

        juce::MessageManager::callAsync ([safeThis, files, written, genre]
        {
            if (safeThis == nullptr)
                return;
            for (const auto& f : written)
                safeThis->library.applyGenre (f, genre, {}, {});
            if (written.size() < files.size())
                juce::AlertWindow::showAsync (juce::MessageBoxOptions::makeOptionsOk (
                    juce::MessageBoxIconType::WarningIcon, TRANS ("Set genre"),
                    TRANS ("The genre could not be written to some files (read-only or in use)."), TRANS ("OK"), safeThis.getComponent()),
                    nullptr);
        });
    });
}

void LibraryPanel::askName (const juce::String& title, const juce::String& initial, std::function<void (juce::String)> done)
{
    auto* window = new juce::AlertWindow (title, {}, juce::MessageBoxIconType::NoIcon, this);
    window->addTextEditor ("name", initial);
    window->addButton (TRANS ("OK"), 1, juce::KeyPress (juce::KeyPress::returnKey));
    window->addButton (TRANS ("Cancel"), 0, juce::KeyPress (juce::KeyPress::escapeKey));

    if (auto* editor = window->getTextEditor ("name"))
        editor->selectAll();

    juce::Component::SafePointer<LibraryPanel> safeThis (this);
    window->enterModalState (true, juce::ModalCallbackFunction::create ([safeThis, window, done] (int result)
    {
        const auto name = window->getTextEditorContents ("name").trim();

        if (safeThis != nullptr && result == 1 && name.isNotEmpty())
            done (name);

        if (safeThis != nullptr && safeThis->onReturnFocus != nullptr)
            safeThis->onReturnFocus();
    }), true);
}

void LibraryPanel::showPlaylistMenu (juce::int64 id, bool folder)
{
    const auto node = playlists.getNode (id);
    const auto name = node ? node->name : TRANS ("Playlists");

    enum { newPlaylist = 1, newFolder, renameIt, deleteIt, importIt, exportNml, exportM3u, playWithAlbumWall, analyseIt };

    const auto toAnalyse = filesToAnalyse (getPlaylistTracks (id));

    juce::PopupMenu menu;
    if (id != 0 && onPlayPlaylistWithAlbumWall != nullptr)
    {
        menu.addItem (playWithAlbumWall, TRANS ("Play with AlbumWall"));
        menu.addSeparator();
    }

    menu.addItem (analyseIt, TRANS ("Analyse BPM/Key/Genre/Grid/Phrases/Vocals of the tracks missing them")
                                 + " (" + juce::String (toAnalyse.size()) + ")", ! toAnalyse.isEmpty());
    menu.addSeparator();

    if (folder)
    {
        menu.addItem (newPlaylist, TRANS ("New playlist..."));
        menu.addItem (newFolder, TRANS ("New folder..."));
    }

    if (id != 0)
    {
        menu.addSeparator();
        menu.addItem (renameIt, TRANS ("Rename..."));
        menu.addItem (deleteIt, TRANS ("Delete..."));
    }

    menu.addSeparator();
    if (folder)
        menu.addItem (importIt, TRANS ("Import playlists (M3U, Traktor NML)..."));
    if (id != 0)
    {
        menu.addItem (exportNml, TRANS ("Export as Traktor NML..."));
        if (! folder)
            menu.addItem (exportM3u, TRANS ("Export as M3U..."));
    }

    juce::Component::SafePointer<LibraryPanel> safeThis (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition(), [safeThis, id, folder, name, toAnalyse] (int result)
    {
        if (safeThis == nullptr)
            return;

        auto& self = *safeThis;

        if (result == analyseIt)
        {
            self.analysis.add (toAnalyse);
            return;
        }

        // New nodes show up inside their folder, so open it.
        const auto openFolder = [&self, id]
        {
            std::function<juce::TreeViewItem* (juce::TreeViewItem&)> find = [&] (juce::TreeViewItem& item) -> juce::TreeViewItem*
            {
                for (int i = 0; i < item.getNumSubItems(); ++i)
                {
                    auto* child = dynamic_cast<TreeNode*> (item.getSubItem (i));
                    if (child != nullptr && child->isPlaylistNode() && child->id == id)
                        return child;
                    if (child != nullptr)
                        if (auto* found = find (*child))
                            return found;
                }
                return nullptr;
            };

            auto* item = id == 0 ? (juce::TreeViewItem*) self.playlistsNode
                                 : (self.playlistsNode != nullptr ? find (*self.playlistsNode) : nullptr);
            if (item != nullptr)
                item->setOpen (true);
        };

        switch (result)
        {
            case playWithAlbumWall:
                if (self.onPlayPlaylistWithAlbumWall != nullptr)
                    self.onPlayPlaylistWithAlbumWall (id);
                break;

            case newPlaylist:
                self.askName (TRANS ("New playlist"), TRANS ("New playlist"), [safeThis, id, openFolder] (juce::String text)
                {
                    if (safeThis == nullptr)
                        return;
                    openFolder();
                    if (const auto created = safeThis->playlists.createPlaylist (id, text))
                        safeThis->showPlaylist (created);
                });
                break;

            case newFolder:
                self.askName (TRANS ("New folder"), TRANS ("New folder"), [safeThis, id, openFolder] (juce::String text)
                {
                    if (safeThis == nullptr)
                        return;
                    openFolder();
                    safeThis->playlists.createFolder (id, text);
                });
                break;

            case renameIt:
                self.askName (TRANS ("Rename"), name, [safeThis, id] (juce::String text)
                {
                    if (safeThis != nullptr)
                        safeThis->playlists.rename (id, text);
                });
                break;

            case deleteIt:
            {
                const auto question = folder ? TRANS ("Delete the folder {name} and every playlist in it?")
                                             : TRANS ("Delete the playlist {name}?");
                const auto options = juce::MessageBoxOptions::makeOptionsOkCancel (
                    juce::MessageBoxIconType::QuestionIcon, TRANS ("Delete"),
                    question.replace ("{name}", name) + "\n\n" + TRANS ("The tracks stay in the Collection and the files are not touched."),
                    TRANS ("Delete"), TRANS ("Cancel"), &self);

                juce::AlertWindow::showAsync (options, [safeThis, id] (int answer)
                {
                    if (safeThis != nullptr && answer == 1)
                        safeThis->playlists.remove (id);
                });
                break;
            }

            case importIt:  self.importPlaylists (id); break;
            case exportNml: self.exportPlaylist (id, false); break;
            case exportM3u: self.exportPlaylist (id, true); break;
            default:        break;
        }
    });
}

void LibraryPanel::showExplorerMenu (const juce::File& folder)
{
    enum { addFolder = 1, analyseIt };

    const auto folders = library.getFolders();
    const auto isMusicFolder = folders.contains (folder);

    // Inside a music folder every file is in the Collection (save removed ones), so what
    // is missing can be counted without reading the disk. Elsewhere it can't.
    const auto inCollection = std::any_of (folders.begin(), folders.end(), [&folder] (const juce::File& f)
    {
        return folder == f || folder.isAChildOf (f);
    });

    int missing = 0;
    for (const auto& t : library.getTracks())
        if (t.file.isAChildOf (folder) && lacksAnalysis (t))
            ++missing;

    juce::PopupMenu menu;
    menu.addItem (addFolder, TRANS ("Add to the Collection as a music folder"), ! isMusicFolder);
    menu.addItem (analyseIt, TRANS ("Analyse BPM/Key/Genre/Grid/Phrases/Vocals of the tracks missing them")
                                 + (inCollection ? " (" + juce::String (missing) + ")" : juce::String()),
                  ! inCollection || missing > 0);

    juce::Component::SafePointer<LibraryPanel> safeThis (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition(), [safeThis, folder] (int result)
    {
        if (safeThis == nullptr)
            return;

        if (result == addFolder)
        {
            safeThis->library.addFolder (folder);
        }
        else if (result == analyseIt)
        {
            // This folder and its subfolders.
            juce::Array<juce::File> files;
            Library::forEachAudioFile ({ folder }, [&files] (const juce::File& file, const juce::File&, juce::int64, juce::int64)
            {
                files.add (file);
                return true;
            });
            files.sort();

            const auto toAnalyse = safeThis->filesToAnalyse (files);
            if (files.isEmpty())
                safeThis->status.setText (TRANS ("No audio files in that folder"), juce::dontSendNotification);
            else if (toAnalyse.isEmpty())
                safeThis->status.setText (TRANS ("Every track in that folder is already analysed"), juce::dontSendNotification);
            else
                safeThis->analysis.add (toAnalyse);
        }
    });
}

bool LibraryPanel::lacksAnalysis (const TrackInfo& t)
{
    return t.bpm <= 0.0 || ! t.key.isValid() || t.genre.isEmpty() || t.firstBeat < 0.0
        || AnalysisQueue::lacksMarks (t);
}

juce::Array<juce::File> LibraryPanel::getPlaylistTracks (juce::int64 id) const
{
    if (id != 0)
        return playlists.exportTree (id).getAllTracks();

    PlaylistTree all;
    all.folder = true;
    for (const auto& child : playlists.getChildren (0))
        all.children.push_back (playlists.exportTree (child.id));
    return all.getAllTracks();
}

juce::Array<juce::File> LibraryPanel::filesToAnalyse (const juce::Array<juce::File>& files) const
{
    juce::Array<juce::File> result;
    for (const auto& f : files)
    {
        const auto* known = library.findTrack (f);
        if (known == nullptr ? f.existsAsFile() : lacksAnalysis (*known))
            result.add (f);
    }
    return result;
}

//== Playlists ===================================================================
void LibraryPanel::addToPlaylist (juce::int64 playlist, const juce::Array<juce::File>& files, int insertAt)
{
    const auto node = playlists.getNode (playlist);
    if (! node || node->folder || files.isEmpty())
        return;

    const auto added = playlists.addTracks (playlist, files, insertAt);

    // As in Traktor, a playlist's tracks belong to the Collection.
    std::vector<CollectionImporter::Track> outside;
    for (const auto& f : files)
        if (library.findTrack (f) == nullptr && ! library.isRemoved (f) && f.existsAsFile() && Library::isSupportedFile (f))
            outside.push_back ({ f });

    if (! outside.empty())
        library.importTracks (std::move (outside), nullptr);

    loadError = (added > 0 ? TRANS ("Added {count} tracks to {playlist}") : TRANS ("Already in {playlist}"))
                    .replace ("{count}", juce::String (added))
                    .replace ("{playlist}", node->name);
    updateStatus();
}

void LibraryPanel::importPlaylists (juce::int64 parent)
{
    chooser = std::make_unique<juce::FileChooser> (TRANS ("Import playlists"),
                                                   juce::File::getSpecialLocation (juce::File::userMusicDirectory),
                                                   "*.m3u;*.m3u8;*.nml");

    juce::Component::SafePointer<LibraryPanel> safeThis (this);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
                              | juce::FileBrowserComponent::canSelectMultipleItems,
                          [safeThis, parent] (const juce::FileChooser& fc)
    {
        if (safeThis == nullptr)
            return;

        int imported = 0;
        std::vector<CollectionImporter::Track> toCollection;

        for (const auto& file : fc.getResults())
        {
            PlaylistTree tree;

            if (file.hasFileExtension ("nml"))
            {
                const auto xml = juce::parseXML (file);
                if (xml == nullptr)
                    continue;

                tree = PlaylistIO::readTraktor (*xml, file.getFileNameWithoutExtension());

                // BPM, key and grid from the file's collection for the tracks in its playlists.
                const auto all = tree.getAllTracks();
                juce::Array<juce::File> withData;
                for (const auto& t : CollectionImporter::readTraktor (*xml))
                {
                    if (all.contains (t.file))
                    {
                        toCollection.push_back (t);
                        withData.add (t.file);
                    }
                }

                for (const auto& f : all)
                    if (! withData.contains (f))
                        toCollection.push_back ({ f });
            }
            else
            {
                tree.name = file.getFileNameWithoutExtension();
                tree.tracks = PlaylistIO::readM3u (file);
                for (const auto& f : tree.tracks)
                    toCollection.push_back ({ f });
            }

            if (tree.children.empty() && tree.tracks.isEmpty())
                continue;

            safeThis->playlists.importTree (parent, tree);
            ++imported;
        }

        if (! toCollection.empty())
            safeThis->library.importTracks (std::move (toCollection), nullptr);

        safeThis->loadError = imported > 0 ? TRANS ("Playlists imported") : TRANS ("No playlists found in that file");
        safeThis->updateStatus();
    });
}

void LibraryPanel::exportPlaylist (juce::int64 id, bool m3u)
{
    const auto tree = playlists.exportTree (id);
    if (tree.name.isEmpty())
        return;

    const auto safeName = juce::File::createLegalFileName (tree.name);
    chooser = std::make_unique<juce::FileChooser> (m3u ? TRANS ("Export as M3U...") : TRANS ("Export as Traktor NML..."),
                                                   juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
                                                       .getChildFile (safeName + (m3u ? ".m3u8" : ".nml")),
                                                   m3u ? "*.m3u8;*.m3u" : "*.nml");

    juce::Component::SafePointer<LibraryPanel> safeThis (this);
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                          [safeThis, tree, m3u] (const juce::FileChooser& fc)
    {
        const auto file = fc.getResult();
        if (safeThis == nullptr || file == juce::File())
            return;

        auto& self = *safeThis;
        bool ok = false;

        if (m3u)
        {
            ok = file.replaceWithText (PlaylistIO::toM3u (self.tracksFor (tree.tracks)), false, false, "\r\n");
        }
        else
        {
            std::vector<CollectionExporter::Track> tracks;
            for (const auto& info : self.tracksFor (tree.getAllTracks()))
                tracks.push_back ({ info, self.library.getHotcues (info.file) });

            ok = PlaylistIO::toTraktor (tree, tracks)->writeTo (file);
        }

        self.loadError = ok ? TRANS ("Exported") : TRANS ("Could not write the file");
        self.updateStatus();
    });
}

//== Dropping tracks into the playlist shown =====================================
bool LibraryPanel::isInterestedInDragSource (const SourceDetails& details)
{
    return view == View::playlist
        && details.description.toString().startsWith (dragPrefix)
        && collectionTable.getBounds().contains (details.localPosition.toInt());
}

void LibraryPanel::itemDragMove (const SourceDetails& details)
{
    const auto* source = details.sourceComponent.get();
    const auto fromTable = source != nullptr && (source == &collectionTable || collectionTable.isParentOf (source));
    const auto before = dropRow;

    if (canReorderPlaylist())
    {
        const auto p = details.localPosition.toInt() - collectionTable.getPosition();
        dropRow = collectionTable.getInsertionIndexForPosition (p.x, p.y);
    }
    else
    {
        dropRow = fromTable ? -1 : collectionTable.getNumRows(); // added at the end
    }

    if (dropRow != before)
        repaint();
}

void LibraryPanel::itemDragExit (const SourceDetails&)
{
    dropRow = -1;
    repaint();
}

void LibraryPanel::itemDropped (const SourceDetails& details)
{
    const auto row = dropRow;
    dropRow = -1;
    repaint();

    if (view != View::playlist)
        return;

    const auto* source = details.sourceComponent.get();
    const auto fromTable = source != nullptr && (source == &collectionTable || collectionTable.isParentOf (source));
    const auto insertBefore = row < 0 ? -1
                            : row < (int) visible.size() ? visible[(size_t) row]
                            : (visible.empty() ? (int) rows.size() : visible.back() + 1);

    if (fromTable)
    {
        if (canReorderPlaylist() && row >= 0)
            playlists.moveEntries (selectedPlaylist, getSelectedPositions(), insertBefore);
        return;
    }

    const juce::File file (details.description.toString().fromFirstOccurrenceOf (dragPrefix, false, false));
    addToPlaylist (selectedPlaylist, { file }, canReorderPlaylist() ? insertBefore : -1);
}
//== Streaming ===================================================================
void LibraryPanel::showStream (StreamingProvider& provider, View newView)
{
    leaveView();
    view = newView;

    if (streamProvider != &provider)
    {
        streamProvider = &provider;
        genreBox.clear (juce::dontSendNotification);
        const auto genres = provider.getTrendingGenres();

        for (int i = 0; i < genres.size(); ++i)
            genreBox.addItem (genres[i].isEmpty() ? TRANS ("All genres") : genres[i], i + 1);

        genreBox.setSelectedId (1, juce::dontSendNotification);
        streamTable.getHeader().setColumnVisible (colLicence, provider.hasTrackLicences());
    }

    search.setText (savedSearch[view], false);
    stopTimer();

    // Clicking the list shown again refreshes it.
    streamResults.clear();
    streamVisible.clear();
    streamTable.updateContent();
    streamQuery.clear();
    streamHasMore = false;

    updateView();
    selectTreeNodeForView();
    requestStream (false);
}

void LibraryPanel::requestStream (bool nextPage)
{
    if (streamProvider == nullptr || ! showingStream())
        return;

    const auto generation = ++streamGeneration;
    const auto append = nextPage && view == View::streamSearch;
    juce::Component::SafePointer<LibraryPanel> safeThis (this);
    auto callback = [safeThis, generation, append] (StreamingResults results)
    {
        if (safeThis != nullptr)
            safeThis->receiveStream (std::move (results), generation, append);
    };

    streamError.clear();
    loadError.clear();

    if (needsSignIn (*streamProvider))
    {
        streamBusy = false;
        streamResults.clear();
        streamHasMore = false;
        refilterStream();
        updateView();
        return;
    }

    if (view == View::streamOffline)
    {
        StreamingResults results;
        results.tracks = streaming.getOfflineTracks (*streamProvider);
        receiveStream (std::move (results), generation, false);
        return;
    }

    if (view == View::streamTrending)
    {
        const auto genre = streamProvider->getTrendingGenres()[genreBox.getSelectedId() - 1];
        streamBusy = true;
        streaming.getTrending (*streamProvider, genre, std::move (callback));
    }
    else
    {
        const auto query = search.getText().trim();

        if (query.length() < minSearchLength)
        {
            streamBusy = false;
            streamQuery.clear();
            streamResults.clear();
            streamHasMore = false;
            refilterStream();
            updateView();
            return;
        }

        streamPage = append ? streamPage + 1 : 0;
        streamQuery = query;
        streamBusy = true;
        streaming.search (*streamProvider, query, streamPage, std::move (callback));
    }

    if (! append)
    {
        streamResults.clear();
        streamVisible.clear();
        streamTable.updateContent();
    }

    moreButton.setEnabled (false);
    updateStatus();
}

void LibraryPanel::receiveStream (StreamingResults results, int generation, bool append)
{
    if (generation != streamGeneration)
        return; // an older request

    streamBusy = false;
    streamError = results.error;
    streamHasMore = results.hasMore && results.error.isEmpty();

    if (append)
        streamResults.insert (streamResults.end(), std::make_move_iterator (results.tracks.begin()),
                              std::make_move_iterator (results.tracks.end()));
    else
        streamResults = std::move (results.tracks);

    refilterStream();
    updateView();

    // A fresh list starts at its first track, so Enter loads it right away.
    if (! append && streamTable.getSelectedRow() < 0 && ! streamVisible.empty())
        streamTable.selectRow (0);
}

void LibraryPanel::refilterStream()
{
    const auto* selected = getSelectedStreamTrack();
    const auto selectedUid = selected != nullptr ? selected->getUid() : juce::String();

    // The trending chart is filtered here by the search box; search results come
    // filtered from the service.
    juce::StringArray words;
    if (view == View::streamTrending || view == View::streamOffline)
        words.addTokens (search.getText().toLowerCase(), true);
    words.removeEmptyStrings();

    const auto compatibleOnly = compatibleButton.getToggleState() && referenceKey.isValid();

    streamVisible.clear();
    for (int i = 0; i < (int) streamResults.size(); ++i)
    {
        const auto& t = streamResults[(size_t) i];

        if (compatibleOnly && ! t.key.isCompatibleWith (referenceKey))
            continue;

        if (! words.isEmpty())
        {
            const auto haystack = (t.artist + " " + t.title + " " + t.genre).toLowerCase();
            bool all = true;

            for (const auto& w : words)
                all = all && haystack.contains (w);

            if (! all)
                continue;
        }

        streamVisible.push_back (i);
    }

    if (streamSortColumn != 0)
    {
        std::stable_sort (streamVisible.begin(), streamVisible.end(), [this] (int a, int b)
        {
            const auto& x = streamResults[(size_t) a];
            const auto& y = streamResults[(size_t) b];
            int result = 0;

            switch (streamSortColumn)
            {
                case colTitle:    result = x.title.compareNatural (y.title); break;
                case colBpm:      result = compareNumbers (x.bpm, y.bpm); break;
                case colKey:      result = x.key.sortIndex() - y.key.sortIndex(); break;
                case colDuration: result = compareNumbers (x.duration, y.duration); break;
                case colGenre:    result = x.genre.compareNatural (y.genre); break;
                case colLicence:  result = x.licence.compareNatural (y.licence); break;
                default:          result = x.artist.compareNatural (y.artist); break;
            }

            return streamSortForwards ? result < 0 : result > 0;
        });
    }

    streamTable.updateContent();

    int newRow = -1;
    for (int r = 0; r < (int) streamVisible.size() && newRow < 0; ++r)
        if (streamResults[(size_t) streamVisible[(size_t) r]].getUid() == selectedUid)
            newRow = r;

    if (newRow >= 0)
        streamTable.selectRow (newRow);
    else
        streamTable.deselectAllRows();

    streamTable.repaint();
    updateStatus();
}

const StreamingTrack* LibraryPanel::getSelectedStreamTrack() const
{
    const auto row = streamTable.getSelectedRow();
    return juce::isPositiveAndBelow (row, (int) streamVisible.size()) ? &streamResults[(size_t) streamVisible[(size_t) row]]
                                                                       : nullptr;
}

bool LibraryPanel::needsSignIn (const StreamingProvider& provider)
{
    return provider.needsAccount() && ! provider.getAccount().signedIn;
}

void LibraryPanel::showAccount (StreamingProvider& provider)
{
    juce::Component::SafePointer<LibraryPanel> safeThis (this);
    const auto name = provider.getName();

    const auto report = [safeThis, name] (bool ok, const juce::String& error)
    {
        if (safeThis == nullptr)
            return;
        safeThis->loadError = ok ? juce::String() : name + ": " + TRANS (error);
        safeThis->updateStatus();
        if (safeThis->showingStream())
            safeThis->requestStream (false);
    };

    if (! provider.getAccount().signedIn)
    {
        loadError = TRANS ("Sign in to {service} in your browser...").replace ("{service}", name);
        updateStatus();
        streaming.signIn (provider, report);
        return;
    }

    enum { checkPlan = 1, signOut };
    juce::PopupMenu menu;
    menu.addItem (checkPlan, TRANS ("Check my subscription"));
    menu.addItem (signOut, TRANS ("Sign out of {service}").replace ("{service}", name)
                             + (provider.getAccount().offlineLimit > 0 ? " (" + TRANS ("deletes the offline tracks") + ")" : juce::String()));

    menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition(), [safeThis, &provider, report] (int result)
    {
        if (safeThis == nullptr)
            return;

        if (result == checkPlan)
            safeThis->streaming.checkAccount (provider, report);
        else if (result == signOut)
            safeThis->streaming.signOut (provider);
    });
}

void LibraryPanel::showStreamMenu (int row)
{
    streamTable.selectRow (row);
    const auto* track = getSelectedStreamTrack();
    if (track == nullptr || streamProvider == nullptr)
        return;

    enum { loadA = 1, loadB, openPage, saveOffline, removeOffline };

    juce::PopupMenu menu;
    menu.addItem (loadA, TRANS ("Load on deck A"), track->playable);
    menu.addItem (loadB, TRANS ("Load on deck B"), track->playable);
    menu.addSeparator();
    menu.addItem (openPage, TRANS ("Open on") + " " + streamProvider->getName(), track->pageUrl.isNotEmpty());

    if (streamProvider->getAccount().offlineLimit > 0)
    {
        menu.addSeparator();
        if (streaming.isOffline (*track))
            menu.addItem (removeOffline, TRANS ("Remove from offline"));
        else
            menu.addItem (saveOffline, TRANS ("Save for offline"), streaming.canSaveOffline (*streamProvider));
    }

    juce::Component::SafePointer<LibraryPanel> safeThis (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition(),
                        [safeThis, page = track->pageUrl, chosen = *track] (int result)
    {
        if (safeThis == nullptr)
            return;

        switch (result)
        {
            case loadA:    safeThis->loadSelected (0); break;
            case loadB:    safeThis->loadSelected (1); break;
            case openPage: juce::URL (page).launchInDefaultBrowser(); break;
            case removeOffline: safeThis->streaming.removeOffline (chosen); break;
            case saveOffline:
                safeThis->loadError = TRANS ("Saving for offline...");
                safeThis->updateStatus();
                safeThis->streaming.saveOffline (chosen, [safeThis] (bool ok, const juce::String& error)
                {
                    if (safeThis == nullptr)
                        return;
                    safeThis->loadError = ok ? TRANS ("Saved for offline") : TRANS ("Could not save for offline") + " (" + TRANS (error) + ")";
                    safeThis->updateStatus();
                });
                break;
            default:       break;
        }

        if (safeThis->onReturnFocus != nullptr)
            safeThis->onReturnFocus();
    });
}

void LibraryPanel::timerCallback()
{
    // The search box stopped changing: ask the service.
    stopTimer();
    requestStream (false);
}

//== Keyboard ====================================================================
void LibraryPanel::focusSearch()
{
    if (view == View::session || view == View::albumWall)
        showCollection();

    search.grabKeyboardFocus();
    search.selectAll();
}

void LibraryPanel::moveSelection (int delta)
{
    if (view == View::albumWall)
        return;

    auto& table = currentTable();
    const auto rows = table.getNumRows();

    if (rows == 0)
        return;

    const auto current = table.getSelectedRow();
    const auto next = current < 0 ? (delta > 0 ? 0 : rows - 1) : juce::jlimit (0, rows - 1, current + delta);
    table.selectRow (next);
}

void LibraryPanel::loadSelected (int deck)
{
    if (view == View::albumWall)
        return;

    if (showingStream())
    {
        if (const auto* track = getSelectedStreamTrack())
        {
            if (! track->playable)
            {
                status.setText (TRANS ("This track cannot be streamed"), juce::dontSendNotification);
                return;
            }

            loadError.clear();
            focus.set (deck);
            streaming.loadOnDeck (deck, *track);
            updateStatus();
        }
        return;
    }

    const auto file = getSelectedFile();

    if (file != juce::File())
    {
        loadError.clear();
        focus.set (deck);
        engine.loadTrack (deck, file); // reports a missing or unreadable file
    }
}

void LibraryPanel::textEditorTextChanged (juce::TextEditor&)
{
    switch (view)
    {
        case View::collection:
        case View::playlist:
        case View::explorer:       refilter(); break;
        case View::streamTrending:
        case View::streamOffline:  refilterStream(); break;
        case View::streamSearch:   startTimer (searchDelayMs); break;
        case View::session:
        case View::albumWall:      break;
    }
}

bool LibraryPanel::selectAllTracks()
{
    if (! showingTracks() || visible.empty())
        return false;

    collectionTable.selectRangeOfRows (0, (int) visible.size() - 1, true);
    return true;
}

bool LibraryPanel::removeSelectedTracks()
{
    if (view == View::playlist)
    {
        const auto positions = getSelectedPositions();
        if (positions.empty())
            return false;

        collectionTable.deselectAllRows();
        playlists.removeEntries (selectedPlaylist, positions);
        return true;
    }

    if (view != View::collection)
        return false;

    const auto files = getSelectedFiles();
    if (files.isEmpty())
        return false;

    const auto question = files.size() == 1
        ? TRANS ("Remove this track from the Collection?") + "\n" + files[0].getFileName()
        : TRANS ("Remove these tracks from the Collection?") + " (" + juce::String (files.size()) + ")";

    const auto options = juce::MessageBoxOptions::makeOptionsOkCancel (
        juce::MessageBoxIconType::QuestionIcon, TRANS ("Remove from Collection"),
        question + "\n\n" + TRANS ("The files are not deleted. Their hotcues are. Removed tracks don't come back when "
                                    "the folders are scanned; Preferences > Library can restore them."),
        TRANS ("Remove"), TRANS ("Cancel"), this);

    juce::Component::SafePointer<LibraryPanel> safeThis (this);
    juce::AlertWindow::showAsync (options, [safeThis, files] (int result)
    {
        if (safeThis == nullptr)
            return;

        if (result == 1)
        {
            safeThis->collectionTable.deselectAllRows();
            safeThis->library.removeTracks (files);
        }

        if (safeThis->onReturnFocus != nullptr)
            safeThis->onReturnFocus();
    });

    return true;
}

void LibraryPanel::textEditorReturnKeyPressed (juce::TextEditor&)
{
    // Searching a service: Enter searches now if the text changed, else loads the track.
    if (view == View::streamSearch && (isTimerRunning() || search.getText().trim() != streamQuery))
    {
        stopTimer();
        requestStream (false);
        return;
    }

    loadSelected (focus.get());

    if (onReturnFocus != nullptr)
        onReturnFocus();
}

void LibraryPanel::textEditorEscapeKeyPressed (juce::TextEditor&)
{
    search.clear();
    textEditorTextChanged (search);

    if (onReturnFocus != nullptr)
        onReturnFocus();
}

bool LibraryPanel::keyPressed (const juce::KeyPress& key, juce::Component*)
{
    // Arrow keys move through the results while typing a search.
    if (key == juce::KeyPress::upKey)   { moveSelection (-1); return true; }
    if (key == juce::KeyPress::downKey) { moveSelection (1);  return true; }
    return false;
}

//== Folders and export ==========================================================
void LibraryPanel::chooseFolderToAnalyse()
{
    chooser = std::make_unique<juce::FileChooser> (TRANS ("Choose a folder to analyse"),
                                                   juce::File::getSpecialLocation (juce::File::userMusicDirectory));

    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                          [this] (const juce::FileChooser& fc)
    {
        if (fc.getResult().isDirectory() && analysis.addFolder (fc.getResult()) == 0)
            status.setText (TRANS ("No audio files in that folder"), juce::dontSendNotification);
    });
}

void LibraryPanel::chooseFolder()
{
    chooser = std::make_unique<juce::FileChooser> (TRANS ("Choose a music folder"),
                                                   juce::File::getSpecialLocation (juce::File::userMusicDirectory));

    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                          [this] (const juce::FileChooser& fc)
    {
        if (fc.getResult().isDirectory())
            library.addFolder (fc.getResult());
    });
}

void LibraryPanel::exportSession (bool csv)
{
    if (view != View::session)
        return;

    juce::Time started;
    for (const auto& s : sessions)
        if (s.id == selectedSession)
            started = s.started;

    const auto name = "FluidoDJ " + started.formatted ("%Y-%m-%d %H-%M") + (csv ? ".csv" : ".txt");
    chooser = std::make_unique<juce::FileChooser> (csv ? TRANS ("Export CSV") : TRANS ("Export text"),
                                                   juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile (name),
                                                   csv ? "*.csv" : "*.txt");

    const auto content = csv ? History::toCsv (plays) : History::toText (plays, started);

    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this, content] (const juce::FileChooser& fc)
    {
        const auto file = fc.getResult();
        if (file == juce::File())
            return;

        const auto ok = file.replaceWithText (content, false, false, "\r\n");
        status.setText (ok ? TRANS ("Exported") : TRANS ("Could not write the file"), juce::dontSendNotification);
    });
}

} // namespace bati
