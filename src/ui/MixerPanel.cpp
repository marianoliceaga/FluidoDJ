#include "ui/MixerPanel.h"

#include "ui/BatiLookAndFeel.h"

namespace bati
{

namespace
{
    constexpr int padding      = 8;
    constexpr int labelWidth   = 44;
    constexpr int killWidth    = 32;
    constexpr int faderWidth   = 34;
    constexpr int meterWidth   = 9;
    constexpr int centreWidth  = 76;
    constexpr int cueHeight    = 28;
    constexpr int bottomHeight = 34;

    juce::String formatDb (double db)
    {
        if (db <= ChannelStrip::eqMinDb + 0.01)
            return "-26 dB";
        return (db > 0 ? "+" : "") + juce::String (db, 1) + " dB";
    }

    juce::String formatFilter (double value)
    {
        if (std::abs (value) < 0.01)
            return TRANS ("Off");
        return (value < 0 ? "LP " : "HP ") + juce::String (juce::roundToInt (std::abs (value) * 100.0)) + " %";
    }
}

MixerPanel::MixerPanel (AudioEngine& e, Localisation& l, AlbumWallController& a)
    : engine (e),
      localisation (l),
      albumWall (a)
{
    channels[0] = std::make_unique<Channel> ([&e] { return e.takePeak (AudioEngine::meterDeckA); });
    channels[1] = std::make_unique<Channel> ([&e] { return e.takePeak (AudioEngine::meterDeckB); });

    setupChannel (*channels[0], engine.getChannel (0), Palette::deckA, AudioEngine::fxDeckA);
    setupChannel (*channels[1], engine.getChannel (1), Palette::deckB, AudioEngine::fxDeckB);

    for (int u = 0; u < AudioEngine::numFxUnits; ++u)
        setupFxUnit (u);

    auto& masterParams = engine.getMaster();

    // MIDI learn targets
    for (int d = 0; d < AudioEngine::numDecks; ++d)
    {
        auto& c = *channels[(size_t) d];
        using R = Channel::Row;
        setMidiTarget (c.rows[R::gain].knob, "mixer.gain", d);
        setMidiTarget (c.rows[R::high].knob, "mixer.high", d);
        setMidiTarget (c.rows[R::mid].knob, "mixer.mid", d);
        setMidiTarget (c.rows[R::low].knob, "mixer.low", d);
        setMidiTarget (c.rows[R::filter].knob, "mixer.filter", d);
        setMidiTarget (*c.rows[R::high].kill, "deck.killHigh", d);
        setMidiTarget (*c.rows[R::mid].kill, "deck.killMid", d);
        setMidiTarget (*c.rows[R::low].kill, "deck.killLow", d);
        setMidiTarget (c.volume, "mixer.volume", d);
        setMidiTarget (c.cue, "deck.headphoneCue", d);
    }
    setMidiTarget (masterVolume.knob, "master.volume");
    setMidiTarget (cueMix.knob, "master.cueMix");
    setMidiTarget (phonesVolume.knob, "master.phones");
    setMidiTarget (crossfader, "master.crossfader");

    for (auto* m : { &masterVolume, &cueMix, &phonesVolume })
    {
        m->label.setJustificationType (juce::Justification::centred);
        m->label.setFont (juce::FontOptions (12.5f));
        m->label.setColour (juce::Label::textColourId, Palette::textDim);
        addAndMakeVisible (m->label);
        addAndMakeVisible (m->knob);
    }

    const auto percent = [] (double v) { return juce::String (juce::roundToInt (v * 100.0)) + " %"; };
    setupKnob (masterVolume.knob, 0.0, 1.0, 0.8, percent);
    setupKnob (cueMix.knob, 0.0, 1.0, 0.0, percent);
    setupKnob (phonesVolume.knob, 0.0, 1.0, 0.8, percent);
    sync.bind (masterVolume.knob, masterParams.masterVolume);
    sync.bind (cueMix.knob, masterParams.cueMix);
    sync.bind (phonesVolume.knob, masterParams.phonesVolume);

    setupFader (crossfader, juce::Slider::LinearHorizontal, -1.0, 1.0, 0.0);
    crossfader.textFromValueFunction = [] (double v) { return juce::String (v, 2); };
    sync.bind (crossfader, masterParams.crossfader);
    addAndMakeVisible (crossfader);

    setupAlbumWall();

    localisation.addChangeListener (this);
    albumWall.addChangeListener (this);
    retranslate();
}

MixerPanel::~MixerPanel()
{
    stopTimer();
    albumWall.onChange = nullptr;
    albumWall.removeChangeListener (this);
    localisation.removeChangeListener (this);
}

void MixerPanel::setupAlbumWall()
{
    albumWallChannel = std::make_unique<Channel> ([this] { return engine.takePeak (AudioEngine::meterAlbumWall); });
    setupChannel (*albumWallChannel, engine.getAlbumWallStrip(), Palette::albumWall, AudioEngine::fxAlbumWall);

    albumWallPlay.setColour (juce::TextButton::buttonOnColourId, Palette::albumWall.darker (0.3f));
    albumWallPlay.onClick = [this] { albumWall.playPause(); showAlbumWallState (albumWall.getState()); };
    albumWallSkip.onClick = [this] { albumWall.skip(); };
    albumWallDrop.onClick = [this] { showDropMenu(); };
    for (auto* b : { &albumWallPlay, &albumWallSkip, &albumWallDrop })
        addAndMakeVisible (b);

    for (auto* b : { &albumWallTakeOver, &albumWallBack })
    {
        b->setColour (juce::TextButton::buttonColourId, Palette::albumWall.darker (0.6f));
        addAndMakeVisible (b);
    }
    albumWallTakeOver.onClick = [this] { albumWall.takeOver(); updateHandoverButtons(); };
    albumWallBack.onClick = [this] { albumWall.backToAlbumWall(); updateHandoverButtons(); };
    setMidiTarget (albumWallTakeOver, "global.albumWallTakeOver");
    setMidiTarget (albumWallBack, "global.albumWallBack");
    startTimerHz (4);

    albumWallNow.setFont (juce::FontOptions (12.0f));
    albumWallNow.setColour (juce::Label::textColourId, Palette::textDim);
    albumWallNow.setJustificationType (juce::Justification::centred);
    albumWallNow.setMinimumHorizontalScale (0.8f);
    addAndMakeVisible (albumWallNow);

    albumWallNormalize.setClickingTogglesState (true);
    albumWallNormalize.setColour (juce::TextButton::buttonOnColourId, Palette::albumWall.darker (0.3f));
    albumWallNormalize.setToggleState (albumWall.isNormalizing(), juce::dontSendNotification);
    albumWallNormalize.onClick = [this] { albumWall.setNormalize (albumWallNormalize.getToggleState()); };
    addAndMakeVisible (albumWallNormalize);

    albumWallAssign.addItem (juce::String (juce::CharPointer_UTF8 ("\xe2\x80\x94")), 1); // em dash: straight to the master
    albumWallAssign.addItem ("A", 2);
    albumWallAssign.addItem ("B", 3);
    albumWallAssign.setSelectedId ((int) engine.getAlbumWallAssign() + 1, juce::dontSendNotification);
    albumWallAssign.onChange = [this]
    {
        engine.setAlbumWallAssign ((AudioEngine::Assign) (albumWallAssign.getSelectedId() - 1));
    };
    addAndMakeVisible (albumWallAssign);

    albumWall.onChange = [this] (const autodj::PlayerState& state) { showAlbumWallState (state); };
}

void MixerPanel::showDropMenu()
{
    const auto can = albumWall.getState().canDrop;
    juce::PopupMenu menu;
    menu.addItem (1, TRANS ("Drop into the next track"), can.next);
    menu.addItem (2, TRANS ("Drop this track again"), can.here);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (albumWallDrop),
                        [safe = juce::Component::SafePointer<MixerPanel> (this)] (int result)
                        {
                            if (safe != nullptr && result > 0)
                                safe->albumWall.drop (result == 1 ? autodj::DropMode::next : autodj::DropMode::here);
                        });
}

