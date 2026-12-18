#include "ui/DeckPanel.h"

#include "ui/BatiLookAndFeel.h"
#include "ui/LibraryPanel.h"

namespace bati
{

namespace
{
    constexpr int padding    = 10;
    constexpr int faderWidth = 50;
    constexpr int badgeSize  = 26;

    /** Row heights of the two layouts. */
    struct Sizes
    {
        int header, info, buttons, row, transport, minOverview;
    };

    constexpr Sizes compactSizes  { 28, 22, 30, 32, 44, 40 };
    constexpr Sizes expandedSizes { 30, 24, 32, 32, 52, 60 };
    constexpr int tabHeight = 22, phaseHeight = 6, rowGap = 4;

    juce::String formatTime (double seconds)
    {
        seconds = juce::jmax (0.0, seconds);
        const auto minutes = (int) (seconds / 60.0);
        const auto rest = seconds - minutes * 60.0;
        return juce::String (minutes) + ":" + juce::String (rest, 1).paddedLeft ('0', 4);
    }

    juce::String formatTempo (double fraction)
    {
        return (fraction >= 0.0 ? "+" : "") + juce::String (fraction * 100.0, 2) + "%";
    }

    juce::File lastDirectory;
}

DeckPanel::DeckPanel (AudioEngine& e, int deckIndex, Localisation& l, Settings& s, DeckFocus& f, StreamingService& st)
    : engine (e),
      deck (e.getDeck (deckIndex)),
      index (deckIndex),
      localisation (l),
      settings (s),
      focus (f),
      streaming (st),
      accent (deckIndex == 0 ? Palette::deckA : Palette::deckB),
      overview (e.getDeck (deckIndex), deckIndex == 0 ? Palette::deckA : Palette::deckB),
      cueButton (TransportButton::Kind::cue, Palette::cue),
      playButton (TransportButton::Kind::playPause, Palette::accent)
{
    rowsFolded = settings.getDeckRowsFolded (index);

    trackTitle.setFont (juce::FontOptions (19.0f, juce::Font::bold));
    trackTitle.setMinimumHorizontalScale (0.6f);
    trackTitle.setInterceptsMouseClicks (false, false);

    artistLabel.setFont (juce::FontOptions (14.5f));
    artistLabel.setColour (juce::Label::textColourId, Palette::textDim);
    artistLabel.setMinimumHorizontalScale (0.7f);
    artistLabel.setInterceptsMouseClicks (false, false);

    bpmLabel.setFont (juce::FontOptions (16.0f, juce::Font::bold));
    bpmLabel.setJustificationType (juce::Justification::centredRight);
    bpmLabel.setInterceptsMouseClicks (false, false);

    // Click on the time to switch between remaining and elapsed (both decks).
    timeLabel.setFont (juce::FontOptions (23.0f, juce::Font::bold));
    timeLabel.setJustificationType (juce::Justification::centredRight);
    timeLabel.setMouseCursor (juce::MouseCursor::PointingHandCursor);

    tempoLabel.setFont (juce::FontOptions (12.5f, juce::Font::bold));
    tempoLabel.setJustificationType (juce::Justification::centred);
    tempoLabel.setMinimumHorizontalScale (0.6f);
    tempoLabel.setColour (juce::Label::textColourId, Palette::text);
    tempoLabel.setInterceptsMouseClicks (false, false);

    loadButton.setIcon (Icons::load());
    loadButton.onClick = [this] { chooseFile(); };

    syncButton.onClick    = [this] { engine.setSync (index, ! deck.isSynced()); };
    masterButton.onClick  = [this] { engine.setMasterDeck (index); };
    keyLockButton.setIcon (Icons::lock());
    keyLockButton.onClick = [this] { deck.setKeyLock (! deck.isKeyLocked()); };
    keyDownButton.onClick = [this] { deck.setKeyShift (deck.getKeyShift() - 1); };
    keyUpButton.onClick   = [this] { deck.setKeyShift (deck.getKeyShift() + 1); };
    keyDownButton.setButtonText (juce::String::fromUTF8 ("\xe2\x88\x92")); // minus sign
    keyUpButton.setButtonText ("+");
    keyChip.onClick = [this] { engine.keySync (index); };

    syncButton.setColour (juce::TextButton::buttonOnColourId, accent);
    masterButton.setColour (juce::TextButton::buttonOnColourId, accent);
    keyLockButton.setColour (juce::TextButton::buttonOnColourId, Palette::accent);

    foldButton.onClick = [this]
    {
        rowsFolded = ! rowsFolded;
        settings.setDeckRowsFolded (index, rowsFolded);
        resized();

        if (auto* parent = getParentComponent())
            parent->resized(); // the deck's preferred height changed
    };

    // Tabs (compact mode).
    tabCues.onClick = [this] { selectTab (Tab::cues); };
    tabLoop.onClick = [this] { selectTab (Tab::loop); };
    tabFx.onClick   = [this] { selectTab (Tab::fx); };
    tabGrid.setIcon (Icons::grid());
    tabGrid.onClick = [this] { deck.setGridEditing (! deck.isGridEditing()); resized(); };

    for (auto* t : std::initializer_list<juce::Button*> { &tabCues, &tabLoop, &tabFx, &tabGrid })
    {
        t->setColour (juce::TextButton::buttonColourId, Palette::panel);
        t->setColour (juce::TextButton::buttonOnColourId, accent);
        t->setColour (juce::TextButton::textColourOffId, Palette::textDim);
        addChildComponent (t);
    }

    for (int i = 0; i < Deck::numHotcues; ++i)
    {
        auto& b = hotcueButtons[(size_t) i];
        b.setButtonText (juce::String (i + 1));
        b.setColour (juce::TextButton::buttonOnColourId, Palette::hotcue (i));
        b.onClick = [this, i] { deck.triggerHotcue (i, engine.isQuantizeOn()); };
        b.onRightClick = [this, i] { deck.deleteHotcue (i); };
        addChildComponent (b);
    }

    loopInButton.setButtonText ("IN");
    loopOutButton.setButtonText ("OUT");
    loopHalveButton.setButtonText (juce::String::fromUTF8 ("\xc3\xb7") + "2");  // divided by 2
    loopDoubleButton.setButtonText (juce::String::fromUTF8 ("\xc3\x97") + "2"); // times 2
    loopSizeButton.setIcon (Icons::loop());
    jumpBackButton.setIcon (Icons::jumpBack());
    jumpForwardButton.setIcon (Icons::jumpForward());
    gridButton.setIcon (Icons::grid());
    gridButton.setButtonText ("GRID");
    loopSizeButton.setColour (juce::TextButton::buttonOnColourId, Palette::accent);
    gridButton.setColour (juce::TextButton::buttonOnColourId, accent);

    loopInButton.onClick      = [this] { deck.setLoopIn (engine.isQuantizeOn()); };
    loopOutButton.onClick     = [this] { deck.setLoopOut (engine.isQuantizeOn()); };
    loopHalveButton.onClick   = [this] { deck.halveLoop(); };
    loopDoubleButton.onClick  = [this] { deck.doubleLoop(); };
    loopSizeButton.onClick    = [this] { deck.toggleAutoLoop (engine.isQuantizeOn()); };
    jumpBackButton.onClick    = [this] { deck.beatJump (-1); };
    jumpForwardButton.onClick = [this] { deck.beatJump (1); };
    gridButton.onClick        = [this] { deck.setGridEditing (! deck.isGridEditing()); resized(); };
    beatHereButton.onClick    = [this] { deck.setBeatHere(); };
    beatHereButton.setColour (juce::TextButton::buttonColourId, accent.darker (0.5f));
    barHereButton.onClick     = [this] { deck.setBarHere(); };
    barHereButton.setColour (juce::TextButton::buttonColourId, accent.darker (0.5f));

    gridLabel.setFont (juce::FontOptions (13.0f));
    gridLabel.setColour (juce::Label::textColourId, Palette::textDim);
    gridLabel.setMinimumHorizontalScale (0.7f);

    for (auto* c : std::initializer_list<juce::Component*> { &loopInButton, &loopOutButton, &loopHalveButton, &loopSizeButton,
                                                             &loopDoubleButton, &jumpBackButton, &jumpForwardButton, &gridButton,
                                                             &beatHereButton, &barHereButton, &gridLabel })
        addChildComponent (c);

    // FX unit
    {
        auto& fx = engine.getFx (index);
        fxButton.setButtonText ("FX");
        fxButton.setClickingTogglesState (true);
        fxButton.setColour (juce::TextButton::buttonOnColourId, accent);

        setupFader (fxWet, juce::Slider::LinearBar, 0.0, 1.0, 0.5);
        fxWet.textFromValueFunction = [] (double v) { return "D/W " + juce::String (juce::roundToInt (v * 100.0)) + "%"; };
        setupFader (fxAmount, juce::Slider::LinearBar, 0.0, 1.0, 0.5);
        fxAmount.textFromValueFunction = [&fx] (double v) { return DeckFx::describeAmount (fx.type.load(), (float) v); };

        for (auto* slider : { &fxWet, &fxAmount })
        {
            slider->setTextBoxStyle (juce::Slider::TextBoxLeft, true, 0, 0);
            slider->setColour (juce::Slider::trackColourId, accent.withAlpha (0.45f));
        }

        fxType.onChange = [this, &fx]
        {
            if (const auto id = fxType.getSelectedId(); id > 0)
                fx.type = id - 1;
            fxAmount.updateText();
        };

        fxSync.bind (fxButton, fx.on);
        fxSync.bind (fxWet, fx.dryWet);
        fxSync.bind (fxAmount, fx.amount);

        for (auto* c : std::initializer_list<juce::Component*> { &fxButton, &fxType, &fxWet, &fxAmount })
            addChildComponent (c);
    }

    // MIDI learn targets
    {
        const auto d = index;
        setMidiTarget (playButton, "deck.play", d);
        setMidiTarget (cueButton, "deck.cue", d);
        setMidiTarget (syncButton, "deck.sync", d);
        setMidiTarget (masterButton, "deck.master", d);
        setMidiTarget (keyLockButton, "deck.keyLock", d);
        setMidiTarget (keyDownButton, "deck.keyDown", d);
        setMidiTarget (keyUpButton, "deck.keyUp", d);
        setMidiTarget (keyChip, "deck.keySync", d);
        setMidiTarget (rangeButton, "deck.tempoRange", d);
        setMidiTarget (tempoFader, "deck.tempo", d);
        for (int i = 0; i < Deck::numHotcues; ++i)
            setMidiTarget (hotcueButtons[(size_t) i], "deck.hotcue" + juce::String (i + 1), d);
        setMidiTarget (loopInButton, "deck.loopIn", d);
        setMidiTarget (loopOutButton, "deck.loopOut", d);
        setMidiTarget (loopHalveButton, "deck.loopHalve", d);
        setMidiTarget (loopSizeButton, "deck.loop", d);
        setMidiTarget (loopDoubleButton, "deck.loopDouble", d);
        setMidiTarget (jumpBackButton, "deck.jumpBack", d);
        setMidiTarget (jumpForwardButton, "deck.jumpForward", d);
        setMidiTarget (beatHereButton, "deck.beatHere", d);
        setMidiTarget (barHereButton, "deck.barHere", d);
        setMidiTarget (fxButton, "deck.fx", d);
        setMidiTarget (fxType, "deck.fxNext", d);
        setMidiTarget (fxWet, "fx.wet", d);
        setMidiTarget (fxAmount, "fx.amount", d);
    }

    keyShiftLabel.setFont (juce::FontOptions (12.5f, juce::Font::bold));
    keyShiftLabel.setJustificationType (juce::Justification::centred);
    keyShiftLabel.setInterceptsMouseClicks (false, false);
    rangeButton.onClick = [this] { deck.cycleTempoRange(); };

    // Tempo fader: top = slower, like a turntable or CDJ.
    tempoFader.setSliderStyle (juce::Slider::LinearVertical);
    tempoFader.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    tempoFader.setScrollWheelEnabled (false);
    tempoFader.setDoubleClickReturnValue (true, 0.0);
    tempoFader.setRange (-Deck::tempoRanges[0], Deck::tempoRanges[0]);
    tempoFader.setValue (0.0, juce::dontSendNotification);
    tempoFader.setColour (juce::Slider::thumbColourId, accent);
    tempoFader.onValueChange = [this] { deck.setTempo (-tempoFader.getValue()); };

    playButton.onPress  = [this] { deck.togglePlay(); };
    cueButton.onPress   = [this] { deck.cuePressed(); };
    cueButton.onRelease = [this] { deck.cueReleased(); };

    for (auto* c : std::initializer_list<juce::Component*> { &trackTitle, &artistLabel, &bpmLabel, &keyChip, &timeLabel,
                                                             &tempoLabel, &loadButton, &rangeButton, &overview, &tempoFader,
                                                             &cueButton, &playButton, &syncButton, &masterButton,
                                                             &keyLockButton, &keyDownButton, &keyUpButton, &keyShiftLabel,
                                                             &phaseMeter, &foldButton })
        addAndMakeVisible (c);

    // Any click inside the deck (including its controls) gives it the keyboard focus.
    addMouseListener (this, true);

    deck.addChangeListener (this);
    localisation.addChangeListener (this);
    focus.addChangeListener (this);
    settings.addChangeListener (this);
    retranslate();
    startTimerHz (20);
}

DeckPanel::~DeckPanel()
{
    deck.removeChangeListener (this);
    localisation.removeChangeListener (this);
    focus.removeChangeListener (this);
    settings.removeChangeListener (this);
}

void DeckPanel::setCompact (bool shouldBeCompact)
{
    if (compact != shouldBeCompact)
    {
        compact = shouldBeCompact;
        resized();
        repaint();
    }
}

void DeckPanel::selectTab (Tab newTab)
{
    tab = newTab;

    // Leaving the GRID tab ends grid editing.
    if (deck.isGridEditing())
        deck.setGridEditing (false);

    resized();
}

void DeckPanel::setMicro (bool shouldBeMicro)
{
    if (micro != shouldBeMicro)
    {
        micro = shouldBeMicro;
        resized();
        repaint();
    }
}

int DeckPanel::getMicroHeight()
{
    return 2 * padding + compactSizes.header + 2 + compactSizes.info + 6 + compactSizes.buttons + 4;
}

void DeckPanel::layoutMicro()
{
    const auto& s = compactSizes;
    auto area = getLocalBounds().reduced (padding);

    auto header = area.removeFromTop (s.header);
    header.removeFromLeft (badgeSize + 8);
    timeLabel.setBounds (header.removeFromRight (112));
    trackTitle.setBounds (header);

    area.removeFromTop (2);
    auto info = area.removeFromTop (s.info);
    info.removeFromLeft (badgeSize + 8);
    keyUpButton.setBounds (info.removeFromRight (24));
    info.removeFromRight (2);
    keyChip.setBounds (info.removeFromRight (50));
    info.removeFromRight (2);
    keyDownButton.setBounds (info.removeFromRight (24));
    keyShiftLabel.setBounds (info.removeFromRight (28));
    bpmLabel.setBounds (info.removeFromRight (104));
    artistLabel.setBounds (info);

    // CUE, PLAY, Sync, Master, Key Lock, Load, then the whole-track waveform.
    area.removeFromTop (6);
    auto row = area.removeFromTop (s.buttons);
    const std::pair<juce::Component*, int> buttons[] { { &cueButton, 64 }, { &playButton, 64 }, { &syncButton, 62 },
                                                       { &masterButton, 76 }, { &keyLockButton, 64 }, { &loadButton, 84 } };
    for (const auto& [button, width] : buttons)
    {
        button->setBounds (row.removeFromLeft (width));
        row.removeFromLeft (6);
    }

    overview.setBounds (row);
}

int DeckPanel::getPreferredHeight() const
{
    const auto& s = compact ? compactSizes : expandedSizes;
    auto height = 2 * padding + s.header + 2 + s.info + 6 + s.buttons + 6 + phaseHeight + 4 + s.minOverview + 6 + s.transport;

    if (! rowsFolded)
        height += 6 + (compact ? tabHeight + rowGap + s.row : 3 * s.row + 2 * rowGap);

    return height;
}

void DeckPanel::mouseDown (const juce::MouseEvent& e)
{
    focus.set (index);

    if (e.eventComponent == &timeLabel)
        settings.setShowRemainingTime (! settings.getShowRemainingTime());

    // Right-click on the track name: show where the track comes from.
    if (e.mods.isPopupMenu() && trackTitle.getBounds().contains (e.getEventRelativeTo (this).getPosition()))
        showTrackLocation();
}

void DeckPanel::showTrackLocation()
{
    const auto track = deck.getTrack();

    if (track == nullptr || deck.isLoading())
        return;

    const auto& info = track->info;
    const auto location = info.isStreamed() ? info.sourceUrl : info.file.getFullPathName();

    if (location.isEmpty())
        return;

    enum { copyLocation = 1, showInFolder };

    juce::PopupMenu menu;
    menu.addSectionHeader (location);
    menu.addItem (copyLocation, info.isStreamed() ? TRANS ("Copy link") : TRANS ("Copy path"));

    if (! info.isStreamed())
        menu.addItem (showInFolder, TRANS ("Show in folder"), info.file.exists());

    const auto file = info.file;
    menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition(), [location, file] (int result)
    {
        if (result == copyLocation)
            juce::SystemClipboard::copyTextToClipboard (location);
        else if (result == showInFolder)
            file.revealToUser();
    });
}

