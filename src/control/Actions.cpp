#include "control/Actions.h"

#include <array>

namespace bati
{

namespace
{
    using S = ActionScope;
    using K = ActionKind;

    const std::array<ActionInfo, numActions> actionTable { {
        { Action::playPause,        "deck.play",          "Play / Pause",              S::focusedDeck, K::trigger,    false },
        { Action::cue,              "deck.cue",           "Cue",                       S::focusedDeck, K::hold,       false },
        { Action::tempoDown,        "deck.tempoDown",     "Tempo down",                S::focusedDeck, K::continuous, true  },
        { Action::tempoUp,          "deck.tempoUp",       "Tempo up",                  S::focusedDeck, K::continuous, true  },
        { Action::nudgeDown,        "deck.nudgeDown",     "Nudge back",                S::focusedDeck, K::hold,       true  },
        { Action::nudgeUp,          "deck.nudgeUp",       "Nudge forward",             S::focusedDeck, K::hold,       true  },
        { Action::killLow,          "deck.killLow",       "Kill low",                  S::focusedDeck, K::trigger,    false },
        { Action::killMid,          "deck.killMid",       "Kill mid",                  S::focusedDeck, K::trigger,    false },
        { Action::killHigh,         "deck.killHigh",      "Kill high",                 S::focusedDeck, K::trigger,    false },
        { Action::headphoneCue,     "deck.headphoneCue",  "Headphone cue",             S::focusedDeck, K::trigger,    false },
        { Action::tempoRange,       "deck.tempoRange",    "Change tempo range",        S::focusedDeck, K::trigger,    false },

        { Action::toggleFocus,      "global.toggleFocus", "Switch focused deck",       S::global,      K::trigger,    false },
        { Action::crossfaderLeft,   "global.xfLeft",      "Crossfader left",           S::global,      K::continuous, false },
        { Action::crossfaderRight,  "global.xfRight",     "Crossfader right",          S::global,      K::continuous, false },
        { Action::crossfaderCentre, "global.xfCentre",    "Centre crossfader",         S::global,      K::trigger,    false },
        { Action::volumeADown,      "global.volADown",    "Volume A down",             S::global,      K::continuous, false },
        { Action::volumeAUp,        "global.volAUp",      "Volume A up",               S::global,      K::continuous, false },
        { Action::volumeBDown,      "global.volBDown",    "Volume B down",             S::global,      K::continuous, false },
        { Action::volumeBUp,        "global.volBUp",      "Volume B up",               S::global,      K::continuous, false },
        { Action::zoomIn,           "global.zoomIn",      "Zoom in",                   S::global,      K::trigger,    false },
        { Action::zoomOut,          "global.zoomOut",     "Zoom out",                  S::global,      K::trigger,    false },
        { Action::preferences,      "global.preferences", "Preferences",               S::global,      K::trigger,    false },
        { Action::libraryUp,        "library.up",         "Library: previous track",   S::global,      K::trigger,    false },
        { Action::libraryDown,      "library.down",       "Library: next track",       S::global,      K::trigger,    false },
        { Action::libraryLoad,      "library.load",       "Load selected track",       S::focusedDeck, K::trigger,    false },
        { Action::librarySearch,    "library.search",     "Search the library",        S::global,      K::trigger,    false },
        { Action::libraryMode,      "library.mode",       "Browser mode (large library)", S::global,      K::trigger,    false },
        { Action::syncToggle,       "deck.sync",          "Sync on/off",               S::focusedDeck, K::trigger,    false },
        { Action::setMaster,        "deck.master",        "Make master",               S::focusedDeck, K::trigger,    false },
        { Action::keyLockToggle,    "deck.keyLock",       "Key Lock on/off",           S::focusedDeck, K::trigger,    false },
        { Action::keyShiftDown,     "deck.keyDown",       "Key down one semitone",     S::focusedDeck, K::trigger,    false },
        { Action::keyShiftUp,       "deck.keyUp",         "Key up one semitone",       S::focusedDeck, K::trigger,    false },
        { Action::keySync,          "deck.keySync",       "Key Sync",                  S::focusedDeck, K::trigger,    false },
        { Action::hotcue1,          "deck.hotcue1",       "Hotcue 1",                  S::focusedDeck, K::trigger,    false },
        { Action::hotcue2,          "deck.hotcue2",       "Hotcue 2",                  S::focusedDeck, K::trigger,    false },
        { Action::hotcue3,          "deck.hotcue3",       "Hotcue 3",                  S::focusedDeck, K::trigger,    false },
        { Action::hotcue4,          "deck.hotcue4",       "Hotcue 4",                  S::focusedDeck, K::trigger,    false },
        { Action::hotcue5,          "deck.hotcue5",       "Hotcue 5",                  S::focusedDeck, K::trigger,    false },
        { Action::hotcue6,          "deck.hotcue6",       "Hotcue 6",                  S::focusedDeck, K::trigger,    false },
        { Action::hotcue7,          "deck.hotcue7",       "Hotcue 7",                  S::focusedDeck, K::trigger,    false },
        { Action::hotcue8,          "deck.hotcue8",       "Hotcue 8",                  S::focusedDeck, K::trigger,    false },
        { Action::deleteHotcue1,    "deck.deleteHotcue1", "Delete hotcue 1",           S::focusedDeck, K::trigger,    false },
        { Action::deleteHotcue2,    "deck.deleteHotcue2", "Delete hotcue 2",           S::focusedDeck, K::trigger,    false },
        { Action::deleteHotcue3,    "deck.deleteHotcue3", "Delete hotcue 3",           S::focusedDeck, K::trigger,    false },
        { Action::deleteHotcue4,    "deck.deleteHotcue4", "Delete hotcue 4",           S::focusedDeck, K::trigger,    false },
        { Action::deleteHotcue5,    "deck.deleteHotcue5", "Delete hotcue 5",           S::focusedDeck, K::trigger,    false },
        { Action::deleteHotcue6,    "deck.deleteHotcue6", "Delete hotcue 6",           S::focusedDeck, K::trigger,    false },
        { Action::deleteHotcue7,    "deck.deleteHotcue7", "Delete hotcue 7",           S::focusedDeck, K::trigger,    false },
        { Action::deleteHotcue8,    "deck.deleteHotcue8", "Delete hotcue 8",           S::focusedDeck, K::trigger,    false },
        { Action::loopToggle,       "deck.loop",          "Loop on/off",               S::focusedDeck, K::trigger,    false },
        { Action::loopHalve,        "deck.loopHalve",     "Halve loop size",           S::focusedDeck, K::trigger,    false },
        { Action::loopDouble,       "deck.loopDouble",    "Double loop size",          S::focusedDeck, K::trigger,    false },
        { Action::loopIn,           "deck.loopIn",        "Loop in",                   S::focusedDeck, K::trigger,    false },
        { Action::loopOut,          "deck.loopOut",       "Loop out",                  S::focusedDeck, K::trigger,    false },
        { Action::beatJumpBack,     "deck.jumpBack",      "Beatjump back",             S::focusedDeck, K::trigger,    false },
        { Action::beatJumpForward,  "deck.jumpForward",   "Beatjump forward",          S::focusedDeck, K::trigger,    false },
        { Action::quantizeToggle,   "global.quantize",    "Quantize on/off",           S::global,      K::trigger,    false },
        { Action::beatHere,         "deck.beatHere",      "Grid: beat here",           S::focusedDeck, K::trigger,    false },
        { Action::barHere,          "deck.barHere",       "Grid: bar here",            S::focusedDeck, K::trigger,    false },
        { Action::fxToggle,         "deck.fx",            "FX on/off",                 S::focusedDeck, K::trigger,    false },
        { Action::fxNext,           "deck.fxNext",        "Next effect",               S::focusedDeck, K::trigger,    false },
        { Action::fxWetDown,        "deck.fxWetDown",     "FX Dry/Wet down",           S::focusedDeck, K::continuous, false },
        { Action::fxWetUp,          "deck.fxWetUp",       "FX Dry/Wet up",             S::focusedDeck, K::continuous, false },
        { Action::fxAmountDown,     "deck.fxAmountDown",  "FX parameter down",         S::focusedDeck, K::continuous, false },
        { Action::fxAmountUp,       "deck.fxAmountUp",    "FX parameter up",           S::focusedDeck, K::continuous, false },
        { Action::recordToggle,     "global.record",      "Record on/off",             S::global,      K::trigger,    false },
        { Action::albumWallTakeOver, "global.albumWallTakeOver", "AlbumWall: Take Over", S::global,   K::trigger,    false },
        { Action::albumWallBack,    "global.albumWallBack", "Back to AlbumWall",       S::global,      K::trigger,    false },
        { Action::albumWallToggle,  "global.albumWallToggle", "AlbumWall: Take Over / Back", S::global, K::trigger,  false },
        { Action::samplerPad1,      "global.sampler1",    "Sampler 1",                 S::global,      K::trigger,    false },
        { Action::samplerPad2,      "global.sampler2",    "Sampler 2",                 S::global,      K::trigger,    false },
        { Action::samplerPad3,      "global.sampler3",    "Sampler 3",                 S::global,      K::trigger,    false },
        { Action::samplerPad4,      "global.sampler4",    "Sampler 4",                 S::global,      K::trigger,    false },
        { Action::samplerPad5,      "global.sampler5",    "Sampler 5",                 S::global,      K::trigger,    false },
        { Action::samplerPad6,      "global.sampler6",    "Sampler 6",                 S::global,      K::trigger,    false },
        { Action::samplerPad7,      "global.sampler7",    "Sampler 7",                 S::global,      K::trigger,    false },
        { Action::samplerPad8,      "global.sampler8",    "Sampler 8",                 S::global,      K::trigger,    false },
        { Action::libraryTreeUp,    "library.treeUp",     "Library tree: previous item", S::global,    K::trigger,    false },
        { Action::libraryTreeDown,  "library.treeDown",   "Library tree: next item",   S::global,      K::trigger,    false },
        { Action::libraryTreeOpen,  "library.treeOpen",   "Library tree: open folder", S::global,      K::trigger,    false },
        { Action::libraryTreeClose, "library.treeClose",  "Library tree: close folder", S::global,     K::trigger,    false },
        { Action::libraryTreeToggle, "library.treeToggle", "Library tree: open / close folder", S::global, K::trigger, false },
    } };
}

const ActionInfo& getActionInfo (Action action)
{
    const auto& info = actionTable[(size_t) action];
    jassert (info.action == action); // table must follow the enum order
    return info;
}

const ActionInfo* findActionById (const juce::String& id)
{
    for (const auto& info : actionTable)
        if (id == info.id)
            return &info;

    return nullptr;
}

} // namespace bati
