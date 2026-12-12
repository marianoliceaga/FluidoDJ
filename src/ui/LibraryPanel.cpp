#include "ui/LibraryPanel.h"

#include "ui/BatiLookAndFeel.h"

namespace bati
{

namespace
{
    constexpr int sidebarWidth = 190;
    constexpr int toolbarHeight = 30;
    constexpr int footerHeight = 24;
    constexpr int rowHeight = 24;
    constexpr int searchDelayMs = 450;
    constexpr int minSearchLength = 2;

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

    void drawKeyChip (juce::Graphics& g, juce::Rectangle<float> area, const MusicalKey& key, KeyNotation notation)
    {
        if (! key.isValid())
            return;

        const auto chip = area.reduced (3.0f, 3.0f);
        g.setColour (key.getColour());
        g.fillRoundedRectangle (chip, 4.0f);
        g.setColour (Palette::background);
        g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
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

    juce::Colour rowColour (int row, bool selected, bool compatible)
    {
        auto colour = row % 2 == 0 ? Palette::background : Palette::background.brighter (0.03f);

        if (compatible)
            colour = colour.interpolatedWith (compatibleTint, 0.13f);

        return selected ? Palette::deckA.withAlpha (0.35f) : colour;
    }

    int compareNumbers (double a, double b) { return a < b ? -1 : (a > b ? 1 : 0); }
}

//== Sidebar =====================================================================
class LibraryPanel::SidebarModel : public juce::ListBoxModel
{
public:
    explicit SidebarModel (LibraryPanel& p) : panel (p) {}

    int getNumRows() override { return (int) panel.sidebarRows.size(); }

    void paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool) override
    {
        if (! juce::isPositiveAndBelow (row, getNumRows()))
            return;

        const auto& item = panel.sidebarRows[(size_t) row];
        const auto area = juce::Rectangle<int> (0, 0, width, height).reduced (8, 0);
        using Kind = SidebarRow::Kind;

        const auto isSelected = (item.kind == Kind::collection && panel.view == View::collection)
                             || (item.kind == Kind::albumWall && panel.view == View::albumWall)
                             || (item.kind == Kind::trending && panel.view == View::streamTrending && panel.streamProvider == item.provider)
                             || (item.kind == Kind::search && panel.view == View::streamSearch && panel.streamProvider == item.provider)
                             || (item.kind == Kind::offline && panel.view == View::streamOffline && panel.streamProvider == item.provider)
                             || (item.kind == Kind::session && panel.view == View::session && item.session == panel.selectedSession);

        if (isSelected)
        {
            g.setColour (Palette::accent.withAlpha (0.18f));
            g.fillRect (0, 0, width, height);
        }

        switch (item.kind)
        {
            case Kind::collection:
                g.setColour (Palette::text);
                g.setFont (juce::FontOptions (14.0f, juce::Font::bold));
                g.drawText (TRANS ("Collection") + " (" + juce::String ((int) panel.library.getTracks().size()) + ")",
                            area, juce::Justification::centredLeft);
                break;

            case Kind::albumWall:
                g.setColour (Palette::albumWall);
                g.setFont (juce::FontOptions (14.0f, juce::Font::bold));
                g.drawText ("AlbumWall", area, juce::Justification::centredLeft);
                break;

            case Kind::heading:
                g.setColour (Palette::accent);
                g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
                g.drawText (TRANS (item.text).toUpperCase(), area, juce::Justification::bottomLeft);
                break;

            case Kind::trending:
            case Kind::search:
                g.setColour (Palette::text);
                g.setFont (juce::FontOptions (13.0f));
                g.drawText (item.provider->getName() + juce::String::fromUTF8 (" \xc2\xb7 ")
                              + (item.kind == Kind::trending ? TRANS ("Trending") : TRANS ("Search")),
                            area.withTrimmedLeft (8), juce::Justification::centredLeft);
                break;

            case Kind::account:
            {
                const auto account = item.provider->getAccount();
                g.setColour (account.signedIn ? Palette::textDim : Palette::accent);
                g.setFont (juce::FontOptions (13.0f, account.signedIn ? juce::Font::plain : juce::Font::bold));
                auto label = item.provider->getName() + juce::String::fromUTF8 (" \xc2\xb7 ");
                if (! account.signedIn)
                    label += TRANS ("Sign in");
                else
                    label += (account.user.isNotEmpty() ? account.user : TRANS ("Signed in"))
                           + (account.plan.isNotEmpty() ? " (" + account.plan + ")" : juce::String());
                g.drawText (label, area.withTrimmedLeft (8), juce::Justification::centredLeft);
                break;
            }

            case Kind::offline:
                g.setColour (Palette::text);
                g.setFont (juce::FontOptions (13.0f));
                g.drawText (item.provider->getName() + juce::String::fromUTF8 (" \xc2\xb7 ") + TRANS ("Offline") + " ("
                              + juce::String ((int) panel.streaming.getOfflineTracks (*item.provider).size()) + ")",
                            area.withTrimmedLeft (8), juce::Justification::centredLeft);
                break;

            case Kind::session:
            {
                const auto it = std::find_if (panel.sessions.begin(), panel.sessions.end(),
                                              [&] (const auto& s) { return s.id == item.session; });
                if (it == panel.sessions.end())
                    break;

                const auto isCurrent = it->id == panel.history.getCurrentSession();
                g.setColour (isCurrent ? Palette::text : Palette::textDim);
                g.setFont (juce::FontOptions (13.0f));
                const auto label = (isCurrent ? TRANS ("Current session") : it->started.formatted ("%d/%m/%Y %H:%M"))
                                 + " (" + juce::String (it->numPlays) + ")";
                g.drawText (label, area.withTrimmedLeft (8), juce::Justification::centredLeft);
                break;
            }
        }
    }

