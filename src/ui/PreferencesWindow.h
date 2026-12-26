#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "app/Settings.h"
#include "audio/AudioEngine.h"
#include "control/KeyMap.h"
#include "control/MidiController.h"
#include "i18n/Localisation.h"
#include "library/Library.h"

namespace bati
{

/** General tab: language (and later key notation and other options). */
class GeneralPanel : public juce::Component
{
public:
    GeneralPanel (Settings&, Localisation&);
    void resized() override;

private:
    void languageSelected();

    Settings& settings;
    Localisation& localisation;
    juce::Label languageLabel, notationLabel, textSizeLabel, recordFormatLabel, recordFolderLabel, genresLabel;
    juce::ComboBox languageBox, notationBox, textSizeBox, recordFormatBox;
    juce::TextButton recordFolderButton;
    juce::ToggleButton onlineGenresToggle;
    juce::Label waveformLabel, secondWaveformLabel; // the second one stays empty
    juce::ToggleButton phrasesToggle, vocalsToggle;
    std::unique_ptr<juce::FileChooser> folderChooser;
};

/** Library tab: music folders (add, remove) and rescan. */
class LibraryPrefsPanel : public juce::Component,
                          private juce::ChangeListener,
                          private juce::ListBoxModel
{
public:
    explicit LibraryPrefsPanel (Library&);
    ~LibraryPrefsPanel() override;

    void resized() override;

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    int getNumRows() override;
    void paintListBoxItem (int row, juce::Graphics&, int width, int height, bool selected) override;
    void refresh();

    Library& library;
    juce::Array<juce::File> folders;
    juce::Label title, status;
    juce::ListBox list;
    juce::TextButton addButton, removeButton, rescanButton, exportButton, importButton, restoreButton;
    juce::String importMessage;
    void importCollection();
    void exportCollection();
    void exportCollection (bool traktor);
    std::unique_ptr<juce::FileChooser> chooser;
};

/** Preferences window with Audio, Keyboard, Controllers, Sampler, Library and General
    tabs. Only one is open at a time. */
class PreferencesWindow
{
public:
    static void show (AudioEngine&, KeyMap&, Settings&, Localisation&, Library&, MidiController&);
};

} // namespace bati