void MixerPanel::showAlbumWallState (const autodj::PlayerState& state)
{
    const auto playing = albumWall.isPlaying();
    albumWallPlay.setButtonText (playing ? TRANS ("Pause") : TRANS ("Play"));
    albumWallPlay.setToggleState (playing, juce::dontSendNotification);
    albumWallPlay.setEnabled (! albumWall.isSearching() && ! albumWall.isHandingOver());
    albumWallSkip.setEnabled (albumWall.isRunning());
    albumWallDrop.setEnabled (state.canDrop.next || state.canDrop.here);
    updateHandoverButtons();

    if (state.notice.isNotEmpty())
    {
        albumWallNotice = state.notice;
        albumWallNoticeAt = juce::Time::getMillisecondCounter();
    }

    juce::String text;
    if (albumWallNotice.isNotEmpty() && juce::Time::getMillisecondCounter() - albumWallNoticeAt < 6000)
    {
        text = albumWallNotice;
    }
    else if (albumWall.isSearching())
    {
        text = TRANS ("Looking for tracks...");
    }
    else if (albumWall.isTakenOver())
    {
        text = TRANS ("You're mixing by hand");
    }
    else if (const auto* track = albumWall.getCurrentTrack())
    {
        text = track->title;
        if (state.transition)
            text << "  " << autodj::transitionName (*state.transition);
    }

    albumWallNow.setText (text, juce::dontSendNotification);
    albumWallNow.setTooltip (text);
}

