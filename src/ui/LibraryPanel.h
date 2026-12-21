#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "app/Settings.h"
#include "audio/AudioEngine.h"
#include "control/DeckFocus.h"
#include "analysis/AnalysisQueue.h"
#include "i18n/Localisation.h"
#include "library/History.h"
#include "library/Library.h"
#include "streaming/StreamingService.h"

#include <map>
#include <unordered_map>

namespace bati
{

/** The library browser, laid out like Traktor's: a tree on the left (Collection,
    Playlists with folders, Explorer, History, AlbumWall, Streaming), a search box with a
    field filter, and the track table of the chosen node.

    The track table's columns can be chosen (right-click its header), moved and resized,
    and are remembered. Tracks harmonically compatible with the focused deck are
    highlighted and can be filtered; tracks played in this session are ticked and tracks
    on a deck carry its letter. Rows can be dragged to a deck or a playlist, double-clicked
    or loaded with Enter. A playlist's tracks can be reordered by dragging while it is
    sorted by its # column. Streamed tracks are downloaded when loaded. */
class LibraryPanel : public juce::Component,
                     public juce::DragAndDropTarget,
                     private juce::ChangeListener,
                     private juce::TextEditor::Listener,
                     private juce::KeyListener,
                     private juce::TableHeaderComponent::Listener,
                     private juce::Timer
{
public:
    LibraryPanel (Library&, History&, AudioEngine&, DeckFocus&, Settings&, Localisation&, AnalysisQueue&, StreamingService&);
    ~LibraryPanel() override;

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;

    /** Keyboard actions from the main window. */
    void focusSearch();
    void moveSelection (int delta);
    void loadSelected (int deck);

    /** The tree: moves to the previous / next visible node and shows it (delta rows),
        opens or closes the selected folder (open: 1 = open, 0 = close, -1 = toggle). */
    void moveTreeSelection (int delta);
    void openTreeNode (int open);

    /** Ctrl+A: selects every track the table shows (only the search results while
        searching). False when no track table is on screen. */
    bool selectAllTracks();

    /** Delete key / context menu: in the Collection asks, then takes the selected tracks
        out of it (files are not touched); in a playlist takes them out of the playlist.
        False when neither is on screen or nothing is selected. */
    bool removeSelectedTracks();

    /** AlbumWall's tab, shown in place of the tables when its tree node is chosen. */
    void setAlbumWallPanel (juce::Component*);
    void showAlbumWall();

    /** Called when the search box gives the keyboard back (Enter / Esc). */
    std::function<void()> onReturnFocus;
    /** "Play with AlbumWall" on a playlist or playlist folder of the tree. */
    std::function<void (juce::int64)> onPlayPlaylistWithAlbumWall;

    /** Drag description prefix used for tracks dragged from the tables. */
    static constexpr const char* dragPrefix = "track:";

    // DragAndDropTarget: reordering a playlist, dropping tracks into it.
    bool isInterestedInDragSource (const SourceDetails&) override;
    void itemDragMove (const SourceDetails&) override;
    void itemDragExit (const SourceDetails&) override;
    void itemDropped (const SourceDetails&) override;

private:
    class TreeNode;
    class CollectionModel;
    class HistoryModel;
    class StreamModel;
    class TrackHeader;
    friend class TreeNode;
    friend class CollectionModel;
    friend class HistoryModel;
    friend class StreamModel;
    friend class TrackHeader;

    enum Column { colPlayed = 1, colArtist, colTitle, colBpm, colKey, colDuration, colGenre, colLicence, colFolder,
                  colAlbum, colLastPlayed, colIndex, colFileName };
    enum HistoryColumn { hTime = 1, hDeck, hArtist, hTitle };

    /** Search box field filter (Traktor's search field menu). */
    enum class Field { all = 1, title, artist, album, genre, bpm, key, folder };

    /** What the right side shows. */
    enum class View { collection, playlist, explorer, streamTrending, streamSearch, streamOffline, session, albumWall };

    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;
    void textEditorTextChanged (juce::TextEditor&) override;
    void textEditorReturnKeyPressed (juce::TextEditor&) override;
    void textEditorEscapeKeyPressed (juce::TextEditor&) override;
    bool keyPressed (const juce::KeyPress&, juce::Component*) override;
    using juce::Component::keyPressed;

    void tableColumnsChanged (juce::TableHeaderComponent*) override;
    void tableColumnsResized (juce::TableHeaderComponent*) override;
    void tableSortOrderChanged (juce::TableHeaderComponent*) override {}

    void retranslate();
    void reloadRows();
    void refilter();
    bool matchesSearch (const TrackInfo&, const juce::StringArray& words, Field) const;
    void updateReferenceKey();
    void updateStatus();
    void showCollection();
    void showPlaylist (juce::int64 id);
    void showExplorer (const juce::File& folder);
    void showSession (juce::int64 session);
    void leaveView();
    void chooseFolder();
    /** Analyses every audio file in a folder and its subfolders, filling in missing BPM and key tags. */
    void chooseFolderToAnalyse();
    void exportSession (bool csv);
    juce::File getSelectedFile() const;
    juce::Array<juce::File> getSelectedFiles() const;
    /** Positions in the shown playlist of the selected rows. */
    std::vector<int> getSelectedPositions() const;
    void showTrackMenu (int row);

    /** Shows "Data provided by Discogs" under the collection while the selected track's
        genre came from Discogs (their API terms ask for it next to the data). */
    void updateGenreCredit();
    bool showingTracks() const     { return view == View::collection || view == View::playlist || view == View::explorer; }
    bool showingStream() const     { return view == View::streamTrending || view == View::streamSearch || view == View::streamOffline; }
    bool canReorderPlaylist() const;
    /** The # column and the playlist order in playlists; the user's sorting elsewhere. */
    void applyViewColumns();
    juce::TableListBox& currentTable();
    void updateView();
    void updateDeckFiles();

    // Tree
    void buildTree();
    void rebuildPlaylists();
    void rebuildSessions();
    void rebuildStreaming();
    void selectTreeNodeForView();
    void saveTreeState();
    void showPlaylistMenu (juce::int64 id, bool folder);
    void showExplorerMenu (const juce::File&);

    /** Whether a track lacks its BPM, key, genre or beat grid. */
    static bool lacksAnalysis (const TrackInfo&);
    /** Every track of a playlist, or of every playlist under a folder (0 = all playlists). */
    juce::Array<juce::File> getPlaylistTracks (juce::int64 id) const;
    /** Of these files, the ones to analyse: Collection tracks missing data, plus files the
        Collection doesn't have (their tags are read when analysed). */
    juce::Array<juce::File> filesToAnalyse (const juce::Array<juce::File>&) const;
    void askName (const juce::String& title, const juce::String& initial, std::function<void (juce::String)>);
    /** Writes a genre chosen by hand into the files' tags and the library (as their own). */
    void setGenre (const juce::Array<juce::File>&, const juce::String& genre);
    void importPlaylists (juce::int64 parent);
    void exportPlaylist (juce::int64 id, bool m3u);
    /** Adds files to a playlist, and files not in the Collection to it. */
    void addToPlaylist (juce::int64 playlist, const juce::Array<juce::File>&, int insertAt = -1);
    void addPlaylistItems (juce::PopupMenu&, juce::int64 parent, int& nextId, std::map<int, juce::int64>& ids);
    std::vector<TrackInfo> tracksFor (const juce::Array<juce::File>&) const;

    // Streaming
    void showStream (StreamingProvider&, View);
    void requestStream (bool nextPage);
    void receiveStream (StreamingResults, int generation, bool append);
    void refilterStream();
    const StreamingTrack* getSelectedStreamTrack() const;
    void showStreamMenu (int row);
    /** Signs in to a service with an account, or offers to sign out. */
    void showAccount (StreamingProvider&);
    /** True when the service needs an account and nobody is signed in. */
    static bool needsSignIn (const StreamingProvider&);

    Library& library;
    Playlists& playlists;
    History& history;
    AudioEngine& engine;
    DeckFocus& focus;
    Settings& settings;
    Localisation& localisation;
    AnalysisQueue& analysis;
    StreamingService& streaming;

    std::unique_ptr<CollectionModel> collectionModel;
    std::unique_ptr<HistoryModel> historyModel;
    std::unique_ptr<StreamModel> streamModel;

    juce::TreeView tree;
    std::unique_ptr<TreeNode> treeRoot;
    TreeNode* collectionNode = nullptr;
    TreeNode* playlistsNode = nullptr;
    TreeNode* explorerNode = nullptr;
    TreeNode* historyNode = nullptr;
    TreeNode* albumWallNode = nullptr;
    TreeNode* streamingNode = nullptr;

    /** Library text size (Preferences): text scale and row height of the tree and lists. */
    float textScale = 1.0f;
    int rowHeight = 24;
    void applyTextSize();
    bool updatingTree = false;               // selection changes made by the code don't show nodes

    juce::TextEditor search;
    juce::ComboBox fieldBox;
    juce::TextButton compatibleButton, exportTextButton, exportCsvButton, addFolderButton, moreButton;
    juce::ComboBox genreBox;
    juce::Label status, emptyMessage, streamNotice;
    juce::HyperlinkButton termsLink, privacyLink, genreCredit;
    juce::TableListBox collectionTable, historyTable, streamTable;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::Component* albumWallPanel = nullptr;

    std::vector<TrackInfo> rows;              // the chosen node's tracks (a playlist: in its order)
    std::vector<int> visible;                 // indexes into rows
    std::vector<History::Session> sessions;
    std::vector<History::Play> plays;
    std::unordered_map<juce::String, juce::int64> lastPlayed; // path -> ms
    std::array<juce::String, 2> deckFiles;    // paths of the tracks on decks A and B
    View view = View::collection;
    juce::int64 selectedSession = 0;          // the session shown in View::session
    juce::int64 selectedPlaylist = 0;         // the playlist shown in View::playlist
    juce::File explorerFolder;                // the folder shown in View::explorer
    int explorerGeneration = 0;               // tag reads for older folders are dropped
    std::unordered_map<juce::String, TrackInfo> explorerCache; // tags of shown files outside the Collection
    int otherSortColumn = colArtist;          // sorting outside playlists
    bool otherSortForwards = true;
    MusicalKey referenceKey;
    int dropRow = -1;                         // playlist drop position while dragging (row), -1 = none
    juce::String savedColumns;                // the header state last saved

    StreamingProvider* streamProvider = nullptr;
    std::vector<StreamingTrack> streamResults;
    std::vector<int> streamVisible;           // indexes into streamResults
    juce::String streamQuery;                 // the search the results are for
    juce::String streamError, loadError;
    std::map<View, juce::String> savedSearch; // each view keeps its own search text
    int streamPage = 0;
    int streamGeneration = 0;                 // answers to older requests are dropped
    bool streamBusy = false, streamHasMore = false;
    int streamSortColumn = 0;                 // 0 = the service's order
    bool streamSortForwards = true;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LibraryPanel)
};

} // namespace bati
