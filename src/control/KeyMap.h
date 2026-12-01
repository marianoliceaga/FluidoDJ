#pragma once

#include <juce_events/juce_events.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "control/Actions.h"

#include <array>
#include <optional>

namespace bati
{

/** A key with Ctrl / Alt / Shift. Letters are stored lower-case. */
struct KeyBinding
{
    int keyCode = 0;
    bool ctrl = false, alt = false, shift = false;

    bool isValid() const { return keyCode != 0; }
    bool operator== (const KeyBinding&) const = default;

    static KeyBinding fromKeyPress (const juce::KeyPress&);
    juce::KeyPress toKeyPress() const;

    /** Human readable, e.g. "Ctrl + F". */
    juce::String getDescription() const;
    juce::String toString() const;
    static KeyBinding fromString (const juce::String&);

    KeyBinding withoutShift() const { auto copy = *this; copy.shift = false; return copy; }
};

/** Which key triggers each action (one key per action). Persisted as XML. */
class KeyMap : public juce::ChangeBroadcaster
{
public:
    /** Starts with the default keys. */
    KeyMap();

    static std::array<KeyBinding, numActions> getDefaultBindings();
    void resetToDefaults();

    KeyBinding getBinding (Action action) const { return bindings[(size_t) action]; }

    /** Assigns the key; returns the action that lost it, if it was already in use. */
    std::optional<Action> setBinding (Action, KeyBinding);
    void clearBinding (Action);

    /** Action for a key press. Shift + key also matches actions that support fine
        adjustment; isFine is then set. */
    std::optional<Action> findAction (const KeyBinding&, bool& isFine) const;
    std::optional<Action> findExact (const KeyBinding&) const;

    std::unique_ptr<juce::XmlElement> toXml() const;
    /** Unknown action ids are ignored; actions missing from the XML keep no key. */
    bool loadFromXml (const juce::XmlElement&);

private:
    std::array<KeyBinding, numActions> bindings {};
};

} // namespace bati