void DeckPanel::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    paintCard (g, bounds, accent, hasFocus() || dragHover);

    if (dragHover)
    {
        g.setColour (accent.withAlpha (0.08f));
        g.fillRoundedRectangle (bounds.reduced (1.0f), Metrics::cardRadius);
    }

    // Deck letter on a badge in the deck's colour, next to the title.
    auto inner = getLocalBounds().reduced (padding);
    if (! micro)
        (index == 0 ? inner.removeFromLeft (faderWidth + 10) : inner.removeFromRight (faderWidth + 10));
    const auto badge = juce::Rectangle<int> (inner.getX(), inner.getY() + 1, badgeSize, badgeSize).toFloat();

    g.setColour (accent);
    g.fillRoundedRectangle (badge, 6.0f);
    g.setColour (Palette::background);
    g.setFont (juce::FontOptions (18.0f, juce::Font::bold));
    g.drawText (index == 0 ? "A" : "B", badge, juce::Justification::centred);
}

//== Layout =======================================================================
void DeckPanel::layoutCueRow (juce::Rectangle<int> row)
{
    const auto gap = 4;
    const auto width = (row.getWidth() + gap) / Deck::numHotcues;

    for (auto& b : hotcueButtons)
    {
        b.setBounds (row.removeFromLeft (width).withTrimmedRight (gap));
        b.setVisible (true);
    }
}

