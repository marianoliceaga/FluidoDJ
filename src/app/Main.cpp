#include <juce_gui_basics/juce_gui_basics.h>

#include "app/Licence.h"
#include "app/Settings.h"
#include "audio/PlaybackGate.h"
#include "audio/AudioEngine.h"
#include "i18n/Localisation.h"
#include "analysis/AnalysisQueue.h"
#include "genre/ClapGenre.h"
#include "library/Database.h"
#include "library/History.h"
#include "library/Library.h"
#include "library/PlayTracker.h"
#include "streaming/StreamingService.h"
#include "ui/BatiLookAndFeel.h"
#include "ui/LicenceWindow.h"
#include "ui/MainComponent.h"

namespace bati
{

class MainWindow : public juce::DocumentWindow
{
public:
    MainWindow (const juce::String& name, Settings& s, Localisation& localisation, AudioEngine& engine,
                Library& library, History& history, AnalysisQueue& analysis, StreamingService& streaming,
                Licence& licence)
        : juce::DocumentWindow (name, Palette::background, juce::DocumentWindow::allButtons),
          settings (s)
    {
        // The saved window position is in scaled coordinates: set the scale first.
        juce::Desktop::getInstance().setGlobalScaleFactor ((float) settings.getInterfaceScale());

        setUsingNativeTitleBar (true);
        setContentOwned (new MainComponent (settings, localisation, engine, library, history, analysis, streaming, licence), true);
        setResizable (true, true);
        setResizeLimits (minWidth, minHeight, 10000, 10000);

        if (! restoreSavedBounds())
            placeOnPrimaryDisplay();

        fitToScreen();

        setVisible (true);
        focusContent();
        updateScaleForScreen();

        // Some components only finish setting up after the first message loop pass.
        juce::Component::SafePointer<MainWindow> safeThis (this);
        juce::MessageManager::callAsync ([safeThis] { if (safeThis != nullptr) safeThis->focusContent(); });
    }

    /** Whenever the window becomes active, the keyboard goes back to the decks
        (unless the library search box is being used). */
    void activeWindowStatusChanged() override
    {
        juce::DocumentWindow::activeWindowStatusChanged();

        if (isActiveWindow())
            focusContent();
    }

    void focusContent()
    {
        auto* content = getContentComponent();
        auto* focused = juce::Component::getCurrentlyFocusedComponent();

        if (content == nullptr || dynamic_cast<juce::TextEditor*> (focused) != nullptr)
            return;

        if (focused != content)
            content->grabKeyboardFocus();
    }

    ~MainWindow() override
    {
        settings.setWindowState (getWindowStateAsString());
        settings.setInterfaceScale (juce::Desktop::getInstance().getGlobalScaleFactor());
    }

    /** Moving the window to another screen may change the interface scale. */
    void moved() override
    {
        juce::DocumentWindow::moved();

        if (! scaleCheckPending && isShowing())
        {
            scaleCheckPending = true;
            juce::Component::SafePointer<MainWindow> safeThis (this);
            juce::Timer::callAfterDelay (400, [safeThis]
            {
                if (safeThis != nullptr)
                {
                    safeThis->scaleCheckPending = false;
                    safeThis->updateScaleForScreen();
                }
            });
        }
    }

    /** The interface scale for a screen: 100 % up to about 1600 x 900 usable pixels
        (notebooks), growing with bigger screens so controls don't get tiny. */
    static float scaleForScreen (juce::Rectangle<float> usableArea)
    {
        const auto fit = juce::jmin (usableArea.getWidth() / 1600.0f, usableArea.getHeight() / 900.0f);
        return juce::jlimit (1.0f, 2.0f, std::floor (fit * 20.0f) / 20.0f);
    }

    void updateScaleForScreen()
    {
        auto& desktop = juce::Desktop::getInstance();
        const auto* display = desktop.getDisplays().getDisplayForRect (getScreenBounds());

        if (display == nullptr)
            return;

        // The display's area already includes the current scale: take it out.
        const auto current = desktop.getGlobalScaleFactor();
        const auto wanted = scaleForScreen (display->userBounds.toFloat() * current);

        if (std::abs (wanted - current) > 0.01f)
        {
            // The window keeps its place and size on screen; only its contents rescale.
            desktop.setGlobalScaleFactor (wanted);
            settings.setInterfaceScale (wanted);
            settings.setWindowState (getWindowStateAsString());
        }
    }

    void closeButtonPressed() override
    {
        juce::JUCEApplication::getInstance()->systemRequestedQuit();
    }

private:
    static constexpr int minWidth = 1180, minHeight = 620;
    bool scaleCheckPending = false;
    static constexpr int preferredWidth = 1440, preferredHeight = 900;

