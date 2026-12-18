#pragma once

#include <juce_core/juce_core.h>

namespace bati
{

/** Everything that can be triggered from the keyboard. New stages add actions here. */
enum class Action
{
    // Deck with keyboard focus
    playPause,
    cue,
    tempoDown,
    tempoUp,
    nudgeDown,
    nudgeUp,
    killLow,
    killMid,
    killHigh,
    headphoneCue,
    tempoRange,

    // Global
    toggleFocus,
    crossfaderLeft,
    crossfaderRight,
    crossfaderCentre,
    volumeADown,
    volumeAUp,
    volumeBDown,
    volumeBUp,
    zoomIn,
    zoomOut,
    preferences,
    libraryUp,
    libraryDown,
    libraryLoad,
    librarySearch,
    libraryMode,
    syncToggle,
    setMaster,
    keyLockToggle,
    keyShiftDown,
    keyShiftUp,
    keySync,
    hotcue1, hotcue2, hotcue3, hotcue4, hotcue5, hotcue6, hotcue7, hotcue8,
    deleteHotcue1, deleteHotcue2, deleteHotcue3, deleteHotcue4,
    deleteHotcue5, deleteHotcue6, deleteHotcue7, deleteHotcue8,
    loopToggle,
    loopHalve,
    loopDouble,
    loopIn,
    loopOut,
    beatJumpBack,
    beatJumpForward,
    quantizeToggle,
    beatHere,
    barHere,
    fxToggle,
    fxNext,
    fxWetDown,
    fxWetUp,
    fxAmountDown,
    fxAmountUp,
    recordToggle,
    albumWallTakeOver,
    albumWallBack,
    albumWallToggle,
    samplerPad1, samplerPad2, samplerPad3, samplerPad4,
    samplerPad5, samplerPad6, samplerPad7, samplerPad8,
    libraryTreeUp,
    libraryTreeDown,
    libraryTreeOpen,
    libraryTreeClose,
    libraryTreeToggle,

    numActions
};

enum class ActionScope { focusedDeck, global };

enum class ActionKind
{
    trigger,    // once per key press
    hold,       // active while the key is held (cue preview, nudge)
    continuous  // moves a control while held, accelerating
};

struct ActionInfo
{
    Action action;
    const char* id;          // stable identifier used in keymap files
    const char* name;        // English, translated with TRANS() for display
    ActionScope scope;
    ActionKind kind;
    bool supportsFine;       // Shift + key = fine adjustment
};

const ActionInfo& getActionInfo (Action);
const ActionInfo* findActionById (const juce::String& id);

constexpr int numActions = (int) Action::numActions;

} // namespace bati
