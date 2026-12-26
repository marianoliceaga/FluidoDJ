#include "ui/MainComponent.h"

#include "BinaryData.h"
#include "ui/AboutWindow.h"
#include "ui/BatiLookAndFeel.h"
#include "ui/LicenceWindow.h"
#include "ui/PreferencesWindow.h"

namespace bati
{

namespace
{
    constexpr int topBarHeight = 40;
    constexpr int gap          = 6;

    /** Windows lower than this (logical pixels) use the compact layout. */
    constexpr int compactBelowHeight = 800;
    constexpr int minLibraryHeight   = 130;

    /** Keeps the keyboard focus on the main component: buttons, sliders and combo
        boxes must not take it, or Space/Tab would act on them instead of the decks. */
    void preventFocusStealing (juce::Component& parent)
    {
        for (auto* child : parent.getChildren())
        {
            // The library search box is the only control that needs typing.
            if (dynamic_cast<juce::TextEditor*> (child) != nullptr)
                continue;

            child->setWantsKeyboardFocus (false);
            child->setMouseClickGrabsKeyboardFocus (false);
            preventFocusStealing (*child);
        }
    }
}

//==============================================================================
PlaceholderPanel::PlaceholderPanel (juce::Colour accentColour)
    : accent (accentColour)
{
}

void PlaceholderPanel::setTitle (const juce::String& newTitle, const juce::String& newSubtitle)
{
    title    = newTitle;
    subtitle = newSubtitle;
    repaint();
}

void PlaceholderPanel::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat().reduced (0.5f);

    g.setColour (Palette::panel);
    g.fillRoundedRectangle (bounds, 4.0f);
    g.setColour (Palette::outline);
    g.drawRoundedRectangle (bounds, 4.0f, 1.0f);

    g.setColour (accent);
    g.fillRect (bounds.removeFromTop (3.0f).reduced (4.0f, 0.0f));

    auto text = getLocalBounds().reduced (10);
    g.setColour (accent);
    g.setFont (juce::FontOptions (16.0f, juce::Font::bold));
    g.drawText (title, text.removeFromTop (22), juce::Justification::centredLeft);

    g.setColour (Palette::textDim);
    g.setFont (juce::FontOptions (13.0f));
    g.drawText (subtitle, getLocalBounds(), juce::Justification::centred);
}