void MixerPanel::updateHandoverButtons()
{
    albumWallTakeOver.setEnabled (albumWall.canTakeOver());
    albumWallBack.setEnabled (albumWall.canGoBack());
    albumWallPlay.setEnabled (! albumWall.isSearching() && ! albumWall.isHandingOver());
}

void MixerPanel::timerCallback()
{
    updateHandoverButtons();
    refreshFxUnits();
}

void MixerPanel::setupFxUnit (int unit)
{
    auto& ui = fxUnits[(size_t) unit];
    auto& params = engine.getFxUnit (unit);
    const auto colour = Palette::accent;

    ui.on.setClickingTogglesState (true);
    ui.on.setColour (juce::TextButton::buttonOnColourId, colour.darker (0.2f));
    sync.bind (ui.on, params.on);

    setupFader (ui.wet, juce::Slider::LinearBar, 0.0, 1.0, 0.5);
    ui.wet.textFromValueFunction = [&params] (double v)
    {
        if (! DeckFx::usesDryWet (params.type.load()))
            return juce::String ("D/W -");
        return "D/W " + juce::String (juce::roundToInt (v * 100.0)) + "%";
    };
    setupFader (ui.amount, juce::Slider::LinearBar, 0.0, 1.0, 0.5);
    ui.amount.textFromValueFunction = [&params] (double v) { return DeckFx::describeAmount (params.type.load(), (float) v); };

    for (auto* slider : { &ui.wet, &ui.amount })
    {
        slider->setTextBoxStyle (juce::Slider::TextBoxLeft, true, 0, 0);
        slider->setColour (juce::Slider::trackColourId, colour.withAlpha (0.45f));
    }

    sync.bind (ui.wet, params.dryWet);
    sync.bind (ui.amount, params.amount);

    ui.type.onChange = [this, unit, &ui]
    {
        if (const auto id = ui.type.getSelectedId(); id > 0)
            engine.setFxType (unit, id - 1);
        ui.wet.updateText();
        ui.amount.updateText();
    };

    ui.tempo.setFont (juce::FontOptions (12.0f, juce::Font::bold));
    ui.tempo.setJustificationType (juce::Justification::centred);

    // The old per-deck FX targets now mean FX 1 (deck A, left side) and FX 2 (deck B, right side).
    setMidiTarget (ui.on, "deck.fx", unit);
    setMidiTarget (ui.type, "deck.fxNext", unit);
    setMidiTarget (ui.wet, "fx.wet", unit);
    setMidiTarget (ui.amount, "fx.amount", unit);

    for (auto* c : std::initializer_list<juce::Component*> { &ui.on, &ui.type, &ui.wet, &ui.amount, &ui.tempo })
        addAndMakeVisible (c);
}

