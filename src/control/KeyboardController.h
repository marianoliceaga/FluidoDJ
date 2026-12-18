#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "audio/AudioEngine.h"
#include "control/DeckFocus.h"
#include "control/KeyMap.h"
#include "ui/WaveformViews.h"

#include <functional>
#include <vector>

namespace bati
{

/** Turns key presses into actions on the decks and mixer.

    - trigger actions run once per press (auto-repeat is ignored);
    - hold actions start on press and stop on release (cue preview, nudge);
    - continuous actions do one small step on a tap and, if the key stays down,
      move smoothly and faster the longer it is held.
*/
class KeyboardController : private juce::Timer
{
public:
    KeyboardController (AudioEngine&, DeckFocus&, WaveformZoom&, KeyMap&);
    ~KeyboardController() override;

    std::function<void()> onOpenPreferences;
    std::function<void (int delta)> onLibraryMove;
    std::function<void (int delta)> onLibraryTreeMove;   // rows in the library tree
    std::function<void (int open)> onLibraryTreeOpen;    // 1 = open, 0 = close, -1 = toggle
    std::function<void (int deck)> onLibraryLoad;
    std::function<void()> onLibrarySearch, onToggleLibraryMode, onToggleRecording;
    std::function<void()> onAlbumWallTakeOver, onAlbumWallBack, onAlbumWallToggle;

    /** Returns true if the key was used. */
    bool keyPressed (const juce::KeyPress&);

    /** Call when any key goes up or down: ends hold/continuous actions whose key is up. */
    bool keyStateChanged();

    /** A MIDI button: down starts the action (or triggers it), up ends hold and
        continuous actions. deck < 0 on a deck action means the focused deck. */
    void midiButton (Action, int deck, bool down);

    /** Resolves a deck action's deck: < 0 means the focused deck. */
    int resolveDeck (int deck) const { return deck < 0 ? focus.get() : deck; }

    /** Called with every action a key triggers (MIDI learn picks keyboard actions). */
    std::function<bool (Action, int deck)> onActionKey;

    /** Ends everything that is held (e.g. when the window loses focus). */
    void releaseAll();

    //== Step sizes (also used by tests) ==========================================
    static constexpr double tempoStep = 0.001, tempoFineStep = 0.0001;        // 0.1 % / 0.01 %
    static constexpr double tempoRate = 0.01,  tempoFineRate = 0.001;         // per second
    static constexpr double crossfaderStep = 0.05, crossfaderRate = 1.0;      // range -1..1
    static constexpr double volumeStep = 0.02, volumeRate = 0.5;              // range 0..1
    static constexpr double nudgeAmount = 0.03, nudgeFineAmount = 0.01;
    static constexpr double repeatDelaySeconds = 0.25; // before continuous movement starts

private:
    struct Held
    {
        Action action;
        int keyCode;      // -1 = held by a MIDI button
        int deck;
        bool fine;
        double startMs, lastMs;
    };

    void timerCallback() override;
    void trigger (Action, int deck);
    void begin (const Held&);
    void end (const Held&);
    /** Moves a continuous control by `amount` steps of its unit (1 = one tap). */
    void step (const Held&, double amount);

    AudioEngine& engine;
    DeckFocus& focus;
    WaveformZoom& zoom;
    KeyMap& keyMap;

    std::vector<Held> held;
};

} // namespace bati
