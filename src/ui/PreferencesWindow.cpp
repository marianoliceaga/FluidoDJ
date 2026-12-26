#include "ui/PreferencesWindow.h"

#include "ui/AudioSetupPanel.h"
#include "ui/ControllersPanel.h"
#include "ui/KeyboardPanel.h"
#include "ui/BatiLookAndFeel.h"
#include "genre/Discogs.h"
#include "library/CollectionExporter.h"

namespace bati
{

namespace
{
    constexpr int systemItemId = 1; // language combo: "System default", then languages
}

//== GeneralPanel ================================================================
GeneralPanel::GeneralPanel (Settings& s, Localisation& l)
    : settings (s), localisation (l)
{
    languageLabel.setText (TRANS ("Language") + ":", juce::dontSendNotification);
    languageLabel.setJustificationType (juce::Justification::centredRight);

    languageBox.addItem (TRANS ("System default"), systemItemId);
    const auto& languages = Localisation::available();

    for (int i = 0; i < languages.size(); ++i)
    {
        languageBox.addItem (languages[i].nativeName, systemItemId + 1 + i);

        if (languages[i].code == localisation.getSelection())
            languageBox.setSelectedId (systemItemId + 1 + i, juce::dontSendNotification);
    }

    if (localisation.getSelection() == Localisation::systemCode)
        languageBox.setSelectedId (systemItemId, juce::dontSendNotification);

    languageBox.onChange = [this] { languageSelected(); };

    notationLabel.setText (TRANS ("Key notation") + ":", juce::dontSendNotification);
    notationLabel.setJustificationType (juce::Justification::centredRight);
    notationBox.addItem ("Open Key (1m, 6d)", 1 + (int) KeyNotation::openKey);
    notationBox.addItem ("Camelot (8A, 11B)", 1 + (int) KeyNotation::camelot);
    notationBox.addItem (TRANS ("Musical") + " (Am, F#)", 1 + (int) KeyNotation::musical);
    notationBox.setSelectedId (1 + (int) settings.getKeyNotation(), juce::dontSendNotification);
    notationBox.onChange = [this] { settings.setKeyNotation ((KeyNotation) (notationBox.getSelectedId() - 1)); };

    textSizeLabel.setText (TRANS ("Library text size") + ":", juce::dontSendNotification);
    textSizeLabel.setJustificationType (juce::Justification::centredRight);
    textSizeBox.addItem (TRANS ("Small"), 1 + (int) Settings::LibraryTextSize::small);
    textSizeBox.addItem (TRANS ("Medium"), 1 + (int) Settings::LibraryTextSize::medium);
    textSizeBox.addItem (TRANS ("Large"), 1 + (int) Settings::LibraryTextSize::large);
    textSizeBox.setSelectedId (1 + (int) settings.getLibraryTextSize(), juce::dontSendNotification);
    textSizeBox.onChange = [this] { settings.setLibraryTextSize ((Settings::LibraryTextSize) (textSizeBox.getSelectedId() - 1)); };

    recordFormatLabel.setText (TRANS ("Recording format") + ":", juce::dontSendNotification);
    recordFormatLabel.setJustificationType (juce::Justification::centredRight);
    recordFormatBox.addItem ("WAV (24 bit)", 1);
    recordFormatBox.addItem ("MP3 (320 kbps)", 2);
    recordFormatBox.setSelectedId (settings.getRecordAsMp3() ? 2 : 1, juce::dontSendNotification);
    recordFormatBox.onChange = [this] { settings.setRecordAsMp3 (recordFormatBox.getSelectedId() == 2); };

    recordFolderLabel.setText (TRANS ("Recordings folder") + ":", juce::dontSendNotification);
    recordFolderLabel.setJustificationType (juce::Justification::centredRight);
    recordFolderButton.setButtonText (settings.getRecordFolder().getFullPathName());
    recordFolderButton.onClick = [this]
    {
        folderChooser = std::make_unique<juce::FileChooser> (TRANS ("Recordings folder"), settings.getRecordFolder());
        folderChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                                    [this] (const juce::FileChooser& fc)
                                    {
                                        if (const auto folder = fc.getResult(); folder != juce::File())
                                        {
                                            settings.setRecordFolder (folder);
                                            recordFolderButton.setButtonText (folder.getFullPathName());
                                        }
                                    });
    };