//==============================================================================
MainComponent::MainComponent (Settings& s, Localisation& l, AudioEngine& e, Library& lib, History& history,
                              AnalysisQueue& analysis, StreamingService& streaming, Licence& lic)
    : settings (s),
      localisation (l),
      engine (e),
      library (lib),
      licence (lic),
      keyboard (e, deckFocus, waveformZoom, keyMap),
      waveforms (e.getDeck (0), e.getDeck (1), waveformZoom, s),
      deckA (e, 0, l, s, deckFocus, streaming),
      deckB (e, 1, l, s, deckFocus, streaming),
      albumWall (e, lib),
      mixer (e, l, albumWall),
      libraryPanel (lib, history, e, deckFocus, s, l, analysis, streaming),
      albumWallPanel (albumWall, s, l)
{
    albumWall.setServices (&streaming, &analysis);
    libraryPanel.setAlbumWallPanel (&albumWallPanel);

    if (auto saved = settings.getKeyMap())
        keyMap.loadFromXml (*saved);

    keyboard.onOpenPreferences   = [this] { openPreferences(); };
    keyboard.onLibraryMove       = [this] (int delta) { libraryPanel.moveSelection (delta); };
    keyboard.onLibraryTreeMove   = [this] (int delta) { libraryPanel.moveTreeSelection (delta); };
    keyboard.onLibraryTreeOpen   = [this] (int open) { libraryPanel.openTreeNode (open); };
    keyboard.onLibraryLoad       = [this] (int deck) { libraryPanel.loadSelected (deck); };
    keyboard.onLibrarySearch     = [this] { libraryPanel.focusSearch(); };
    keyboard.onToggleLibraryMode = [this] { toggleLibraryMode(); };
    keyboard.onAlbumWallTakeOver = [this] { albumWall.takeOver(); };
    keyboard.onAlbumWallBack     = [this] { albumWall.backToAlbumWall(); };
    keyboard.onAlbumWallToggle   = [this]
    {
        if (albumWall.isTakenOver())
            albumWall.backToAlbumWall();
        else
            albumWall.takeOver();
    };
    engine.onPauseAlbumWall      = [this]
    {
        if (albumWall.isPlaying())
            albumWall.playPause();
    };
    albumWall.focusedDeck        = [this] { return deckFocus.get(); };
    libraryPanel.onReturnFocus   = [this] { grabKeyboardFocus(); };
    libraryPanel.onPlayPlaylistWithAlbumWall = [this] (juce::int64 id)
    {
        albumWallPanel.playPlaylist (id);
        libraryPanel.showAlbumWall();
    };

    logo = juce::ImageCache::getFromMemory (BinaryData::FluidoDJLogo_png, BinaryData::FluidoDJLogo_pngSize);

    quantizeButton.setButtonText ("Q");
    quantizeButton.setColour (juce::TextButton::buttonOnColourId, Palette::accent);
    quantizeButton.setToggleState (engine.isQuantizeOn(), juce::dontSendNotification);
    quantizeButton.onClick = [this]
    {
        engine.setQuantize (! engine.isQuantizeOn());
        quantizeButton.setToggleState (engine.isQuantizeOn(), juce::dontSendNotification);
    };
    addAndMakeVisible (quantizeButton);

    recordButton.setButtonText ("REC");
    recordButton.setIcon (Icons::record());
    recordButton.setColour (juce::TextButton::buttonOnColourId, Palette::record);
    recordButton.setColour (juce::TextButton::textColourOffId, Palette::record.brighter (0.2f));
    recordButton.onClick = [this] { toggleRecording(); };
    keyboard.onToggleRecording = [this] { toggleRecording(); };
    recordTime.setFont (juce::FontOptions (14.0f, juce::Font::bold));
    recordTime.setJustificationType (juce::Justification::centredLeft);
    recordTime.setColour (juce::Label::textColourId, Palette::record.brighter (0.2f));
    addAndMakeVisible (recordButton);
    setMidiTarget (quantizeButton, "global.quantize");

    // MIDI: mappings in the data folder; LEARN shows the overlay.
    midi.setFile (Settings::getDataFolder().getChildFile ("mappings.batimidi"));
    midi.onLearnChanged = [this] { updateLearnState(); };
    midi.setPresetsOff (settings.getMidiPresetsOff());
    midi.onControllersChanged = [this] { settings.setMidiPresetsOff (midi.getPresetsOff()); };
    learnButton.setButtonText ("LEARN");
    learnButton.setIcon (Icons::midi());
    learnButton.setColour (juce::TextButton::buttonOnColourId, Palette::learn);
    learnButton.onClick = [this] { midi.setLearning (! midi.isLearning()); };
    addAndMakeVisible (learnButton);
    learnOverlay.setPassThrough (&learnButton);
    addChildComponent (learnOverlay);

    keyboard.onActionKey = [this] (Action action, int deck)
    {
        if (! midi.isLearning())
            return false;
        midi.selectLearnTarget ({ getActionInfo (action).id, deck });
        return true;
    };
    setMidiTarget (recordButton, "global.record");
    addAndMakeVisible (recordTime);
    recordTimer.startTimerHz (4);
    fxTimer.startTimerHz (30);

    libraryModeButton.setClickingTogglesState (false);
    libraryModeButton.setIcon (Icons::list());
    libraryModeButton.setColour (juce::TextButton::buttonOnColourId, Palette::deckA);
    libraryModeButton.onClick = [this] { toggleLibraryMode(); };
    addAndMakeVisible (libraryModeButton);

    preferencesButton.setIcon (Icons::gear());
    preferencesButton.onClick = [this] { openPreferences(); };

    aboutButton.setIcon (Icons::info());
    aboutButton.onClick = [this] { AboutWindow::show(); };
    addAndMakeVisible (aboutButton);

    manualButton.setIcon (Icons::book());
    manualButton.onClick = [this] { openManual(); };
    addAndMakeVisible (manualButton);

    licenceButton.onClick = [this] { LicenceWindow::show (licence); };
    licenceButton.setColour (juce::TextButton::buttonColourId, Palette::accent.darker (0.5f));
    addChildComponent (licenceButton);

    masterLabel.setText ("MASTER", juce::dontSendNotification);
    masterLabel.setFont (juce::FontOptions (11.5f, juce::Font::bold));
    masterLabel.setColour (juce::Label::textColourId, Palette::textDim);
    masterLabel.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (masterLabel);
    addAndMakeVisible (masterMeter);
    addAndMakeVisible (preferencesButton);

    deviceStatus.setColour (juce::Label::textColourId, Palette::textDim);
    deviceStatus.setJustificationType (juce::Justification::centredRight);
    deviceStatus.setMinimumHorizontalScale (0.7f);
    addAndMakeVisible (deviceStatus);

    appName.setText ("FluidoDJ", juce::dontSendNotification);
    appName.setFont (juce::FontOptions (19.0f, juce::Font::bold));
    appName.setColour (juce::Label::textColourId, Palette::text);

    for (auto* c : std::initializer_list<juce::Component*> { &appName, &waveforms, &deckA, &mixer, &deckB, &libraryPanel })
        addAndMakeVisible (c);

    waveforms.onDeckClicked = [this] (int deck) { deckFocus.set (deck); };
    waveforms.setFocusedDeck (deckFocus.get());

    engine.getDeviceManager().addChangeListener (this);
    localisation.addChangeListener (this);
    deckFocus.addChangeListener (this);
    keyMap.addChangeListener (this);
    licence.addChangeListener (this);
    updateLicenceButton();
    retranslate();

    preventFocusStealing (*this);
    setWantsKeyboardFocus (true);

    // Any click in the window gives the keyboard back to the decks.
    addMouseListener (this, true);
    setSize (1440, 900);
}