void DeckPanel::layoutLoopRow (juce::Rectangle<int> row, bool withGridButton)
{
    // Relative widths; nullptr = a gap between groups.
    struct Item { juce::Component* component; float units; };
    std::vector<Item> items { { &loopInButton, 1.1f }, { &loopOutButton, 1.25f }, { nullptr, 0.3f },
                              { &loopHalveButton, 1.05f }, { &loopSizeButton, 1.7f }, { &loopDoubleButton, 1.05f }, { nullptr, 0.3f },
                              { &jumpBackButton, 1.1f }, { &jumpForwardButton, 1.1f } };
    if (withGridButton)
    {
        items.push_back ({ nullptr, 0.3f });
        items.push_back ({ &gridButton, 1.9f });
    }

    float total = 0.0f;
    for (const auto& item : items)
        total += item.units;

    const auto unit = juce::jmin (62.0f, (float) row.getWidth() / total);
    auto x = (float) row.getX();

    for (const auto& item : items)
    {
        const auto width = item.units * unit;

        if (item.component != nullptr)
        {
            item.component->setBounds (juce::Rectangle<float> (x, (float) row.getY(), width, (float) row.getHeight())
                                           .toNearestInt().reduced (2, 0));
            item.component->setVisible (true);
        }

        x += width;
    }

    // GRID sits at the outer end of the row.
    if (withGridButton)
        gridButton.setBounds (gridButton.getBounds().withX (row.getRight() - gridButton.getWidth()));
}