    genresLabel.setText (TRANS ("Genres") + ":", juce::dontSendNotification);
    genresLabel.setJustificationType (juce::Justification::centredRight);
    onlineGenresToggle.setButtonText (TRANS ("Look up missing genres online (Discogs)"));
    onlineGenresToggle.setToggleState (settings.getOnlineGenreLookup(), juce::dontSendNotification);
    onlineGenresToggle.setTooltip (discogs::isAvailable()
                                       ? TRANS ("Sends the artist and title of tracks without a genre to Discogs")
                                       : TRANS ("Not available in this build"));
    onlineGenresToggle.setEnabled (discogs::isAvailable());
    onlineGenresToggle.onClick = [this] { settings.setOnlineGenreLookup (onlineGenresToggle.getToggleState()); };

    waveformLabel.setText (TRANS ("Waveforms") + ":", juce::dontSendNotification);
    waveformLabel.setJustificationType (juce::Justification::centredRight);
    phrasesToggle.setButtonText (TRANS ("Show the phrases (intro, build-up, drop...)"));
    phrasesToggle.setToggleState (settings.getShowPhrases(), juce::dontSendNotification);
    phrasesToggle.onClick = [this] { settings.setShowPhrases (phrasesToggle.getToggleState()); };
    vocalsToggle.setButtonText (TRANS ("Show where the vocals are"));
    vocalsToggle.setToggleState (settings.getShowVocals(), juce::dontSendNotification);
    vocalsToggle.onClick = [this] { settings.setShowVocals (vocalsToggle.getToggleState()); };

    for (auto* c : std::initializer_list<juce::Component*> { &languageLabel, &languageBox, &notationLabel, &notationBox, &textSizeLabel, &textSizeBox,
                                                             &recordFormatLabel, &recordFormatBox, &recordFolderLabel, &recordFolderButton,
                                                             &genresLabel, &onlineGenresToggle, &waveformLabel, &phrasesToggle,
                                                             &secondWaveformLabel, &vocalsToggle })
        addAndMakeVisible (c);
}

void GeneralPanel::resized()
{
    auto area = getLocalBounds().reduced (16);

    for (auto [label, box] : { std::pair<juce::Label*, juce::Component*> { &languageLabel, &languageBox },
                               std::pair<juce::Label*, juce::Component*> { &notationLabel, &notationBox },
                               std::pair<juce::Label*, juce::Component*> { &textSizeLabel, &textSizeBox },
                               std::pair<juce::Label*, juce::Component*> { &recordFormatLabel, &recordFormatBox },
                               std::pair<juce::Label*, juce::Component*> { &recordFolderLabel, &recordFolderButton },
                               std::pair<juce::Label*, juce::Component*> { &genresLabel, &onlineGenresToggle },
                               std::pair<juce::Label*, juce::Component*> { &waveformLabel, &phrasesToggle },
                               std::pair<juce::Label*, juce::Component*> { &secondWaveformLabel, &vocalsToggle } })
    {
        auto row = area.removeFromTop (28);
        label->setBounds (row.removeFromLeft (row.getWidth() / 3));
        const auto wide = box == &recordFolderButton || box == &onlineGenresToggle || box == &phrasesToggle || box == &vocalsToggle;
        const auto width = wide ? juce::jmin (row.getWidth() - 16, 420) : 240;
        box->setBounds (row.reduced (8, 0).withWidth (width));
        area.removeFromTop (10);
    }
}

void GeneralPanel::languageSelected()
{
    const auto index = languageBox.getSelectedId() - systemItemId - 1;
    const auto& languages = Localisation::available();

    const juce::String code = juce::isPositiveAndBelow (index, languages.size())
                                ? languages[index].code
                                : juce::String (Localisation::systemCode);

    if (code == localisation.getSelection())
        return;

    settings.setLanguage (code);

    // Switch asynchronously: the change rebuilds texts, possibly including this panel's.
    auto& loc = localisation;
    juce::MessageManager::callAsync ([&loc, code] { loc.setLanguage (code); });
}