void MixerPanel::refreshFxUnits()
{
    for (int u = 0; u < AudioEngine::numFxUnits; ++u)
    {
        auto& ui = fxUnits[(size_t) u];

        if (const auto type = engine.getFxUnit (u).type.load(); ui.type.getSelectedId() != type + 1)
        {
            ui.type.setSelectedId (type + 1, juce::dontSendNotification);
            ui.wet.updateText();
            ui.amount.updateText();
        }

        const auto channel = engine.getFxTempoChannel (u);
        const auto text = channel == AudioEngine::fxDeckA ? juce::String ("A")
                        : channel == AudioEngine::fxDeckB ? juce::String ("B")
                        : channel == AudioEngine::fxAlbumWall ? juce::String ("AW")
                        : juce::String();
        const auto colour = channel == AudioEngine::fxDeckA ? Palette::deckA
                          : channel == AudioEngine::fxDeckB ? Palette::deckB
                          : Palette::albumWall;
        if (ui.tempo.getText() != text)
        {
            ui.tempo.setText (text, juce::dontSendNotification);
            ui.tempo.setColour (juce::Label::textColourId, colour);
        }
    }

    // Assignments can change from the keyboard, MIDI or Take Over.
    int c = 0;
    for (auto* channel : { channels[0].get(), channels[1].get(), albumWallChannel.get() })
    {
        for (int u = 0; u < AudioEngine::numFxUnits; ++u)
            channel->fxAssign[(size_t) u].setToggleState (engine.isFxAssigned (c, u), juce::dontSendNotification);
        ++c;
    }
}

void MixerPanel::layoutFxUnit (FxUnit& ui, juce::Rectangle<int> row)
{
    ui.on.setBounds (row.removeFromLeft (54));
    row.removeFromLeft (4);
    ui.tempo.setBounds (row.removeFromRight (26));
    row.removeFromRight (2);
    ui.type.setBounds (row.removeFromLeft (juce::jlimit (90, 120, row.getWidth() / 3)));
    row.removeFromLeft (4);
    ui.wet.setBounds (row.removeFromLeft ((row.getWidth() - 4) / 2));
    row.removeFromLeft (4);
    ui.amount.setBounds (row);
}

void MixerPanel::setupChannel (Channel& channel, ChannelStrip::Params& params, juce::Colour accent, int fxChannel)
{
    using R = Channel::Row;

    setupKnob (channel.rows[R::gain].knob, ChannelStrip::gainMinDb, ChannelStrip::gainMaxDb, 0.0, formatDb);
    sync.bind (channel.rows[R::gain].knob, params.gainDb);

    std::atomic<float>* eqValues[] { &params.highDb, &params.midDb, &params.lowDb };
    std::atomic<bool>*  eqKills[]  { &params.killHigh, &params.killMid, &params.killLow };

    for (int band = 0; band < 3; ++band)
    {
        auto& row = channel.rows[(size_t) (R::high + band)];
        setupKnob (row.knob, ChannelStrip::eqMinDb, ChannelStrip::eqMaxDb, 0.0, formatDb);
        sync.bind (row.knob, *eqValues[band]);

        row.kill = std::make_unique<juce::TextButton> ("K");
        row.kill->setColour (juce::TextButton::buttonOnColourId, Palette::record);
        sync.bind (*row.kill, *eqKills[band]);
        addAndMakeVisible (*row.kill);
    }

    setupKnob (channel.rows[R::filter].knob, -1.0, 1.0, 0.0, formatFilter);
    sync.bind (channel.rows[R::filter].knob, params.filter);

    for (auto& row : channel.rows)
    {
        row.label.setFont (juce::FontOptions (12.5f));
        row.label.setColour (juce::Label::textColourId, Palette::textDim);
        row.label.setJustificationType (juce::Justification::centredRight);
        row.knob.setColour (juce::Slider::rotarySliderFillColourId, accent);
        addAndMakeVisible (row.label);
        addAndMakeVisible (row.knob);
    }

    for (int u = 0; u < AudioEngine::numFxUnits; ++u)
    {
        auto& b = channel.fxAssign[(size_t) u];
        b.setButtonText (juce::String (u + 1));
        b.setClickingTogglesState (true);
        b.setColour (juce::TextButton::buttonOnColourId, Palette::accent.darker (0.2f));
        b.setToggleState (engine.isFxAssigned (fxChannel, u), juce::dontSendNotification);
        b.onClick = [this, &b, fxChannel, u] { engine.setFxAssigned (fxChannel, u, b.getToggleState()); };
        addAndMakeVisible (b);
    }

    channel.cue.setIcon (Icons::headphones());
    channel.cue.setColour (juce::TextButton::buttonOnColourId, accent);
    sync.bind (channel.cue, params.cue);
    addAndMakeVisible (channel.cue);

    setupFader (channel.volume, juce::Slider::LinearVertical, 0.0, 1.0, 1.0);
    channel.volume.setColour (juce::Slider::trackColourId, accent);
    channel.volume.setColour (juce::Slider::thumbColourId, accent);
    sync.bind (channel.volume, params.volume);
    addAndMakeVisible (channel.volume);

    addAndMakeVisible (channel.meter);
}