void DeckPanel::layoutFxRow (juce::Rectangle<int> row)
{
    fxButton.setBounds (row.removeFromLeft (50));
    row.removeFromLeft (6);
    fxType.setBounds (row.removeFromLeft (juce::jlimit (96, 150, row.getWidth() / 3)));
    row.removeFromLeft (6);
    fxWet.setBounds (row.removeFromLeft ((row.getWidth() - 6) / 2));
    row.removeFromLeft (6);
    fxAmount.setBounds (row);

    for (auto* c : std::initializer_list<juce::Component*> { &fxButton, &fxType, &fxWet, &fxAmount })
        c->setVisible (true);
}

void DeckPanel::layoutGridRow (juce::Rectangle<int> row)
{
    beatHereButton.setBounds (row.removeFromLeft (juce::jmin (130, row.getWidth() / 4)));
    row.removeFromLeft (6);
    barHereButton.setBounds (row.removeFromLeft (juce::jmin (130, row.getWidth() / 3)));
    row.removeFromLeft (8);
    gridLabel.setBounds (row);
    beatHereButton.setVisible (true);
    barHereButton.setVisible (true);
    gridLabel.setVisible (true);
}

void DeckPanel::resized()
{
    for (auto* c : std::initializer_list<juce::Component*> { &tempoFader, &tempoLabel, &rangeButton, &phaseMeter, &foldButton })
        c->setVisible (! micro);

    if (micro)
    {
        for (auto* c : std::initializer_list<juce::Component*> { &tabCues, &tabLoop, &tabFx, &tabGrid, &loopInButton, &loopOutButton,
                                                                 &loopHalveButton, &loopSizeButton, &loopDoubleButton, &jumpBackButton,
                                                                 &jumpForwardButton, &gridButton, &beatHereButton, &barHereButton, &gridLabel,
                                                                 &fxButton, &fxType, &fxWet, &fxAmount })
            c->setVisible (false);

        for (auto& b : hotcueButtons)
            b.setVisible (false);

        layoutMicro();
        timerCallback();
        return;
    }

    const auto& s = compact ? compactSizes : expandedSizes;
    auto area = getLocalBounds().reduced (padding);

    // Tempo fader on the outer edge: left for deck A, right for deck B.
    auto faderColumn = index == 0 ? area.removeFromLeft (faderWidth) : area.removeFromRight (faderWidth);
    (index == 0 ? area.removeFromLeft (10) : area.removeFromRight (10));

    tempoLabel.setBounds (faderColumn.removeFromTop (18));
    rangeButton.setBounds (faderColumn.removeFromBottom (24));
    tempoFader.setBounds (faderColumn.reduced (0, 4));

    // Title and time.
    auto header = area.removeFromTop (s.header);
    header.removeFromLeft (badgeSize + 8);
    timeLabel.setBounds (header.removeFromRight (112));
    trackTitle.setBounds (header);

    // Artist, BPM and key.
    area.removeFromTop (2);
    auto info = area.removeFromTop (s.info);
    info.removeFromLeft (badgeSize + 8);
    keyUpButton.setBounds (info.removeFromRight (24));
    info.removeFromRight (2);
    keyChip.setBounds (info.removeFromRight (50));
    info.removeFromRight (2);
    keyDownButton.setBounds (info.removeFromRight (24));
    keyShiftLabel.setBounds (info.removeFromRight (28));
    bpmLabel.setBounds (info.removeFromRight (104));
    artistLabel.setBounds (info);

    // Load, Sync, Master, Key Lock; the fold button at the end.
    area.removeFromTop (6);
    auto buttonRow = area.removeFromTop (s.buttons);
    foldButton.setBounds (buttonRow.removeFromRight (34));
    {
        const int widths[] { 92, 68, 84, 76 };
        const auto scale = juce::jmin (1.0f, (float) (buttonRow.getWidth() - 12) / (92.0f + 68.0f + 84.0f + 76.0f + 18.0f));
        juce::Component* buttons[] { &loadButton, &syncButton, &masterButton, &keyLockButton };

        for (size_t i = 0; i < std::size (widths); ++i)
        {
            buttons[i]->setBounds (buttonRow.removeFromLeft (juce::roundToInt ((float) widths[i] * scale)));
            buttonRow.removeFromLeft (6);
        }
    }

    // From the bottom: transport, then the rows.
    const auto half = (area.getWidth() - 8) / 2;
    auto transport = area.removeFromBottom (s.transport);
    cueButton.setBounds (transport.removeFromLeft (half));
    playButton.setBounds (transport.removeFromRight (half));
    area.removeFromBottom (6);

    for (auto* c : std::initializer_list<juce::Component*> { &tabCues, &tabLoop, &tabFx, &tabGrid, &loopInButton, &loopOutButton,
                                                             &loopHalveButton, &loopSizeButton, &loopDoubleButton, &jumpBackButton,
                                                             &jumpForwardButton, &gridButton, &beatHereButton, &barHereButton, &gridLabel,
                                                             &fxButton, &fxType, &fxWet, &fxAmount })
        c->setVisible (false);

    for (auto& b : hotcueButtons)
        b.setVisible (false);

    const auto editingGrid = deck.isGridEditing();

    if (! rowsFolded)
    {
        if (compact)
        {
            // One row, chosen with the tabs above it.
            auto row = area.removeFromBottom (s.row);
            area.removeFromBottom (rowGap);
            auto tabs = area.removeFromBottom (tabHeight);
            area.removeFromBottom (6);

            if (editingGrid)             layoutGridRow (row);
            else if (tab == Tab::cues)   layoutCueRow (row);
            else if (tab == Tab::loop)   layoutLoopRow (row, false);
            else                         layoutFxRow (row);

            const auto tabWidth = juce::jmin (84, (tabs.getWidth() - 12) / 4);
            for (auto* t : std::initializer_list<juce::Component*> { &tabCues, &tabLoop, &tabFx, &tabGrid })
            {
                t->setBounds (tabs.removeFromLeft (tabWidth));
                tabs.removeFromLeft (4);
                t->setVisible (true);
            }
        }
        else
        {
            // All three rows; in GRID mode the grid tools take the hotcue row.
            layoutFxRow (area.removeFromBottom (s.row));
            area.removeFromBottom (rowGap);
            layoutLoopRow (area.removeFromBottom (s.row), true);
            area.removeFromBottom (rowGap);

            if (editingGrid)
                layoutGridRow (area.removeFromBottom (s.row));
            else
                layoutCueRow (area.removeFromBottom (s.row));

            area.removeFromBottom (6);
        }
    }

    // What is left: phase meter and the whole-track waveform.
    area.removeFromTop (6);
    phaseMeter.setBounds (area.removeFromTop (phaseHeight));
    area.removeFromTop (4);
    overview.setBounds (area);

    timerCallback();
}