MainComponent::~MainComponent()
{
    localisation.removeChangeListener (this);
    engine.getDeviceManager().removeChangeListener (this);
    deckFocus.removeChangeListener (this);
    keyMap.removeChangeListener (this);
    licence.removeChangeListener (this);
}

void MainComponent::paint (juce::Graphics& g)
{
    g.fillAll (Palette::background);

    if (logo.isValid())
    {
        g.setOpacity (1.0f);
        g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
        g.drawImage (logo, juce::Rectangle<float> ((float) gap + 2.0f, (float) gap + 5.0f, 30.0f, 30.0f));
    }
}

void MainComponent::resized()
{
    auto area = getLocalBounds().reduced (gap);
    compact = getHeight() < compactBelowHeight;
    deckA.setCompact (compact);
    deckB.setCompact (compact);

    //== Top bar: logo and name | audio device | master level | LEARN REC Q | library, preferences
    auto topBar = area.removeFromTop (topBarHeight).reduced (0, 4);
    topBar.removeFromLeft (40);
    appName.setBounds (topBar.removeFromLeft (112));

    aboutButton.setBounds (topBar.removeFromRight (38));
    topBar.removeFromRight (gap);
    manualButton.setBounds (topBar.removeFromRight (38));
    topBar.removeFromRight (gap);

    if (licenceButton.isVisible())
    {
        licenceButton.setBounds (topBar.removeFromRight (130));
        topBar.removeFromRight (gap);
    }

    preferencesButton.setBounds (topBar.removeFromRight (150));
    topBar.removeFromRight (gap);
    libraryModeButton.setBounds (topBar.removeFromRight (140));
    topBar.removeFromRight (gap * 3);
    quantizeButton.setBounds (topBar.removeFromRight (44));
    topBar.removeFromRight (gap);
    recordTime.setBounds (topBar.removeFromRight (62));
    recordButton.setBounds (topBar.removeFromRight (76));
    topBar.removeFromRight (gap);
    learnButton.setBounds (topBar.removeFromRight (96));
    topBar.removeFromRight (gap * 3);

    const auto meterArea = topBar.removeFromRight (juce::jlimit (60, 150, topBar.getWidth() / 3));
    masterMeter.setBounds (meterArea.withSizeKeepingCentre (meterArea.getWidth(), 12));
    masterLabel.setBounds (topBar.removeFromRight (62));
    topBar.removeFromRight (gap * 2);
    deviceStatus.setBounds (topBar);
    deviceStatus.setVisible (topBar.getWidth() > 150);

    area.removeFromTop (gap);

    //== Waveforms
    const auto fullHeight = getHeight();
    // Browser mode (Traktor's Browser layout): short waveforms, small decks side by side,
    // no mixer, and the library takes the rest.
    const auto waveHeight = libraryExpanded ? juce::jlimit (80, 130, juce::roundToInt ((float) fullHeight * 0.11f))
                          : compact ? juce::jlimit (100, 150, juce::roundToInt ((float) fullHeight * 0.17f))
                                    : juce::jlimit (160, 300, juce::roundToInt ((float) fullHeight * 0.21f));
    waveforms.setBounds (area.removeFromTop (waveHeight));
    area.removeFromTop (gap);

    mixer.setVisible (! libraryExpanded);
    deckA.setMicro (libraryExpanded);
    deckB.setMicro (libraryExpanded);

    if (libraryExpanded)
    {
        auto decksRow = area.removeFromTop (DeckPanel::getMicroHeight());
        const auto deckWidth = (decksRow.getWidth() - gap) / 2;
        deckA.setBounds (decksRow.removeFromLeft (deckWidth));
        deckB.setBounds (decksRow.removeFromRight (deckWidth));
        area.removeFromTop (gap);
        libraryPanel.setBounds (area);
        learnOverlay.setBounds (getLocalBounds());
        return;
    }

    //== Decks and mixer: as high as the decks need (less when their rows are folded);
    //   a tall window shares its extra height between them and the library.
    const auto deckNeeds = juce::jmax (deckA.getPreferredHeight(), deckB.getPreferredHeight());
    const auto rowsShown = ! (deckA.areRowsFolded() && deckB.areRowsFolded());
    auto decksHeight = juce::jmax (deckNeeds, rowsShown ? MixerPanel::getPreferredHeight (compact)
                                                         : MixerPanel::getMinimumHeight());

    if (rowsShown)
    {
        const auto spare = area.getHeight() - decksHeight - gap - (compact ? 215 : 250);
        decksHeight += juce::jlimit (0, 90, spare / 2);
    }

    decksHeight = juce::jmin (decksHeight, area.getHeight() - minLibraryHeight - gap);

    auto decksRow = area.removeFromTop (decksHeight);
    const auto mixerWidth = juce::jlimit (440, 580, juce::roundToInt ((float) decksRow.getWidth() * 0.34f))
                          + MixerPanel::albumWallWidth + 12;
    const auto deckWidth  = (decksRow.getWidth() - mixerWidth - 2 * gap) / 2;
    deckA.setBounds (decksRow.removeFromLeft (deckWidth));
    deckB.setBounds (decksRow.removeFromRight (deckWidth));
    mixer.setBounds (decksRow.reduced (gap, 0));

    area.removeFromTop (gap);
    libraryPanel.setBounds (area);

    learnOverlay.setBounds (getLocalBounds());
}

