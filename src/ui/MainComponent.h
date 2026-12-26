#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "app/Licence.h"
#include "app/Settings.h"
#include "audio/AudioEngine.h"
#include "control/DeckFocus.h"
#include "control/KeyMap.h"
#include "control/KeyboardController.h"
#include "i18n/Localisation.h"
#include "ui/AlbumWallPanel.h"
#include "ui/DeckPanel.h"
#include "ui/LibraryPanel.h"
#include "ui/MidiLearnOverlay.h"
#include "ui/MixerPanel.h"
#include "ui/WaveformViews.h"

namespace bati
{

/** Placeholder area of the main layout, replaced by the real views in later stages. */
class PlaceholderPanel : public juce::Component
{
public:
    explicit PlaceholderPanel (juce::Colour accentColour);

    void setTitle (const juce::String& newTitle, const juce::String& newSubtitle);
    void paint (juce::Graphics&) override;

private:
    juce::Colour accent;
    juce::String title, subtitle;
};

/** Main window content: classic layout with waveforms on top, deck A | mixer | deck B,
    and the library at the bottom.

    Small windows (a 13" notebook at 1366x768) get the compact layout: lower waveforms
    and decks whose hotcue / loop / FX rows share one line with tabs. */
class MainComponent : public juce::Component,
                      public juce::DragAndDropContainer,
                      private juce::ChangeListener
{
public:
    MainComponent (Settings&, Localisation&, AudioEngine&, Library&, History&, AnalysisQueue&, StreamingService&, Licence&);
    ~MainComponent() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    bool keyStateChanged (bool isKeyDown) override;
    void focusLost (FocusChangeType) override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void retranslate();
    void updateDeviceStatus();
    void openPreferences();
    void openManual();
    void toggleLibraryMode();
    void updateLicenceButton();

    Settings& settings;
    Localisation& localisation;
    AudioEngine& engine;
    Library& library;
    Licence& licence;

    KeyMap keyMap;
    DeckFocus deckFocus;
    WaveformZoom waveformZoom;
    KeyboardController keyboard;

    juce::TooltipWindow tooltips { this };
    juce::Label appName, deviceStatus, masterLabel;
    IconButton preferencesButton, libraryModeButton, quantizeButton, recordButton, aboutButton, manualButton;
    juce::TextButton licenceButton;
    juce::Label recordTime;
    LevelMeter masterMeter { [this] { return engine.takePeak (AudioEngine::meterMaster); } };
    juce::Image logo;
    bool compact = false;
    juce::TimedCallback recordTimer { [this] { updateRecordState(); } };

    juce::TimedCallback fxTimer { [this] { engine.finishFx(); } };

    void toggleRecording();
    void updateRecordState();
    juce::File lastRecording;
    bool libraryExpanded = false;

    WaveformArea waveforms;
    DeckPanel deckA, deckB;
    AlbumWallController albumWall;
    MixerPanel mixer;
    LibraryPanel libraryPanel;
    AlbumWallPanel albumWallPanel;

    MidiController midi { engine, keyboard };
    IconButton learnButton;
    MidiLearnOverlay learnOverlay { *this, midi };
    void updateLearnState();

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
};

} // namespace bati