    void listBoxItemClicked (int row, const juce::MouseEvent&) override
    {
        if (! juce::isPositiveAndBelow (row, getNumRows()))
            return;

        const auto item = panel.sidebarRows[(size_t) row];
        using Kind = SidebarRow::Kind;

        switch (item.kind)
        {
            case Kind::collection: panel.showCollection(); break;
            case Kind::albumWall:  panel.showAlbumWall(); break;
            case Kind::trending:   panel.showStream (*item.provider, View::streamTrending); break;
            case Kind::search:     panel.showStream (*item.provider, View::streamSearch); break;
            case Kind::offline:    panel.showStream (*item.provider, View::streamOffline); break;
            case Kind::account:    panel.showAccount (*item.provider); break;
            case Kind::session:    panel.showSession (item.session); break;
            case Kind::heading:    break;
        }
    }

private:
    LibraryPanel& panel;
};

//== Collection table ============================================================
class LibraryPanel::CollectionModel : public juce::TableListBoxModel
{
public:
    explicit CollectionModel (LibraryPanel& p) : panel (p) {}

    int getNumRows() override { return (int) panel.visible.size(); }

    const TrackInfo& trackAt (int row) const { return panel.library.getTracks()[(size_t) panel.visible[(size_t) row]]; }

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
        const auto played = panel.history.wasPlayedThisSession (track.file);
        const auto area = juce::Rectangle<float> (0.0f, 0.0f, (float) width, (float) height);
        const auto textColour = played ? Palette::textDim : Palette::text;

        g.setFont (juce::FontOptions (14.0f));
        g.setColour (textColour);

        switch (column)
        {
            case colPlayed:
                if (played)
                    drawCheck (g, area, Palette::accent);
                break;

            case colFolder:
                g.drawText (track.getFolderName(), area.reduced (4.0f, 0.0f), juce::Justification::centredLeft, true);
                break;

            case colArtist:
                g.drawText (track.artist, area.reduced (4.0f, 0.0f), juce::Justification::centredLeft, true);
                break;

            case colTitle:
                g.drawText (track.getTitleOrFileName(), area.reduced (4.0f, 0.0f), juce::Justification::centredLeft, true);
                break;

            case colBpm:
                if (track.bpm > 0.0)
                    g.drawText (juce::String (track.bpm, 1), area.reduced (6.0f, 0.0f), juce::Justification::centredRight);
                break;

            case colKey:
                drawKeyChip (g, area, track.key, panel.settings.getKeyNotation());
                break;

            case colDuration:
                if (track.duration > 0.0)
                    g.drawText (formatDuration (track.duration), area.reduced (8.0f, 0.0f), juce::Justification::centredRight);
                break;

            case colGenre:
                if (track.isGenreGuess())
                    g.setColour (Palette::textDim);
                g.drawText (track.getDisplayGenre(), area.reduced (4.0f, 0.0f), juce::Justification::centredLeft, true);
                break;

            default:
                break;
        }
    }