void MainComponent::mouseDown (const juce::MouseEvent& e)
{
    // Clicking into the search box must keep the focus there.
    const auto* clicked = e.eventComponent;
    if (dynamic_cast<const juce::TextEditor*> (clicked) != nullptr
        || (clicked != nullptr && clicked->findParentComponentOfClass<juce::TextEditor>() != nullptr))
        return;

    if (! hasKeyboardFocus (false))
        grabKeyboardFocus();
}

void MainComponent::toggleLibraryMode()
{
    libraryExpanded = ! libraryExpanded;
    libraryModeButton.setToggleState (libraryExpanded, juce::dontSendNotification);
    resized();
}

bool MainComponent::keyPressed (const juce::KeyPress& key)
{
    // A DJ action bound to the key wins; otherwise Ctrl+A selects every track
    // and Delete removes the selected ones from the Collection.
    if (keyboard.keyPressed (key))
        return true;

    const auto mods = key.getModifiers();
    if (mods.isCtrlDown() && ! mods.isAltDown() && ! mods.isShiftDown()
         && juce::CharacterFunctions::toLowerCase ((juce::juce_wchar) key.getKeyCode()) == 'a')
        return libraryPanel.selectAllTracks();

    // Delete takes the selected tracks out of the Collection (after asking).
    if (key == juce::KeyPress::deleteKey && ! mods.isAnyModifierKeyDown())
        return libraryPanel.removeSelectedTracks();

    return false;
}

bool MainComponent::keyStateChanged (bool)
{
    return keyboard.keyStateChanged();
}

void MainComponent::focusLost (FocusChangeType)
{
    keyboard.releaseAll();
}

void MainComponent::openPreferences()
{
    keyboard.releaseAll();
    PreferencesWindow::show (engine, keyMap, settings, localisation, library, midi);
}

void MainComponent::openManual()
{
    // The manuals are embedded in the app; the one in the UI language is written to the
    // temporary folder (again only if it changed) and opened with the PDF viewer.
    const auto name = "FluidoDJ-Manual-" + juce::String (localisation.getEffectiveLanguage() == "es" ? "es" : "en") + ".pdf";

    for (int i = 0; i < BinaryData::namedResourceListSize; ++i)
    {
        if (name != BinaryData::originalFilenames[i])
            continue;

        int size = 0;
        const auto* data = BinaryData::getNamedResource (BinaryData::namedResourceList[i], size);
        const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile (name);

        if (file.getSize() != (juce::int64) size)
            file.replaceWithData (data, (size_t) size);

        file.startAsProcess();
        return;
    }
}