void DeckPanel::changeListenerCallback (juce::ChangeBroadcaster* source)
{
    if (source == &localisation)
        retranslate();
    else if (source == &focus)
        repaint();
    else if (source == &settings)
        keyChip.repaint();
    else
        refreshTrackInfo();
}

void DeckPanel::retranslate()
{
    loadButton.setButtonText (TRANS ("Load"));
    syncButton.setButtonText ("SYNC");
    masterButton.setButtonText ("MASTER");
    keyLockButton.setButtonText ("KEY");
    tabCues.setButtonText ("CUES");
    tabLoop.setButtonText ("LOOP");
    tabFx.setButtonText ("FX");
    tabGrid.setButtonText ("GRID");

    syncButton.setTooltip (TRANS ("Sync on/off") + " (S)");
    masterButton.setTooltip (TRANS ("Make master") + " (T)");
    keyLockButton.setTooltip (TRANS ("Key Lock: tempo changes do not change the pitch") + " (K)");
    keyDownButton.setTooltip (TRANS ("Key down one semitone") + " ([)");
    keyUpButton.setTooltip (TRANS ("Key up one semitone") + " (])");
    keyChip.setTooltip (TRANS ("Click: Key Sync (match the other deck's key)") + " (')");
    phaseMeter.setTooltip (TRANS ("Phase: how far the beats are from the master (green = aligned)"));

    tabCues.setTooltip (TRANS ("Show the hotcues"));
    tabLoop.setTooltip (TRANS ("Show loop and beatjump"));
    tabFx.setTooltip (TRANS ("Show the effect"));
    tabGrid.setTooltip (TRANS ("Beat grid editing"));

    for (auto& b : hotcueButtons)
        b.setTooltip (TRANS ("Click: set or jump. Right-click: delete"));
    loopInButton.setTooltip (TRANS ("Loop in") + " (I)");
    loopOutButton.setTooltip (TRANS ("Loop out") + " (O)");
    loopHalveButton.setTooltip (TRANS ("Halve loop size") + " (,)");
    loopDoubleButton.setTooltip (TRANS ("Double loop size") + " (.)");
    loopSizeButton.setTooltip (TRANS ("Loop size (click: loop on/off)") + " (L)");
    jumpBackButton.setTooltip (TRANS ("Beatjump back") + juce::String::fromUTF8 (" (\xe2\x86\x90)"));
    jumpForwardButton.setTooltip (TRANS ("Beatjump forward") + juce::String::fromUTF8 (" (\xe2\x86\x92)"));
    gridButton.setTooltip (TRANS ("Beat grid editing"));

    {
        const auto selected = engine.getFx (index).type.load();
        fxType.clear (juce::dontSendNotification);
        for (int t = 0; t < DeckFx::numTypes; ++t)
            fxType.addItem (DeckFx::getTypeName (t), t + 1);
        fxType.setSelectedId (selected + 1, juce::dontSendNotification);
    }
    fxButton.setTooltip (TRANS ("FX on/off") + " (F)");
    fxType.setTooltip (TRANS ("Next effect") + " (G)");
    fxWet.setTooltip (TRANS ("FX Dry/Wet (double-click resets)") + " (A / D)");
    fxAmount.setTooltip (TRANS ("FX parameter (double-click resets)") + " (Y / U)");
    fxAmount.updateText();
    beatHereButton.setButtonText (TRANS ("Beat here"));
    beatHereButton.setTooltip (TRANS ("Make the current position a beat of the grid"));
    barHereButton.setButtonText (TRANS ("Bar here"));
    barHereButton.setTooltip (TRANS ("Make the current position beat 1 of a bar"));
    gridLabel.setText (TRANS ("Beat here moves the beats; Bar here marks beat 1 of a bar"), juce::dontSendNotification);
    loadButton.setTooltip (TRANS ("Load a track (or drag a file onto the deck)"));
    timeLabel.setTooltip (TRANS ("Click to switch between remaining and elapsed time"));
    rangeButton.setTooltip (TRANS ("Tempo range"));
    tempoFader.setTooltip (TRANS ("Tempo (double-click resets)"));
    overview.setEmptyText (TRANS ("Drag a track here, or pick one in the library and press Enter"));
    refreshTrackInfo();
}