    /** Restores the last position if its title bar is still on a connected screen. */
    bool restoreSavedBounds()
    {
        const auto state = settings.getWindowState();

        if (state.isEmpty() || ! restoreWindowStateFromString (state))
            return false;

        if (isFullScreen())
            return true;

        const auto titleBar = getBounds().removeFromTop (30).reduced (60, 0);

        for (const auto& display : juce::Desktop::getInstance().getDisplays().displays)
            if (display.userBounds.toNearestInt().intersects (titleBar))
                return true;

        return false;
    }

    /** A window that is not maximised never hangs over the edge of its screen. */
    void fitToScreen()
    {
        if (isFullScreen())
            return;

        if (const auto* display = juce::Desktop::getInstance().getDisplays().getDisplayForRect (getBounds()))
        {
            // Leave room for the native frame around the content.
            const auto area = display->userBounds.toNearestInt().reduced (8, 0).withTrimmedTop (32).withTrimmedBottom (8);
            setBounds (getBounds().constrainedWithin (area));
        }
    }

    /** Fits the window inside the primary screen's usable area (leaving room for the
        native frame) and centres it there. */
    void placeOnPrimaryDisplay()
    {
        auto area = juce::Rectangle<int> (0, 0, preferredWidth, preferredHeight);

        if (const auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
            area = display->userBounds.toNearestInt().reduced (20, 0).withTrimmedTop (40).withTrimmedBottom (20);

        const auto width  = juce::jlimit (minWidth, preferredWidth, area.getWidth());
        const auto height = juce::jlimit (minHeight, preferredHeight, area.getHeight());
        setBounds (area.withSizeKeepingCentre (width, height));
    }

    Settings& settings;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainWindow)
};

class FluidoDJApplication : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override    { return JUCE_APPLICATION_NAME_STRING; }
    const juce::String getApplicationVersion() override { return JUCE_APPLICATION_VERSION_STRING; }
    bool moreThanOneInstanceAllowed() override          { return false; }

    void initialise (const juce::String&) override
    {
        settings = std::make_unique<Settings>();
        localisation.setLanguage (settings->getLanguage());

        // Trial and licence: 140 hours of playback; when over, the app opens but nothing
        // new starts playing.
        licence = std::make_unique<Licence> (*settings);
        PlaybackGate::setOnBlocked ([this] { if (licence != nullptr) LicenceWindow::show (*licence); });
        licenceWatcher.onChange = [this]
        {
            if (licence->getState() == Licence::State::expired && ! expiredShown)
            {
                expiredShown = true;
                LicenceWindow::show (*licence);
            }
            else if (licence->takeDueNotice() != 0)
            {
                LicenceWindow::show (*licence);
            }
        };
        licence->addChangeListener (&licenceWatcher);

        audioEngine = std::make_unique<AudioEngine> (*settings);
        audioEngine->start();
        licence->setPlaybackProbe ([e = audioEngine.get()] { return e->isAnythingPlaying(); });

        database = std::make_unique<Database> (Settings::getDataFolder().getChildFile ("library.db").getFullPathName());
        library  = std::make_unique<Library> (*database);
        history  = std::make_unique<History> (*database);
        history->beginSession();
        playTracker = std::make_unique<PlayTracker> (*audioEngine, *history);
        analysis = std::make_unique<AnalysisQueue> (*library, *audioEngine);
        genreMemory = std::make_unique<genre::GenreMemory> (*database, genre::clap::collectionVersion);
        analysis->setGenreMemory (genreMemory.get());
        analysis->setOnlineGenreLookup ([s = settings.get()] { return discogs::isAvailable() && s->getOnlineGenreLookup(); });
        streaming = std::make_unique<StreamingService> (*audioEngine);

        // Loaded tracks: use what the library knows; if the beat grid is missing,
        // analyse in the background so sync can align the beats.
        audioEngine->onTrackLoaded = [this] (int deckIndex)
        {
            const auto track = audioEngine->getDeck (deckIndex).getTrack();
            if (track == nullptr)
                return;

            auto& deck = audioEngine->getDeck (deckIndex);

            // Streamed tracks are temporary downloads: nothing is stored for them.
            if (! track->info.isStreamed())
            {
                if (const auto* known = library->findTrack (track->file))
                {
                    audioEngine->updateTrackInfo (track->file, known->bpm, known->key, known->firstBeat,
                                                  known->tempoMap);
                    deck.setMarks (known->phrases, known->vocals);
                }

                deck.setHotcues (library->getHotcues (track->file));
            }

            // A track with no genre gets one looked up even when its grid is known.
            if (! deck.hasBeatGrid())
                analysis->analyseLoaded (track);
            else if (track->info.genre.isEmpty())
            {
                const auto* known = track->info.isStreamed() ? nullptr : library->findTrack (track->file);
                if (known == nullptr || known->genre.isEmpty() || known->isGenreGuess())
                    analysis->findGenreOfLoaded (track);
            }

            if (deck.hasBeatGrid()) // without one, they come after the grid
                analysis->findMarksOfLoaded (track);
        };

        // Hotcues and grid edits are stored per file in the library.
        for (int d = 0; d < AudioEngine::numDecks; ++d)
        {
            auto& deck = audioEngine->getDeck (d);

            deck.onHotcuesChanged = [this, &deck]
            {
                if (const auto track = deck.getTrack(); track != nullptr && ! track->info.isStreamed())
                    library->setHotcues (track->file, deck.getHotcues());
            };

            deck.onPhrasesEdited = [this, &deck]
            {
                if (const auto track = deck.getTrack(); track != nullptr && ! track->info.isStreamed())
                {
                    library->applyMarks (track->file, track->info.phrases, {});
                    analysis->savePhrases (track->file, track->info.phrases); // and in the file's tags
                    audioEngine->updateTrackMarks (track->file, track->info.phrases, {}); // the other deck
                }
            };

            deck.onGridChanged = [this, &deck]
            {
                if (const auto track = deck.getTrack(); track != nullptr && ! track->info.isStreamed())
                {
                    const auto* known = library->findTrack (track->file);
                    const auto bpmChanged = known != nullptr && std::abs (known->bpm - track->info.bpm) > 0.005;
                    library->applyAnalysis (track->file, bpmChanged ? track->info.bpm : 0.0, {}, track->info.firstBeat,
                                            track->info.tempoMap);
                    analysis->saveGrid (track->file, track->info, bpmChanged); // and in the file's tags
                }
            };
        }

        juce::LookAndFeel::setDefaultLookAndFeel (&lookAndFeel);
        mainWindow = std::make_unique<MainWindow> (getApplicationName(), *settings, localisation, *audioEngine,
                                                   *library, *history, *analysis, *streaming, *licence);
        library->rescan();
        licence->refresh();

        loadFilesFromCommandLine (getCommandLineParameterArray());
    }