void MixerPanel::changeListenerCallback (juce::ChangeBroadcaster* source)
{
    if (source == &albumWall)
    {
        if (const auto error = albumWall.getLastError(); error.isNotEmpty() && error != albumWallShownError)
        {
            albumWallNotice = error;
            albumWallNoticeAt = juce::Time::getMillisecondCounter();
        }

        albumWallShownError = albumWall.getLastError();
        showAlbumWallState (albumWall.getState());
        return;
    }

    retranslate();
}

void MixerPanel::retranslate()
{
    using R = Channel::Row;

    for (auto* channel : { channels[0].get(), channels[1].get(), albumWallChannel.get() })
    {
        channel->rows[R::gain].label.setText (TRANS ("Gain"), juce::dontSendNotification);
        channel->rows[R::high].label.setText (TRANS ("High"), juce::dontSendNotification);
        channel->rows[R::mid].label.setText (TRANS ("Mid"), juce::dontSendNotification);
        channel->rows[R::low].label.setText (TRANS ("Low"), juce::dontSendNotification);
        channel->rows[R::filter].label.setText (TRANS ("Filter"), juce::dontSendNotification);
        channel->cue.setButtonText ("CUE");
        channel->cue.setTooltip (TRANS ("Headphone cue") + " (H)");
        channel->volume.setTooltip (TRANS ("Channel volume"));

        for (auto& row : channel->rows)
            if (row.kill != nullptr)
                row.kill->setTooltip (TRANS ("Kill"));

        for (int u = 0; u < AudioEngine::numFxUnits; ++u)
            channel->fxAssign[(size_t) u].setTooltip (TRANS ("Send this channel through FX %d").replace ("%d", juce::String (u + 1)));
    }

    for (int u = 0; u < AudioEngine::numFxUnits; ++u)
    {
        auto& ui = fxUnits[(size_t) u];
        const auto selected = engine.getFxUnit (u).type.load();
        ui.type.clear (juce::dontSendNotification);
        for (int t = 0; t < DeckFx::numTypes; ++t)
            ui.type.addItem (DeckFx::getTypeName (t), t + 1);
        ui.type.setSelectedId (selected + 1, juce::dontSendNotification);

        const auto keys = u == 0 ? juce::String (" (F)") : juce::String();
        ui.on.setButtonText ("FX " + juce::String (u + 1));
        ui.on.setTooltip (TRANS ("FX %d on/off").replace ("%d", juce::String (u + 1)));
        ui.type.setTooltip (TRANS ("Effect of FX %d").replace ("%d", juce::String (u + 1)));
        ui.wet.setTooltip (TRANS ("FX Dry/Wet (double-click resets)"));
        ui.amount.setTooltip (TRANS ("FX parameter (double-click resets)"));
        ui.tempo.setTooltip (TRANS ("Whose tempo FX %d follows: the sync master, or else the louder channel in it that plays").replace ("%d", juce::String (u + 1)));
        ui.amount.updateText();
    }

    masterVolume.label.setText (TRANS ("Master"), juce::dontSendNotification);
    cueMix.label.setText (TRANS ("Cue mix"), juce::dontSendNotification);
    phonesVolume.label.setText (TRANS ("Phones"), juce::dontSendNotification);
    crossfader.setTooltip (TRANS ("Crossfader") + " (Z / X, V)");

    albumWallSkip.setButtonText (TRANS ("Skip"));
    albumWallDrop.setButtonText (TRANS ("Drop"));
    albumWallPlay.setTooltip (TRANS ("Plays AlbumWall's session; with none yet, makes one from the AlbumWall tab's values"));
    albumWallSkip.setTooltip (TRANS ("Mixes into the next track now"));
    albumWallTakeOver.setButtonText (TRANS ("Take Over"));
    albumWallBack.setButtonText (TRANS ("Back to AlbumWall"));
    albumWallTakeOver.setTooltip (TRANS ("Moves the track playing to a free deck, at the same point and without a cut; AlbumWall stops and keeps its plan"));
    albumWallBack.setTooltip (TRANS ("AlbumWall takes the track playing on the deck, picks one that suits it and mixes into it at its end"));
    albumWallDrop.setTooltip (TRANS ("A drop on the next beat: build-up, a beat of silence, then the next track or this one again"));
    albumWallNormalize.setButtonText (TRANS ("Normalize"));
    albumWallNormalize.setTooltip (TRANS ("Levels every track to the same loudness and keeps the peaks under -3 dB"));
    albumWallAssign.setTooltip (TRANS ("Crossfader side of the AlbumWall channel (none: straight to the master)"));
    showAlbumWallState (albumWall.getState());
    repaint();
}