void DeckPanel::refreshTrackInfo()
{
    const auto track = deck.getTrack();

    if (deck.isLoading() && deck.getDownloadProgress() >= 0.0f)
        trackTitle.setText (TRANS ("Downloading...") + " " + juce::String (juce::roundToInt (deck.getDownloadProgress() * 100.0f)) + "%",
                            juce::dontSendNotification);
    else if (deck.isLoading())
        trackTitle.setText (TRANS ("Loading..."), juce::dontSendNotification);
    else if (track != nullptr)
        trackTitle.setText (track->info.getTitleOrFileName(), juce::dontSendNotification);
    else
        trackTitle.setText (TRANS ("No track loaded"), juce::dontSendNotification);

    artistLabel.setText (track != nullptr ? track->info.artist : juce::String(), juce::dontSendNotification);

    trackTitle.setColour (juce::Label::textColourId, deck.hasTrack() ? Palette::text : Palette::textDim);
    timerCallback();
}

void DeckPanel::timerCallback()
{
    playButton.setLit (deck.isPlaying());
    cueButton.setLit (cueButton.isDown());

    const auto position = deck.getPositionSeconds();
    const auto length   = deck.getLengthSeconds();
    const auto remaining = settings.getShowRemainingTime();

    timeLabel.setText (! deck.hasTrack() ? juce::String ("-:--.-")
                       : remaining       ? "-" + formatTime (length - position)
                                         : formatTime (position),
                       juce::dontSendNotification);

    // Last 30 seconds: remaining time turns red as a warning.
    timeLabel.setColour (juce::Label::textColourId,
                         deck.hasTrack() && length - position < 30.0 && deck.isPlaying() ? Palette::record
                         : deck.hasTrack()                                               ? Palette::text
                                                                                         : Palette::textDim);

    const auto range = deck.getTempoRange();
    if (! juce::approximatelyEqual (tempoFader.getMaximum(), range))
        tempoFader.setRange (-range, range);

    if (! tempoFader.isMouseButtonDown())
        tempoFader.setValue (-deck.getTempo(), juce::dontSendNotification);

    tempoLabel.setText (formatTempo (deck.getTempo()), juce::dontSendNotification);

    syncButton.setToggleState (deck.isSynced(), juce::dontSendNotification);
    phaseMeter.setDifference (deck.getPhaseDifference());

    const auto cues = deck.getHotcues();
    for (int i = 0; i < Deck::numHotcues; ++i)
        hotcueButtons[(size_t) i].setToggleState (cues[(size_t) i] >= 0.0, juce::dontSendNotification);

    const auto beats = deck.getLoopBeats();
    loopSizeButton.setButtonText (beats >= 1.0 ? juce::String (juce::roundToInt (beats))
                                               : "1/" + juce::String (juce::roundToInt (1.0 / beats)));
    loopSizeButton.setToggleState (deck.isLooping(), juce::dontSendNotification);

    const auto editingGrid = deck.isGridEditing();
    gridButton.setToggleState (editingGrid, juce::dontSendNotification);
    tabGrid.setToggleState (editingGrid, juce::dontSendNotification);
    tabCues.setToggleState (! editingGrid && tab == Tab::cues, juce::dontSendNotification);
    tabLoop.setToggleState (! editingGrid && tab == Tab::loop, juce::dontSendNotification);
    tabFx.setToggleState (! editingGrid && tab == Tab::fx, juce::dontSendNotification);

    // Grid editing was switched somewhere else (keyboard): show the right row.
    if (beatHereButton.isVisible() != (editingGrid && ! rowsFolded))
    {
        juce::Component::SafePointer<DeckPanel> safe (this);
        juce::MessageManager::callAsync ([safe] { if (safe != nullptr) safe->resized(); });
    }

    if (const auto type = engine.getFx (index).type.load(); fxType.getSelectedId() != type + 1)
    {
        fxType.setSelectedId (type + 1, juce::dontSendNotification);
        fxAmount.updateText();
    }

    masterButton.setToggleState (engine.getMasterDeck() == index, juce::dontSendNotification);
    keyLockButton.setToggleState (deck.isKeyLocked(), juce::dontSendNotification);

    // The key heard now (moved by Key Shift and, without Key Lock, by the tempo).
    keyChip.setKey (deck.getEffectiveKey());
    const auto shift = deck.getKeyShift();
    keyShiftLabel.setText (shift == 0 ? juce::String() : (shift > 0 ? "+" : "") + juce::String (shift), juce::dontSendNotification);
    keyShiftLabel.setColour (juce::Label::textColourId, accent);

    // Effective BPM: the track's BPM changed by the tempo fader.
    const auto track = deck.getTrack();
    const auto bpm = track != nullptr ? track->info.bpm : 0.0;
    bpmLabel.setText (bpm > 0.0 ? juce::String (bpm * (1.0 + deck.getTempo()), 2) + " BPM" : juce::String ("--- BPM"),
                      juce::dontSendNotification);
    bpmLabel.setColour (juce::Label::textColourId, bpm > 0.0 ? Palette::text : Palette::textDim);
    rangeButton.setButtonText (juce::String::fromUTF8 ("\xc2\xb1") + juce::String (juce::roundToInt (range * 100.0)) + "%");

    foldButton.setIcon (rowsFolded ? Icons::chevronDown() : Icons::chevronUp());
    foldButton.setTooltip (rowsFolded ? TRANS ("Show hotcues, loop and FX") : TRANS ("Hide hotcues, loop and FX"));
}