    /** Files passed on the command line (or via "Open with") go to deck A, then B,
        skipping a deck that is playing. */
    void loadFilesFromCommandLine (const juce::StringArray& arguments)
    {
        int deck = 0;

        for (const auto& argument : arguments)
        {
            const juce::File file (argument.unquoted());

            if (! audioEngine->canLoad (file))
                continue;

            while (deck < AudioEngine::numDecks && ! audioEngine->canLoadOnto (deck))
                ++deck;

            if (deck < AudioEngine::numDecks)
                audioEngine->loadTrack (deck++, file);
        }
    }

    void shutdown() override
    {
        if (licence != nullptr)
            licence->setPlaybackProbe ({});
        mainWindow = nullptr;
        streaming = nullptr;
        analysis = nullptr;
        genreMemory = nullptr;
        playTracker = nullptr;
        history = nullptr;
        library = nullptr;
        database = nullptr;
        audioEngine = nullptr;
        PlaybackGate::setOnBlocked ({});
        if (licence != nullptr)
            licence->removeChangeListener (&licenceWatcher);
        licence = nullptr;
        juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
        juce::LocalisedStrings::setCurrentMappings (nullptr);
        settings = nullptr;
    }

    void systemRequestedQuit() override { quit(); }

private:
    BatiLookAndFeel lookAndFeel;
    Localisation localisation;
    std::unique_ptr<Settings> settings;
    std::unique_ptr<Licence> licence;

    struct Watcher : juce::ChangeListener
    {
        std::function<void()> onChange;
        void changeListenerCallback (juce::ChangeBroadcaster*) override { if (onChange) onChange(); }
    };
    Watcher licenceWatcher;
    bool expiredShown = false;
    std::unique_ptr<AudioEngine> audioEngine;
    std::unique_ptr<Database> database;
    std::unique_ptr<Library> library;
    std::unique_ptr<History> history;
    std::unique_ptr<PlayTracker> playTracker;
    std::unique_ptr<genre::GenreMemory> genreMemory;
    std::unique_ptr<AnalysisQueue> analysis;
    std::unique_ptr<StreamingService> streaming;
    std::unique_ptr<MainWindow> mainWindow;
};

} // namespace bati

START_JUCE_APPLICATION (bati::FluidoDJApplication)