int MixerPanel::getPreferredHeight (bool compact)
{
    const auto rowHeight = compact ? 38 : 46;
    return 2 * padding + fxRowHeight + 8 + Channel::numRows * rowHeight + 4 + cueHeight + 6 + bottomHeight;
}

int MixerPanel::getMinimumHeight()
{
    return 2 * padding + fxRowHeight + 8 + Channel::numRows * 32 + 4 + cueHeight + 6 + bottomHeight;
}

void MixerPanel::paint (juce::Graphics& g)
{
    paintCard (g, getLocalBounds().toFloat());

    // Deck letters at the ends of the crossfader.
    const auto row = crossfader.getBounds().toFloat();
    g.setFont (juce::FontOptions (15.0f, juce::Font::bold));
    g.setColour (Palette::deckA);
    g.drawText ("A", row.withX (row.getX() - 24.0f).withWidth (20.0f), juce::Justification::centred);
    g.setColour (Palette::deckB);
    g.drawText ("B", row.withX (row.getRight() + 4.0f).withWidth (20.0f), juce::Justification::centred);

    // AlbumWall's column: a separator and its colour on top.
    const auto stripsTop = (float) (padding + fxRowHeight + 8);
    const auto albumWallX = (float) (getWidth() - padding - albumWallWidth);
    g.setColour (Palette::outline.withAlpha (0.7f));
    g.fillRect ((float) padding, stripsTop - 5.0f, (float) (getWidth() - 2 * padding), 1.0f); // under the FX units
    g.fillRect ((float) getWidth() * 0.5f, (float) padding + 4.0f, 1.0f, (float) fxRowHeight - 8.0f); // between them
    g.fillRect (albumWallX - 6.0f, stripsTop + 4.0f, 1.0f, (float) getHeight() - stripsTop - (float) padding - 8.0f);
    g.setColour (Palette::albumWall);
    g.fillRect (albumWallX, stripsTop, (float) albumWallWidth, 2.0f);

    // Thin separators around the master column.
    const auto centreX = (float) (getWidth() - albumWallWidth - 12) * 0.5f;
    const auto top = stripsTop + 4.0f, bottom = (float) crossfader.getY() - 8.0f;
    g.setColour (Palette::outline.withAlpha (0.7f));
    g.fillRect (centreX - (float) centreWidth * 0.5f - 1.0f, top, 1.0f, bottom - top);
    g.fillRect (centreX + (float) centreWidth * 0.5f, top, 1.0f, bottom - top);
}

void MixerPanel::layoutChannel (Channel& channel, juce::Rectangle<int> area, bool faderOnRight)
{
    auto faderArea = faderOnRight ? area.removeFromRight (faderWidth + meterWidth + 4)
                                  : area.removeFromLeft (faderWidth + meterWidth + 4);

    if (faderOnRight)
    {
        channel.meter.setBounds (faderArea.removeFromRight (meterWidth).reduced (0, 10));
        channel.volume.setBounds (faderArea.removeFromLeft (faderWidth));
    }
    else
    {
        channel.meter.setBounds (faderArea.removeFromLeft (meterWidth).reduced (0, 10));
        channel.volume.setBounds (faderArea.removeFromRight (faderWidth));
    }

    (faderOnRight ? area.removeFromRight (4) : area.removeFromLeft (4));

    {
        auto row = area.removeFromBottom (cueHeight).reduced (2, 0);
        const auto assignWidth = juce::jmin (26, row.getWidth() / 5);
        for (auto& b : channel.fxAssign)
        {
            b.setBounds (row.removeFromLeft (assignWidth));
            row.removeFromLeft (3);
        }
        row.removeFromLeft (2);
        channel.cue.setBounds (row);
    }
    area.removeFromBottom (4);

    const auto rowHeight = juce::jmin (56, area.getHeight() / Channel::numRows);
    const auto knobSize = juce::jmin (rowHeight - 2, 50);

    for (auto& row : channel.rows)
    {
        auto r = area.removeFromTop (rowHeight);
        row.label.setBounds (r.removeFromLeft (labelWidth));

        auto killArea = r.removeFromRight (killWidth);
        if (row.kill != nullptr)
            row.kill->setBounds (killArea.withSizeKeepingCentre (killWidth - 4, juce::jmin (26, rowHeight - 10)));

        row.knob.setBounds (r.withSizeKeepingCentre (juce::jmin (r.getWidth(), knobSize), knobSize));
    }
}