//== LibraryPrefsPanel ===========================================================
LibraryPrefsPanel::LibraryPrefsPanel (Library& lib)
    : library (lib)
{
    title.setText (TRANS ("Music folders (subfolders included)"), juce::dontSendNotification);
    title.setFont (juce::FontOptions (14.0f, juce::Font::bold));
    status.setColour (juce::Label::textColourId, Palette::textDim);

    list.setModel (this);
    list.setRowHeight (26);
    list.setColour (juce::ListBox::backgroundColourId, Palette::background);
    list.setColour (juce::ListBox::outlineColourId, Palette::outline);
    list.setOutlineThickness (1);

    addButton.setButtonText (TRANS ("Add folder..."));
    removeButton.setButtonText (TRANS ("Remove"));
    rescanButton.setButtonText (TRANS ("Rescan"));

    addButton.onClick = [this]
    {
        chooser = std::make_unique<juce::FileChooser> (TRANS ("Choose a music folder"),
                                                       juce::File::getSpecialLocation (juce::File::userMusicDirectory));
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                              [this] (const juce::FileChooser& fc)
        {
            if (fc.getResult().isDirectory())
                library.addFolder (fc.getResult());
        });
    };

    removeButton.onClick = [this]
    {
        const auto row = list.getSelectedRow();
        if (juce::isPositiveAndBelow (row, folders.size()))
            library.removeFolder (folders[row]);
    };

    rescanButton.onClick = [this] { library.rescan(); };

    exportButton.setButtonText (TRANS ("Export..."));
    exportButton.setTooltip (TRANS ("Saves the collection as a Traktor collection.nml or a Rekordbox XML, with BPM, key, grid and hotcues."));
    exportButton.onClick = [this] { exportCollection(); };

    importButton.setButtonText (TRANS ("Import..."));
    importButton.setTooltip (TRANS ("Exported collection: iTunes Library.xml, Traktor collection.nml or Rekordbox XML. Only fills in BPM, key and grid that are still unknown."));
    importButton.onClick = [this] { importCollection(); };

    restoreButton.setTooltip (TRANS ("Brings back every track removed from the Collection."));
    restoreButton.onClick = [this] { library.restoreRemovedTracks(); };

    for (auto* c : std::initializer_list<juce::Component*> { &title, &list, &addButton, &removeButton, &rescanButton, &exportButton, &importButton,
                                                             &restoreButton, &status })
        addAndMakeVisible (c);

    library.addChangeListener (this);
    refresh();
}

LibraryPrefsPanel::~LibraryPrefsPanel()
{
    library.removeChangeListener (this);
    list.setModel (nullptr);
}

void LibraryPrefsPanel::resized()
{
    auto area = getLocalBounds().reduced (16);
    title.setBounds (area.removeFromTop (24));
    area.removeFromTop (6);

    auto buttons = area.removeFromBottom (30);
    addButton.setBounds (buttons.removeFromLeft (150));
    buttons.removeFromLeft (8);
    removeButton.setBounds (buttons.removeFromLeft (100));
    buttons.removeFromLeft (8);
    rescanButton.setBounds (buttons.removeFromLeft (110));
    importButton.setBounds (buttons.removeFromRight (120));
    buttons.removeFromRight (8);
    exportButton.setBounds (buttons.removeFromRight (120));

    area.removeFromBottom (6);
    auto statusRow = area.removeFromBottom (24);
    restoreButton.setBounds (statusRow.removeFromRight (260));
    status.setBounds (statusRow);
    area.removeFromBottom (6);
    list.setBounds (area);
}

void LibraryPrefsPanel::changeListenerCallback (juce::ChangeBroadcaster*)
{
    refresh();
}

void LibraryPrefsPanel::refresh()
{
    folders = library.getFolders();
    list.updateContent();
    list.repaint();

    status.setText (library.isScanning()   ? TRANS ("Scanning...") + " " + juce::String (library.getScannedCount())
                    : library.isImporting() ? TRANS ("Importing...")
                    : juce::String ((int) library.getTracks().size()) + " " + TRANS ("tracks")
                        + (importMessage.isNotEmpty() ? "  |  " + importMessage : juce::String()),
                    juce::dontSendNotification);
    importButton.setEnabled (! library.isImporting());
    exportButton.setEnabled (! library.isImporting() && ! library.isScanning() && ! library.getTracks().empty());

    const auto removed = library.getRemovedCount();
    restoreButton.setButtonText (TRANS ("Restore removed tracks") + " (" + juce::String (removed) + ")");
    restoreButton.setEnabled (removed > 0);
}

void LibraryPrefsPanel::importCollection()
{
    chooser = std::make_unique<juce::FileChooser> (TRANS ("Choose an exported collection"),
                                                   juce::File::getSpecialLocation (juce::File::userMusicDirectory),
                                                   "*.xml;*.nml");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this] (const juce::FileChooser& fc)
    {
        const auto file = fc.getResult();
        if (! file.existsAsFile())
            return;

        CollectionImporter::Source source;
        juce::String error;
        auto tracks = CollectionImporter::read (file, source, error);

        if (error.isNotEmpty() || tracks.empty())
        {
            importMessage = error.isNotEmpty() ? error : TRANS ("No tracks found in the file.");
            refresh();
            return;
        }

        const auto name = CollectionImporter::getSourceName (source);
        juce::Component::SafePointer<LibraryPrefsPanel> safe (this);

        library.importTracks (std::move (tracks), [safe, name] (Library::ImportResult r)
        {
            if (safe == nullptr)
                return;

            safe->importMessage = name + ": " + juce::String (r.added) + " " + TRANS ("added") + ", "
                                + juce::String (r.completed) + " " + TRANS ("completed") + ", "
                                + juce::String (r.missing) + " " + TRANS ("missing files");
            safe->refresh();
        });
        refresh();
    });
}

