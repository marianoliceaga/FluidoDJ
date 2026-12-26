#include "control/KeyboardController.h"

namespace bati
{

namespace
{
    double nowMs() { return juce::Time::getMillisecondCounterHiRes(); }

    void toggle (std::atomic<bool>& value) { value = ! value.load(); }

    void nudgeAtomic (std::atomic<float>& value, double delta, float min, float max)
    {
        value = juce::jlimit (min, max, (float) (value.load() + delta));
    }
}

KeyboardController::KeyboardController (AudioEngine& e, DeckFocus& f, WaveformZoom& z, KeyMap& k)
    : engine (e), focus (f), zoom (z), keyMap (k)
{
}

KeyboardController::~KeyboardController()
{
    releaseAll();
}

bool KeyboardController::keyPressed (const juce::KeyPress& key)
{
    bool fine = false;
    const auto action = keyMap.findAction (KeyBinding::fromKeyPress (key), fine);

    if (! action.has_value())
        return false;

    const auto& info = getActionInfo (*action);
    const auto deck = info.scope == ActionScope::focusedDeck ? focus.get() : -1;

    // MIDI learn takes the key instead of running the action.
    if (onActionKey != nullptr && onActionKey (*action, deck))
        return true;

    if (info.kind == ActionKind::trigger)
    {
        trigger (*action, deck);
        return true;
    }

    // Windows auto-repeats held keys: only the first press counts.
    for (const auto& h : held)
        if (h.action == *action)
            return true;

    const auto now = nowMs();
    held.push_back ({ *action, key.getKeyCode(), deck, fine, now, now });
    begin (held.back());

    if (! isTimerRunning())
        startTimerHz (60);

    return true;
}

bool KeyboardController::keyStateChanged()
{
    const auto hadHeld = ! held.empty();

    for (auto it = held.begin(); it != held.end();)
    {
        if (it->keyCode >= 0 && ! juce::KeyPress::isKeyCurrentlyDown (it->keyCode))
        {
            end (*it);
            it = held.erase (it);
        }
        else
        {
            ++it;
        }
    }

    return hadHeld;
}

void KeyboardController::releaseAll()
{
    for (const auto& h : held)
        end (h);

    held.clear();
    stopTimer();
}

void KeyboardController::midiButton (Action action, int deck, bool down)
{
    const auto& info = getActionInfo (action);

    if (info.scope == ActionScope::focusedDeck && deck < 0)
        deck = focus.get();

    if (info.kind == ActionKind::trigger)
    {
        if (down)
            trigger (action, deck);
        return;
    }

    for (auto it = held.begin(); it != held.end(); ++it)
    {
        if (it->action == action && it->deck == deck && it->keyCode < 0)
        {
            if (! down)
            {
                end (*it);
                held.erase (it);
            }
            return;
        }
    }

    if (! down)
        return;

    const auto now = nowMs();
    held.push_back ({ action, -1, deck, false, now, now });
    begin (held.back());

    if (! isTimerRunning())
        startTimerHz (60);
}

void KeyboardController::timerCallback()
{
    // Missed key-up events (e.g. focus moved to another app) must not leave things held.
    // (MIDI buttons keep working in the background.)
    if (! juce::Process::isForegroundProcess())
    {
        for (auto it = held.begin(); it != held.end();)
        {
            if (it->keyCode >= 0)
            {
                end (*it);
                it = held.erase (it);
            }
            else
            {
                ++it;
            }
        }
    }

    keyStateChanged();

    const auto now = nowMs();

    for (auto& h : held)
    {
        if (getActionInfo (h.action).kind == ActionKind::continuous)
        {
            const auto heldSeconds = (now - h.startMs) * 0.001;

            if (heldSeconds > repeatDelaySeconds)
            {
                // Speed ramps from 1x to 3x over 1.5 s of holding.
                const auto ramp = juce::jmin (1.0, (heldSeconds - repeatDelaySeconds) / 1.5);
                const auto seconds = (now - h.lastMs) * 0.001;
                step (h, -seconds * (1.0 + 2.0 * ramp)); // negative = "per second" mode
            }
        }

        h.lastMs = now;
    }

    if (held.empty())
        stopTimer();
}

void KeyboardController::trigger (Action action, int deckIndex)
{
    auto& master = engine.getMaster();

    // Hotcues 1-8 and their delete actions are consecutive in the enum.
    if (action >= Action::hotcue1 && action <= Action::hotcue8)
    {
        engine.getDeck (deckIndex).triggerHotcue ((int) action - (int) Action::hotcue1, engine.isQuantizeOn());
        return;
    }

    if (action >= Action::deleteHotcue1 && action <= Action::deleteHotcue8)
    {
        engine.getDeck (deckIndex).deleteHotcue ((int) action - (int) Action::deleteHotcue1);
        return;
    }

    if (action >= Action::samplerPad1 && action <= Action::samplerPad8)
    {
        engine.getSampler().trigger ((int) action - (int) Action::samplerPad1);
        return;
    }

    switch (action)
    {
        case Action::playPause:        engine.getDeck (deckIndex).togglePlay(); break;
        case Action::killLow:          toggle (engine.getChannel (deckIndex).killLow); break;
        case Action::killMid:          toggle (engine.getChannel (deckIndex).killMid); break;
        case Action::killHigh:         toggle (engine.getChannel (deckIndex).killHigh); break;
        case Action::headphoneCue:     toggle (engine.getChannel (deckIndex).cue); break;
        case Action::tempoRange:       engine.getDeck (deckIndex).cycleTempoRange(); break;
        case Action::toggleFocus:      focus.toggle(); break;
        case Action::crossfaderCentre: master.crossfader = 0.0f; break;
        case Action::zoomIn:           zoom.zoomIn(); break;
        case Action::zoomOut:          zoom.zoomOut(); break;
        case Action::preferences:      if (onOpenPreferences != nullptr) onOpenPreferences(); break;
        case Action::libraryUp:        if (onLibraryMove != nullptr) onLibraryMove (-1); break;
        case Action::libraryDown:      if (onLibraryMove != nullptr) onLibraryMove (1); break;
        case Action::libraryLoad:      if (onLibraryLoad != nullptr) onLibraryLoad (deckIndex); break;
        case Action::libraryTreeUp:    if (onLibraryTreeMove != nullptr) onLibraryTreeMove (-1); break;
        case Action::libraryTreeDown:  if (onLibraryTreeMove != nullptr) onLibraryTreeMove (1); break;
        case Action::libraryTreeOpen:  if (onLibraryTreeOpen != nullptr) onLibraryTreeOpen (1); break;
        case Action::libraryTreeClose: if (onLibraryTreeOpen != nullptr) onLibraryTreeOpen (0); break;
        case Action::libraryTreeToggle: if (onLibraryTreeOpen != nullptr) onLibraryTreeOpen (-1); break;
        case Action::librarySearch:    if (onLibrarySearch != nullptr) onLibrarySearch(); break;
        case Action::recordToggle:     if (onToggleRecording != nullptr) onToggleRecording(); break;
        case Action::albumWallTakeOver: if (onAlbumWallTakeOver != nullptr) onAlbumWallTakeOver(); break;
        case Action::albumWallBack:    if (onAlbumWallBack != nullptr) onAlbumWallBack(); break;
        case Action::albumWallToggle:  if (onAlbumWallToggle != nullptr) onAlbumWallToggle(); break;
        case Action::fxToggle:
        {
            auto& fx = engine.getFxUnit (deckIndex);
            fx.on = ! fx.on.load();
            engine.getDeck (deckIndex).sendChangeMessage();
            break;
        }
        case Action::fxNext:
        {
            auto& fx = engine.getFxUnit (deckIndex);
            engine.setFxType (deckIndex, (fx.type.load() + 1) % DeckFx::numTypes);
            engine.getDeck (deckIndex).sendChangeMessage();
            break;
        }
        case Action::libraryMode:      if (onToggleLibraryMode != nullptr) onToggleLibraryMode(); break;
        case Action::syncToggle:       engine.setSync (deckIndex, ! engine.getDeck (deckIndex).isSynced()); break;
        case Action::setMaster:        engine.setMasterDeck (deckIndex); break;
        case Action::keyLockToggle:    engine.getDeck (deckIndex).setKeyLock (! engine.getDeck (deckIndex).isKeyLocked()); break;
        case Action::keyShiftDown:     engine.getDeck (deckIndex).setKeyShift (engine.getDeck (deckIndex).getKeyShift() - 1); break;
        case Action::keyShiftUp:       engine.getDeck (deckIndex).setKeyShift (engine.getDeck (deckIndex).getKeyShift() + 1); break;
        case Action::keySync:          engine.keySync (deckIndex); break;
        case Action::loopToggle:       engine.getDeck (deckIndex).toggleAutoLoop (engine.isQuantizeOn()); break;
        case Action::loopHalve:        engine.getDeck (deckIndex).halveLoop(); break;
        case Action::loopDouble:       engine.getDeck (deckIndex).doubleLoop(); break;
        case Action::loopIn:           engine.getDeck (deckIndex).setLoopIn (engine.isQuantizeOn()); break;
        case Action::loopOut:          engine.getDeck (deckIndex).setLoopOut (engine.isQuantizeOn()); break;
        case Action::beatJumpBack:     engine.getDeck (deckIndex).beatJump (-1); break;
        case Action::beatJumpForward:  engine.getDeck (deckIndex).beatJump (1); break;
        case Action::quantizeToggle:   engine.setQuantize (! engine.isQuantizeOn()); break;
        case Action::beatHere:         engine.getDeck (deckIndex).setBeatHere(); break;
        case Action::barHere:          engine.getDeck (deckIndex).setBarHere(); break;
        default:                       break;
    }
}

void KeyboardController::begin (const Held& h)
{
    switch (h.action)
    {
        case Action::cue:       engine.getDeck (h.deck).cuePressed(); break;
        case Action::nudgeDown: engine.getDeck (h.deck).setNudge (-(h.fine ? nudgeFineAmount : nudgeAmount)); break;
        case Action::nudgeUp:   engine.getDeck (h.deck).setNudge (h.fine ? nudgeFineAmount : nudgeAmount); break;
        default:
            if (getActionInfo (h.action).kind == ActionKind::continuous)
                step (h, 1.0); // a tap = one step
            break;
    }
}

void KeyboardController::end (const Held& h)
{
    switch (h.action)
    {
        case Action::cue:       engine.getDeck (h.deck).cueReleased(); break;
        case Action::nudgeDown:
        case Action::nudgeUp:   engine.getDeck (h.deck).setNudge (0.0); break;
        default:                break;
    }
}

void KeyboardController::step (const Held& h, double amount)
{
    // amount > 0: number of taps. amount < 0: -seconds of continuous movement.
    const auto taps = amount > 0.0;
    const auto size = std::abs (amount);
    auto& master = engine.getMaster();

    const auto delta = [&] (double tapStep, double ratePerSecond) { return (taps ? tapStep : ratePerSecond) * size; };

    switch (h.action)
    {
        case Action::tempoDown:
        case Action::tempoUp:
        {
            auto& deck = engine.getDeck (h.deck);
            const auto d = h.fine ? delta (tempoFineStep, tempoFineRate) : delta (tempoStep, tempoRate);
            deck.setTempo (deck.getTempo() + (h.action == Action::tempoUp ? d : -d));
            break;
        }

        case Action::crossfaderLeft:  nudgeAtomic (master.crossfader, -delta (crossfaderStep, crossfaderRate), -1.0f, 1.0f); break;
        case Action::crossfaderRight: nudgeAtomic (master.crossfader,  delta (crossfaderStep, crossfaderRate), -1.0f, 1.0f); break;
        case Action::volumeADown:     nudgeAtomic (engine.getChannel (0).volume, -delta (volumeStep, volumeRate), 0.0f, 1.0f); break;
        case Action::volumeAUp:       nudgeAtomic (engine.getChannel (0).volume,  delta (volumeStep, volumeRate), 0.0f, 1.0f); break;
        case Action::volumeBDown:     nudgeAtomic (engine.getChannel (1).volume, -delta (volumeStep, volumeRate), 0.0f, 1.0f); break;
        case Action::volumeBUp:       nudgeAtomic (engine.getChannel (1).volume,  delta (volumeStep, volumeRate), 0.0f, 1.0f); break;
        case Action::fxWetDown:       nudgeAtomic (engine.getFxUnit (h.deck).dryWet, -delta (volumeStep, volumeRate), 0.0f, 1.0f); break;
        case Action::fxWetUp:         nudgeAtomic (engine.getFxUnit (h.deck).dryWet,  delta (volumeStep, volumeRate), 0.0f, 1.0f); break;
        case Action::fxAmountDown:    nudgeAtomic (engine.getFxUnit (h.deck).amount, -delta (volumeStep, volumeRate), 0.0f, 1.0f); break;
        case Action::fxAmountUp:      nudgeAtomic (engine.getFxUnit (h.deck).amount,  delta (volumeStep, volumeRate), 0.0f, 1.0f); break;
        default: break;
    }
}

} // namespace bati