void DeckPanel::chooseFile()
{
    chooser = std::make_unique<juce::FileChooser> (TRANS ("Choose a track"), lastDirectory,
                                                   AudioEngine::getSupportedWildcard());

    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this] (const juce::FileChooser& fc)
    {
        const auto file = fc.getResult();

        if (file.existsAsFile())
        {
            lastDirectory = file.getParentDirectory();
            engine.loadTrack (index, file);
        }
    });
}

//== Drag & drop =================================================================
bool DeckPanel::isInterestedInDragSource (const SourceDetails& details)
{
    const auto description = details.description.toString();
    return description.startsWith (LibraryPanel::dragPrefix) || description.startsWith (StreamingService::dragPrefix);
}

void DeckPanel::itemDragEnter (const SourceDetails&)
{
    dragHover = engine.canLoadOnto (index); // no drop highlight on a playing deck
    repaint();
}

void DeckPanel::itemDragExit (const SourceDetails&)
{
    dragHover = false;
    repaint();
}

void DeckPanel::itemDropped (const SourceDetails& details)
{
    dragHover = false;
    repaint();
    focus.set (index);
    const auto description = details.description.toString();

    if (description.startsWith (StreamingService::dragPrefix))
    {
        if (const auto* track = streaming.findTrack (description.fromFirstOccurrenceOf (StreamingService::dragPrefix, false, false)))
            streaming.loadOnDeck (index, *track);
        return;
    }

    engine.loadTrack (index, juce::File (description.fromFirstOccurrenceOf (LibraryPanel::dragPrefix, false, false)));
}

bool DeckPanel::isInterestedInFileDrag (const juce::StringArray& files)
{
    return files.size() == 1 && engine.canLoad (juce::File (files[0]));
}

void DeckPanel::fileDragEnter (const juce::StringArray&, int, int)
{
    dragHover = engine.canLoadOnto (index);
    repaint();
}

void DeckPanel::fileDragExit (const juce::StringArray&)
{
    dragHover = false;
    repaint();
}

void DeckPanel::filesDropped (const juce::StringArray& files, int, int)
{
    dragHover = false;
    repaint();
    focus.set (index);
    engine.loadTrack (index, juce::File (files[0]));
}

} // namespace bati