void LibraryPrefsPanel::exportCollection()
{
    enum { traktor = 1, rekordbox };

    juce::PopupMenu menu;
    menu.addItem (traktor, TRANS ("Traktor (collection.nml)"));
    menu.addItem (rekordbox, TRANS ("Rekordbox (XML)"));

    juce::Component::SafePointer<LibraryPrefsPanel> safe (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (exportButton), [safe] (int result)
    {
        if (safe != nullptr && result != 0)
            safe->exportCollection (result == traktor);
    });
}

void LibraryPrefsPanel::exportCollection (bool traktor)
{
    const auto folder = juce::File::getSpecialLocation (juce::File::userMusicDirectory);
    const auto suggested = folder.getChildFile (traktor ? "collection.nml" : "FluidoDJ rekordbox.xml");

    chooser = std::make_unique<juce::FileChooser> (TRANS ("Export the collection"), suggested, traktor ? "*.nml" : "*.xml");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                              | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this, traktor] (const juce::FileChooser& fc)
    {
        auto file = fc.getResult();
        if (file == juce::File())
            return;

        if (! file.hasFileExtension (traktor ? "nml" : "xml"))
            file = file.withFileExtension (traktor ? "nml" : "xml");

        std::vector<CollectionExporter::Track> tracks;
        tracks.reserve (library.getTracks().size());

        for (const auto& info : library.getTracks())
            tracks.push_back ({ info, library.getHotcues (info.file) });

        const auto written = CollectionExporter::write (tracks, traktor ? CollectionExporter::Format::traktor
                                                                        : CollectionExporter::Format::rekordbox, file);

        importMessage = written < 0 ? TRANS ("Could not write the file") + ": " + file.getFullPathName()
                                    : TRANS ("Collection exported:") + " " + juce::String (written) + " " + TRANS ("tracks")
                                          + " (" + file.getFileName() + ")";
        refresh();
    });
}

int LibraryPrefsPanel::getNumRows()
{
    return folders.size();
}

void LibraryPrefsPanel::paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool selected)
{
    if (selected)
        g.fillAll (Palette::deckA.withAlpha (0.35f));

    g.setColour (Palette::text);
    g.setFont (juce::FontOptions (14.0f));
    g.drawText (folders[row].getFullPathName(), 8, 0, width - 16, height, juce::Justification::centredLeft, true);
}

//== PreferencesWindow ===========================================================
namespace
{
    class PreferencesContent : public juce::TabbedComponent
    {
    public:
        PreferencesContent (AudioEngine& engine, KeyMap& keyMap, Settings& settings, Localisation& localisation, Library& library,
                            MidiController& midi)
            : juce::TabbedComponent (juce::TabbedButtonBar::TabsAtTop)
        {
            const auto background = Palette::panel;
            addTab (TRANS ("Audio"),    background, new AudioSetupPanel (engine), true);
            addTab (TRANS ("Keyboard"), background, new KeyboardPanel (keyMap), true);
            addTab (TRANS ("Controllers"), background, new ControllersPanel (midi), true);
            addTab (TRANS ("Sampler"),  background, new SamplerPanel (engine, settings), true);
            addTab (TRANS ("Library"),  background, new LibraryPrefsPanel (library), true);
            addTab (TRANS ("General"),  background, new GeneralPanel (settings, localisation), true);
            setSize (680, 600);
        }
    };

    juce::Component::SafePointer<juce::DialogWindow> openWindow;
}

void PreferencesWindow::show (AudioEngine& engine, KeyMap& keyMap, Settings& settings, Localisation& localisation, Library& library,
                              MidiController& midi)
{
    if (openWindow != nullptr)
    {
        openWindow->toFront (true);
        return;
    }

    juce::DialogWindow::LaunchOptions options;
    options.content.setOwned (new PreferencesContent (engine, keyMap, settings, localisation, library, midi));
    options.dialogTitle                  = TRANS ("Preferences");
    options.dialogBackgroundColour       = Palette::panel;
    options.escapeKeyTriggersCloseButton = true;
    options.useNativeTitleBar            = true;
    options.resizable                    = true;
    openWindow = options.launchAsync();
}

} // namespace bati
