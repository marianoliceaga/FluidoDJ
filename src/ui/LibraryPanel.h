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

namespace bati
{

/** The library browser: a sidebar (Collection, Streaming services, History sessions),
    a search box, the track table, the streaming results and the history table.

    Tracks harmonically compatible with the focused deck are highlighted, and can be
    filtered. Tracks played in this session are marked. Rows can be dragged to a deck,
    double-clicked or loaded with Enter. Streamed tracks are downloaded when loaded. */
class LibraryPanel : public juce::Component,
                     private juce::ChangeListener,
                     private juce::TextEditor::Listener,
                     private juce::KeyListener,
                     private juce::Timer
{
public:
    LibraryPanel (Library&, History&, AudioEngine&, DeckFocus&, Settings&, Localisation&, AnalysisQueue&, StreamingService&);
    ~LibraryPanel() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    /** Keyboard actions from the main window. */
    void focusSearch();
    void moveSelection (int delta);
    void loadSelected (int deck);

    /** Ctrl+A: selects every track the Collection shows (only the search results while
        searching). False when the Collection is not the view on screen. */
    bool selectAllTracks();

    /** Delete key / context menu: asks, then takes the selected tracks out of the
        Collection (files are not touched). False when the Collection is not on screen
        or nothing is selected. */
    bool removeSelectedTracks();

    /** AlbumWall's tab, shown in place of the tables when its sidebar row is chosen. */
    void setAlbumWallPanel (juce::Component*);
    void showAlbumWall();

    /** Called when the search box gives the keyboard back (Enter / Esc). */
    std::function<void()> onReturnFocus;

    /** Drag description prefix used for tracks dragged from the table. */
    static constexpr const char* dragPrefix = "track:";

private:
    class SidebarModel;
    class CollectionModel;
    class HistoryModel;
    class StreamModel;
    friend class SidebarModel;
    friend class CollectionModel;
    friend class HistoryModel;
    friend class StreamModel;

    enum Column { colPlayed = 1, colArtist, colTitle, colBpm, colKey, colDuration, colGenre, colLicence, colFolder };
    enum HistoryColumn { hTime = 1, hDeck, hArtist, hTitle };

    /** What the right side shows. */
    enum class View { collection, streamTrending, streamSearch, streamOffline, session, albumWall };

    /** One sidebar row. */
    struct SidebarRow
    {
        enum class Kind { collection, albumWall, heading, account, trending, search, offline, session } kind;
        juce::String text;                 // headings
        StreamingProvider* provider = nullptr;
        juce::int64 session = 0;
    };

    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;
    void textEditorTextChanged (juce::TextEditor&) override;
    void textEditorReturnKeyPressed (juce::TextEditor&) override;
    void textEditorEscapeKeyPressed (juce::TextEditor&) override;
    bool keyPressed (const juce::KeyPress&, juce::Component*) override;
    using juce::Component::keyPressed;

    void retranslate();
    void refilter();
    void updateReferenceKey();
    void updateStatus();
    void refreshSessions();
    void showCollection();
    void showSession (juce::int64 session);
    void chooseFolder();
    /** Analyses every audio file in a folder and its subfolders, filling in missing BPM and key tags. */
    void chooseFolderToAnalyse();
    void exportSession (bool csv);
    juce::File getSelectedFile() const;
    juce::Array<juce::File> getSelectedFiles() const;
    void showTrackMenu (int row);

    /** Shows "Data provided by Discogs" under the collection while the selected track's
        genre came from Discogs (their API terms ask for it next to the data). */
    void updateGenreCredit();
    bool showingCollection() const { return view == View::collection; }
    bool showingStream() const     { return view == View::streamTrending || view == View::streamSearch || view == View::streamOffline; }
    juce::TableListBox& currentTable();
    void updateView();
    void rebuildSidebar();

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
    History& history;
    AudioEngine& engine;
    DeckFocus& focus;
    Settings& settings;
    Localisation& localisation;
    AnalysisQueue& analysis;
    StreamingService& streaming;

    std::unique_ptr<SidebarModel> sidebarModel;
    std::unique_ptr<CollectionModel> collectionModel;
    std::unique_ptr<HistoryModel> historyModel;
    std::unique_ptr<StreamModel> streamModel;

    juce::ListBox sidebar;
    juce::TextEditor search;
    juce::TextButton compatibleButton, exportTextButton, exportCsvButton, addFolderButton, moreButton;
    juce::ComboBox genreBox;
    juce::Label status, emptyMessage, streamNotice;
    juce::HyperlinkButton termsLink, privacyLink, genreCredit;
    juce::TableListBox collectionTable, historyTable, streamTable;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::Component* albumWallPanel = nullptr;

    std::vector<SidebarRow> sidebarRows;
    std::vector<int> visible;                 // indexes into library.getTracks()
    std::vector<History::Session> sessions;
    std::vector<History::Play> plays;
    View view = View::collection;
    juce::int64 selectedSession = 0;          // the session shown in View::session
    MusicalKey referenceKey;
    int sortColumn = colArtist;
    bool sortForwards = true;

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