    void sortOrderChanged (int column, bool forwards) override
    {
        panel.sortColumn = column;
        panel.sortForwards = forwards;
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

    juce::var getDragSourceDescription (const juce::SparseSet<int>& rows) override
    {
        if (rows.isEmpty() || ! juce::isPositiveAndBelow (rows[0], getNumRows()))
            return {};

        return juce::String (dragPrefix) + trackAt (rows[0]).file.getFullPathName();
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

        g.setFont (juce::FontOptions (14.0f));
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
                drawKeyChip (g, area, track.key, panel.settings.getKeyNotation());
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
        g.setFont (juce::FontOptions (14.0f));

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
    : library (lib), history (hist), engine (e), focus (f), settings (s), localisation (l), analysis (a), streaming (st),
      sidebarModel (std::make_unique<SidebarModel> (*this)),
      collectionModel (std::make_unique<CollectionModel> (*this)),
      historyModel (std::make_unique<HistoryModel> (*this)),
      streamModel (std::make_unique<StreamModel> (*this))
{
    sidebar.setModel (sidebarModel.get());
    sidebar.setRowHeight (26);
    sidebar.setColour (juce::ListBox::backgroundColourId, Palette::panel);

    for (auto* table : { &collectionTable, &historyTable, &streamTable })
    {
        table->setRowHeight (rowHeight);
        table->setColour (juce::ListBox::backgroundColourId, Palette::background);
        table->setMultipleSelectionEnabled (false);
        table->getHeader().setStretchToFitActive (true);
        addChildComponent (table);
    }

    collectionTable.setModel (collectionModel.get());
    collectionTable.setMultipleSelectionEnabled (true); // Ctrl / Shift + click
    historyTable.setModel (historyModel.get());
    streamTable.setModel (streamModel.get());

    using F = juce::TableHeaderComponent::ColumnPropertyFlags;
    const int sortable = F::visible | F::resizable | F::sortable;
    auto& header = collectionTable.getHeader();
    header.addColumn ({}, colPlayed, 26, 26, 26, F::visible);
    header.addColumn ("Folder", colFolder, 160, 60, 1000, sortable);
    header.addColumn ("Artist", colArtist, 220, 60, 2000, sortable);
    header.addColumn ("Title", colTitle, 320, 60, 3000, sortable);
    header.addColumn ("BPM", colBpm, 70, 50, 120, sortable);
    header.addColumn ("Key", colKey, 60, 50, 100, sortable);
    header.addColumn ("Time", colDuration, 64, 50, 110, sortable);
    header.addColumn ("Genre", colGenre, 140, 60, 400, sortable);
    header.setSortColumnId (colArtist, true);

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

    for (auto* c : std::initializer_list<juce::Component*> { &sidebar, &search, &compatibleButton, &status })
        addAndMakeVisible (c);

    for (auto* c : std::initializer_list<juce::Component*> { &exportTextButton, &exportCsvButton, &addFolderButton, &emptyMessage,
                                                             &moreButton, &genreBox, &streamNotice, &termsLink, &privacyLink,
                                                             &genreCredit })
        addChildComponent (c);

    for (auto* source : std::initializer_list<juce::ChangeBroadcaster*> { &library, &history, &focus, &settings, &localisation,
                                                                          &engine.getDeck (0), &engine.getDeck (1), &analysis })
        source->addChangeListener (this);

    streaming.onDownloadFailed = [this] (int deck, const juce::String& error)
    {
        loadError = TRANS ("Could not download the track for deck") + " " + juce::String (deck == 0 ? "A" : "B")
                      + " (" + error + ")";
        updateStatus();
    };

    streaming.onAccountsChanged = [this]
    {
        rebuildSidebar();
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

    retranslate();
    refreshSessions();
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

    for (auto* source : std::initializer_list<juce::ChangeBroadcaster*> { &library, &history, &focus, &settings, &localisation,
                                                                          &engine.getDeck (0), &engine.getDeck (1), &analysis })
        source->removeChangeListener (this);

    search.removeKeyListener (this);
    collectionTable.setModel (nullptr);
    historyTable.setModel (nullptr);
    streamTable.setModel (nullptr);
    sidebar.setModel (nullptr);
}

void LibraryPanel::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    paintCard (g, bounds);

    g.setColour (Palette::outline);
    g.fillRect ((float) sidebarWidth + 9.0f, 8.0f, 1.0f, bounds.getHeight() - 16.0f);
}

void LibraryPanel::resized()
{
    auto area = getLocalBounds().reduced (8);
    sidebar.setBounds (area.removeFromLeft (sidebarWidth));
    area.removeFromLeft (10);

    if (view == View::albumWall && albumWallPanel != nullptr)
    {
        for (auto* c : std::initializer_list<juce::Component*> { &collectionTable, &historyTable, &streamTable })
            c->setBounds (area);
        albumWallPanel->setBounds (area);
        return;
    }

    auto toolbar = area.removeFromTop (toolbarHeight);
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
        refilter();
        sidebar.repaint();
    }
    else if (source == &history)
    {
        refreshSessions();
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

        // A new load (from any place) replaces the last load's error message.
        if (loadError.isNotEmpty() && (engine.getDeck (0).isLoading() || engine.getDeck (1).isLoading()))
        {
            loadError.clear();
            updateStatus();
        }
    }
}

void LibraryPanel::updateGenreCredit()
{
    const auto row = collectionTable.getSelectedRow();
    const TrackInfo* track = nullptr;
    if (view == View::collection && juce::isPositiveAndBelow (row, (int) visible.size()))
        track = &library.getTracks()[(size_t) visible[(size_t) row]];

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
    for (auto* header : { &collectionTable.getHeader(), &streamTable.getHeader() })
    {
        header->setColumnName (colArtist, TRANS ("Artist"));
        header->setColumnName (colTitle, TRANS ("Title"));
        header->setColumnName (colKey, TRANS ("Key"));
        header->setColumnName (colDuration, TRANS ("Length"));
        header->setColumnName (colGenre, TRANS ("Genre"));
    }

    collectionTable.getHeader().setColumnName (colFolder, TRANS ("Folder"));
    streamTable.getHeader().setColumnName (colLicence, TRANS ("Licence"));

    auto& historyHeader = historyTable.getHeader();
    historyHeader.setColumnName (hTime, TRANS ("Time"));
    historyHeader.setColumnName (hDeck, TRANS ("Deck"));
    historyHeader.setColumnName (hArtist, TRANS ("Artist"));
    historyHeader.setColumnName (hTitle, TRANS ("Title"));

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

    sidebar.repaint();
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

void LibraryPanel::refilter()
{
    const auto& tracks = library.getTracks();
    const auto selectedFile = getSelectedFile();

    juce::StringArray words;
    if (view == View::collection)
        words.addTokens (search.getText().toLowerCase(), true);
    else
        words.addTokens (savedSearch[View::collection].toLowerCase(), true);
    words.removeEmptyStrings();

    const auto compatibleOnly = compatibleButton.getToggleState() && referenceKey.isValid();

    visible.clear();
    for (int i = 0; i < (int) tracks.size(); ++i)
    {
        const auto& t = tracks[(size_t) i];

        if (compatibleOnly && ! t.key.isCompatibleWith (referenceKey))
            continue;

        if (! words.isEmpty())
        {
            const auto haystack = (t.artist + " " + t.title + " " + t.genre + " " + t.file.getFileName() + " " + t.getFolderPathNames()).toLowerCase();
            bool all = true;

            for (const auto& w : words)
                all = all && haystack.contains (w);

            if (! all)
                continue;
        }

        visible.push_back (i);
    }

    const auto compare = [&] (int a, int b)
    {
        const auto& x = tracks[(size_t) a];
        const auto& y = tracks[(size_t) b];
        int result = 0;

        switch (sortColumn)
        {
            case colTitle:    result = x.getTitleOrFileName().compareNatural (y.getTitleOrFileName()); break;
            case colBpm:      result = compareNumbers (x.bpm, y.bpm); break;
            case colKey:      result = x.key.sortIndex() - y.key.sortIndex(); break;
            case colDuration: result = compareNumbers (x.duration, y.duration); break;
            case colGenre:    result = x.genre.compareNatural (y.genre); break;
            case colFolder:   result = x.getFolderName().compareNatural (y.getFolderName()); break;
            default:          result = x.artist.compareNatural (y.artist); break;
        }

        if (result == 0)
            result = x.getTitleOrFileName().compareNatural (y.getTitleOrFileName());

        return sortForwards ? result < 0 : result > 0;
    };

    std::stable_sort (visible.begin(), visible.end(), compare);

    collectionTable.updateContent();

    // Keep the same track selected if it is still visible.
    int newRow = -1;
    for (int r = 0; r < (int) visible.size() && newRow < 0; ++r)
        if (tracks[(size_t) visible[(size_t) r]].file == selectedFile)
            newRow = r;

    if (newRow >= 0)
        collectionTable.selectRow (newRow);
    else if (! visible.empty() && words.size() > 0)
        collectionTable.selectRow (0); // searching: select the first match
    else
        collectionTable.deselectAllRows();

    collectionTable.repaint();
    updateGenreCredit();
    updateStatus();
}

void LibraryPanel::updateStatus()
{
    const auto noFolders = library.getFolders().isEmpty();
    addFolderButton.setVisible (noFolders && showingCollection());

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

    emptyMessage.setText (TRANS ("No music folders yet. Add one here or in Preferences > Library."), juce::dontSendNotification);
    emptyMessage.setVisible (noFolders && showingCollection());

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
        status.setText (juce::String ((int) visible.size()) + " / " + juce::String ((int) library.getTracks().size())
                          + " " + TRANS ("tracks") + "  |  " + juce::String (analysis.getWriteFailures()) + " "
                          + TRANS ("files could not be tagged (read-only?)"),
                        juce::dontSendNotification);
    else
        status.setText (juce::String ((int) visible.size()) + " / " + juce::String ((int) library.getTracks().size())
                          + " " + TRANS ("tracks"),
                        juce::dontSendNotification);
}

void LibraryPanel::rebuildSidebar()
{
    using Kind = SidebarRow::Kind;
    sidebarRows.clear();
    sidebarRows.push_back ({ Kind::collection, {} });
    if (albumWallPanel != nullptr)
        sidebarRows.push_back ({ Kind::albumWall, {} });

    if (! streaming.getProviders().empty())
    {
        sidebarRows.push_back ({ Kind::heading, "Streaming" });

        for (const auto& provider : streaming.getProviders())
        {
            if (provider->needsAccount())
                sidebarRows.push_back ({ Kind::account, {}, provider.get() });

            sidebarRows.push_back ({ Kind::trending, {}, provider.get() });
            sidebarRows.push_back ({ Kind::search, {}, provider.get() });

            if (provider->getAccount().offlineLimit > 0)
                sidebarRows.push_back ({ Kind::offline, {}, provider.get() });
        }
    }

    sidebarRows.push_back ({ Kind::heading, "History" });

    for (const auto& s : sessions)
        sidebarRows.push_back ({ Kind::session, {}, nullptr, s.id });

    sidebar.updateContent();
    sidebar.repaint();
}

void LibraryPanel::refreshSessions()
{
    sessions = history.getSessions();
    rebuildSidebar();
}

/** Shows the components of the current view and lays them out. */
void LibraryPanel::updateView()
{
    const auto wall = view == View::albumWall;
    if (albumWallPanel != nullptr)
        albumWallPanel->setVisible (wall);
    for (auto* c : std::initializer_list<juce::Component*> { &search, &status })
        c->setVisible (! wall);

    collectionTable.setVisible (view == View::collection);
    historyTable.setVisible (view == View::session);
    streamTable.setVisible (showingStream());

    search.setEnabled (view != View::session);
    compatibleButton.setVisible (view != View::session && ! wall);
    exportTextButton.setVisible (view == View::session);
    exportCsvButton.setVisible (view == View::session);
    genreBox.setVisible (view == View::streamTrending);
    moreButton.setVisible (view == View::streamSearch && streamHasMore);
    moreButton.setEnabled (! streamBusy);

    for (auto* c : std::initializer_list<juce::Component*> { &streamNotice, &termsLink, &privacyLink })
        c->setVisible (showingStream());
    updateGenreCredit();

    sidebar.repaint();
    retranslate();
    resized();
}

void LibraryPanel::showCollection()
{
    savedSearch[view] = search.getText();
    view = View::collection;
    search.setText (savedSearch[view], false);
    stopTimer();
    updateView();
    refilter();
}

void LibraryPanel::showSession (juce::int64 session)
{
    savedSearch[view] = search.getText();
    view = View::session;
    selectedSession = session;
    plays = history.getPlays (session);
    historyTable.updateContent();
    historyTable.repaint();
    stopTimer();
    updateView();
}

void LibraryPanel::setAlbumWallPanel (juce::Component* panel)
{
    albumWallPanel = panel;
    if (panel != nullptr)
        addChildComponent (panel);
    rebuildSidebar();
    updateView();
}

void LibraryPanel::showAlbumWall()
{
    if (albumWallPanel == nullptr)
        return;

    savedSearch[view] = search.getText();
    view = View::albumWall;
    stopTimer();
    updateView();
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
        case View::collection:     break;
    }

    return collectionTable;
}

juce::File LibraryPanel::getSelectedFile() const
{
    if (view == View::collection)
    {
        const auto row = collectionTable.getSelectedRow();
        return juce::isPositiveAndBelow (row, (int) visible.size())
                 ? library.getTracks()[(size_t) visible[(size_t) row]].file
                 : juce::File();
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
    const auto rows = collectionTable.getSelectedRows();

    for (int i = 0; i < rows.size(); ++i)
        if (juce::isPositiveAndBelow (rows[i], (int) visible.size()))
            files.add (library.getTracks()[(size_t) visible[(size_t) rows[i]]].file);

    return files;
}

void LibraryPanel::showTrackMenu (int row)
{
    // Right-clicking outside the selection selects just that track.
    if (! collectionTable.isRowSelected (row))
        collectionTable.selectRow (row);

    const auto selected = getSelectedFiles();

    juce::Array<juce::File> missing;
    for (const auto& t : library.getTracks())
        if (t.bpm <= 0.0 || ! t.key.isValid() || t.genre.isEmpty() || t.firstBeat < 0.0)
            missing.add (t.file);

    enum { analyseSelected = 1, analyseMissing, analyseFolder, cancel, loadA, loadB, removeSelected };

    juce::PopupMenu menu;
    menu.addItem (analyseSelected, selected.size() == 1 ? TRANS ("Analyse BPM/Key/Genre")
                                                         : TRANS ("Analyse BPM/Key/Genre") + " (" + juce::String (selected.size())
                                                             + " " + TRANS ("tracks") + ")",
                  ! selected.isEmpty());
    menu.addItem (analyseMissing, TRANS ("Analyse all tracks without BPM/Key/Genre/Grid") + " (" + juce::String (missing.size()) + ")",
                  ! missing.isEmpty());
    menu.addItem (analyseFolder, TRANS ("Analyse a folder and its subfolders..."));

    if (analysis.isBusy())
        menu.addItem (cancel, TRANS ("Cancel analysis"));

    menu.addSeparator();
    menu.addItem (loadA, TRANS ("Load on deck A"), selected.size() == 1);
    menu.addItem (loadB, TRANS ("Load on deck B"), selected.size() == 1);

    menu.addSeparator();
    menu.addItem (removeSelected, selected.size() == 1 ? TRANS ("Remove from Collection")
                                                        : TRANS ("Remove from Collection") + " (" + juce::String (selected.size())
                                                            + " " + TRANS ("tracks") + ")",
                  ! selected.isEmpty());

    juce::Component::SafePointer<LibraryPanel> safeThis (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition(),
                        [safeThis, selected, missing] (int result)
    {
        if (safeThis == nullptr)
            return;

        switch (result)
        {
            case analyseSelected: safeThis->analysis.add (selected, AnalysisQueue::Mode::replace); break;
            case analyseMissing:  safeThis->analysis.add (missing); break;
            case analyseFolder:   safeThis->chooseFolderToAnalyse(); break;
            case cancel:          safeThis->analysis.cancelAll(); break;
            case loadA:           safeThis->loadSelected (0); break;
            case loadB:           safeThis->loadSelected (1); break;
            case removeSelected:  safeThis->removeSelectedTracks(); return; // the dialog gives focus back
            default:              break;
        }

        if (safeThis->onReturnFocus != nullptr)
            safeThis->onReturnFocus();
    });
}

//== Streaming ===================================================================
void LibraryPanel::showStream (StreamingProvider& provider, View newView)
{
    savedSearch[view] = search.getText();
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
        case View::collection:     refilter(); break;
        case View::streamTrending:
        case View::streamOffline:  refilterStream(); break;
        case View::streamSearch:   startTimer (searchDelayMs); break;
        case View::session:
        case View::albumWall:      break;
    }
}

bool LibraryPanel::selectAllTracks()
{
    if (! showingCollection() || visible.empty())
        return false;

    collectionTable.selectRangeOfRows (0, (int) visible.size() - 1, true);
    return true;
}

bool LibraryPanel::removeSelectedTracks()
{
    if (! showingCollection())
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