void MixerPanel::layoutAlbumWall (juce::Rectangle<int> area, juce::Rectangle<int> bottom)
{
    area.removeFromTop (4);
    {
        auto buttons = area.removeFromTop (26).reduced (2, 0);
        const auto w = (buttons.getWidth() - 8) / 3;
        albumWallPlay.setBounds (buttons.removeFromLeft (w));
        buttons.removeFromLeft (4);
        albumWallSkip.setBounds (buttons.removeFromLeft (w));
        buttons.removeFromLeft (4);
        albumWallDrop.setBounds (buttons);
    }
    area.removeFromTop (3);
    {
        auto buttons = area.removeFromTop (handoverRowHeight).reduced (2, 0);
        const auto w = (buttons.getWidth() - 4) / 2;
        albumWallTakeOver.setBounds (buttons.removeFromLeft (w));
        buttons.removeFromLeft (4);
        albumWallBack.setBounds (buttons);
    }
    albumWallNow.setBounds (area.removeFromTop (18));
    area.removeFromTop (2);
    layoutChannel (*albumWallChannel, area, true);

    auto row = bottom.withSizeKeepingCentre (bottom.getWidth(), juce::jmin (28, bottom.getHeight()));
    albumWallAssign.setBounds (row.removeFromLeft (54));
    row.removeFromLeft (6);
    albumWallNormalize.setBounds (row);
}

void MixerPanel::resized()
{
    auto area = getLocalBounds().reduced (padding);

    {
        auto row = area.removeFromTop (fxRowHeight);
        const auto half = (row.getWidth() - 16) / 2;
        layoutFxUnit (fxUnits[0], row.removeFromLeft (half));
        layoutFxUnit (fxUnits[1], row.removeFromRight (half));
        area.removeFromTop (8);
    }

    auto albumWallArea = area.removeFromRight (albumWallWidth);
    area.removeFromRight (12);
    auto albumWallBottom = albumWallArea.removeFromBottom (bottomHeight);
    albumWallArea.removeFromBottom (6);
    layoutAlbumWall (albumWallArea, albumWallBottom);

    auto bottom = area.removeFromBottom (bottomHeight);
    crossfader.setBounds (bottom.withSizeKeepingCentre (juce::jmin (bottom.getWidth() - 60, 260), juce::jmin (30, bottom.getHeight())));
    area.removeFromBottom (6);

    auto centre = area.withSizeKeepingCentre (centreWidth, area.getHeight());
    const auto sideWidth = (area.getWidth() - centreWidth) / 2 - 6;
    layoutChannel (*channels[0], area.removeFromLeft (sideWidth), true);
    layoutChannel (*channels[1], area.removeFromRight (sideWidth), false);

    // Master, cue mix and phones spread over the centre column.
    const auto slot = juce::jmin (76, centre.getHeight() / 3);
    const auto knobSize = juce::jlimit (30, 50, slot - 18);
    auto stack = centre.withSizeKeepingCentre (centre.getWidth(), slot * 3);

    for (auto* m : { &masterVolume, &cueMix, &phonesVolume })
    {
        auto cell = stack.removeFromTop (slot);
        m->label.setBounds (cell.removeFromTop (16));
        m->knob.setBounds (cell.withSizeKeepingCentre (knobSize, knobSize).withY (cell.getY()));
    }
}

} // namespace bati