void MainComponent::changeListenerCallback (juce::ChangeBroadcaster* source)
{
    if (source == &localisation)
        retranslate();
    else if (source == &deckFocus)
        waveforms.setFocusedDeck (deckFocus.get());
    else if (source == &keyMap)
        settings.setKeyMap (*keyMap.toXml());
    else if (source == &licence)
        updateLicenceButton();
    else
        updateDeviceStatus();
}

void MainComponent::updateDeviceStatus()
{
    auto& manager = engine.getDeviceManager();

    if (auto* device = manager.getCurrentAudioDevice())
        deviceStatus.setText (manager.getCurrentAudioDeviceType() + ": " + device->getName()
                                + "  |  " + juce::String (juce::roundToInt (device->getCurrentSampleRate())) + " Hz"
                                + "  |  " + juce::String (device->getActiveOutputChannels().countNumberOfSetBits())
                                + " " + TRANS ("outputs"),
                              juce::dontSendNotification);
    else
        deviceStatus.setText (TRANS ("No audio device"), juce::dontSendNotification);
}

void MainComponent::retranslate()
{
    waveforms.retranslate();
    libraryModeButton.setButtonText (TRANS ("Library"));
    masterMeter.setTooltip (TRANS ("Master output level"));
    quantizeButton.setTooltip (TRANS ("Quantize: hotcues and loops snap to the beat grid"));
    updateRecordState();
    libraryModeButton.setTooltip (TRANS ("Browser mode: a large library with small decks") + " (F5)");

    aboutButton.setTooltip (TRANS ("About FluidoDJ: version, license and support"));
    manualButton.setTooltip (TRANS ("User manual (PDF)"));
    preferencesButton.setButtonText (TRANS ("Preferences"));
    preferencesButton.setTooltip (TRANS ("Audio, keyboard shortcuts and language") + " (Ctrl + ,)");
    updateDeviceStatus();
    updateLicenceButton();
}

void MainComponent::updateLicenceButton()
{
    const auto text = LicenceWindow::badgeText (licence);
    const auto wasVisible = licenceButton.isVisible();

    licenceButton.setButtonText (text);
    licenceButton.setTooltip (TRANS ("Trial and licence"));
    licenceButton.setVisible (text.isNotEmpty());

    if (wasVisible != licenceButton.isVisible())
        resized();
}

void MainComponent::toggleRecording()
{
    if (engine.getRecorder().isRecording())
    {
        const auto file = engine.getRecorder().getFile();
        engine.stopRecording();
        lastRecording = file;
    }
    else if (! engine.startRecording (settings.getRecordFolder(),
                                      settings.getRecordAsMp3() ? Recorder::Format::mp3 : Recorder::Format::wav))
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, TRANS ("Recording"),
                                                TRANS ("Could not create the recording file in:") + juce::newLine
                                                    + settings.getRecordFolder().getFullPathName());
    }

    updateRecordState();
}

void MainComponent::updateRecordState()
{
    auto& recorder = engine.getRecorder();
    const auto on = recorder.isRecording();
    recordButton.setToggleState (on, juce::dontSendNotification);

    if (on)
    {
        const auto seconds = (int) recorder.getRecordedSeconds();
        recordTime.setText (juce::String::formatted ("%d:%02d:%02d", seconds / 3600, (seconds / 60) % 60, seconds % 60),
                            juce::dontSendNotification);
        recordButton.setTooltip (TRANS ("Recording to:") + " " + recorder.getFile().getFullPathName() + " (Ctrl+R)");
    }
    else
    {
        recordTime.setText ({}, juce::dontSendNotification);
        recordButton.setTooltip (TRANS ("Record the master output") + " (Ctrl+R)"
                                 + (lastRecording != juce::File() ? juce::newLine + TRANS ("Last recording:") + " " + lastRecording.getFullPathName()
                                                                  : juce::String()));
    }
}

void MainComponent::updateLearnState()
{
    const auto on = midi.isLearning();
    learnButton.setToggleState (on, juce::dontSendNotification);
    learnOverlay.setVisible (on);
    if (on)
        learnOverlay.toFront (false);
    learnOverlay.refresh();
    learnButton.setTooltip (TRANS ("MIDI learn: assign controller knobs and buttons"));
}

} // namespace bati
