#include "control/KeyMap.h"

namespace bati
{

namespace
{
    int normaliseKeyCode (int keyCode)
    {
        if (keyCode > 0 && keyCode < 256)
            return (int) juce::CharacterFunctions::toLowerCase ((juce::juce_wchar) keyCode);
        return keyCode;
    }

    KeyBinding key (int code, bool ctrl = false, bool alt = false, bool shift = false)
    {
        return { normaliseKeyCode (code), ctrl, alt, shift };
    }

    constexpr const char* rootTag   = "KEYMAP";
    constexpr const char* entryTag  = "KEY";
}

//== KeyBinding ==================================================================
KeyBinding KeyBinding::fromKeyPress (const juce::KeyPress& press)
{
    const auto mods = press.getModifiers();
    return key (press.getKeyCode(), mods.isCtrlDown(), mods.isAltDown(), mods.isShiftDown());
}

juce::KeyPress KeyBinding::toKeyPress() const
{
    int flags = 0;
    if (ctrl)  flags |= juce::ModifierKeys::ctrlModifier;
    if (alt)   flags |= juce::ModifierKeys::altModifier;
    if (shift) flags |= juce::ModifierKeys::shiftModifier;
    return juce::KeyPress (keyCode, juce::ModifierKeys (flags), 0);
}

juce::String KeyBinding::getDescription() const
{
    if (! isValid())
        return {};

    juce::StringArray parts;
    if (ctrl)  parts.add ("Ctrl");
    if (alt)   parts.add ("Alt");
    if (shift) parts.add ("Shift");

    auto keyName = juce::KeyPress (keyCode).getTextDescription();

    // JUCE describes some keys by name; make the common ones readable.
    if (keyCode == ' ')
        keyName = "Space";
    else
        keyName = keyName.substring (0, 1).toUpperCase() + keyName.substring (1);

    parts.add (keyName);
    return parts.joinIntoString (" + ");
}

juce::String KeyBinding::toString() const
{
    return toKeyPress().getTextDescription();
}

KeyBinding KeyBinding::fromString (const juce::String& text)
{
    return fromKeyPress (juce::KeyPress::createFromDescription (text));
}

//== KeyMap ======================================================================
KeyMap::KeyMap()
    : bindings (getDefaultBindings())
{
}

std::array<KeyBinding, numActions> KeyMap::getDefaultBindings()
{
    std::array<KeyBinding, numActions> b {};
    const auto set = [&b] (Action a, KeyBinding k) { b[(size_t) a] = k; };

    set (Action::playPause,        key (juce::KeyPress::spaceKey));
    set (Action::cue,              key ('c'));
    set (Action::tempoDown,        key ('q'));
    set (Action::tempoUp,          key ('w'));
    set (Action::nudgeDown,        key ('e'));
    set (Action::nudgeUp,          key ('r'));
    set (Action::killLow,          key ('b'));
    set (Action::killMid,          key ('n'));
    set (Action::killHigh,         key ('m'));
    set (Action::headphoneCue,     key ('h'));

    set (Action::toggleFocus,      key (juce::KeyPress::tabKey));
    set (Action::crossfaderLeft,   key ('z'));
    set (Action::crossfaderRight,  key ('x'));
    set (Action::crossfaderCentre, key ('v'));
    set (Action::volumeADown,      key (juce::KeyPress::F1Key));
    set (Action::volumeAUp,        key (juce::KeyPress::F2Key));
    set (Action::volumeBDown,      key (juce::KeyPress::F3Key));
    set (Action::volumeBUp,        key (juce::KeyPress::F4Key));
    set (Action::zoomIn,           key ('=', true));
    set (Action::zoomOut,          key ('-', true));
    set (Action::preferences,      key (',', true));
    set (Action::libraryUp,        key (juce::KeyPress::upKey));
    set (Action::libraryDown,      key (juce::KeyPress::downKey));
    set (Action::libraryLoad,      key (juce::KeyPress::returnKey));
    set (Action::librarySearch,    key ('f', true));
    set (Action::fxToggle,         key ('f'));
    set (Action::fxNext,           key ('g'));
    set (Action::fxWetDown,        key ('a'));
    set (Action::fxWetUp,          key ('d'));
    set (Action::fxAmountDown,     key ('y'));
    set (Action::fxAmountUp,       key ('u'));
    set (Action::recordToggle,     key ('r', true));
    set (Action::libraryMode,      key (juce::KeyPress::F5Key));
    set (Action::libraryTreeUp,    key (juce::KeyPress::upKey, false, false, true));
    set (Action::libraryTreeDown,  key (juce::KeyPress::downKey, false, false, true));
    set (Action::libraryTreeOpen,  key (juce::KeyPress::rightKey, false, false, true));
    set (Action::libraryTreeClose, key (juce::KeyPress::leftKey, false, false, true));
    set (Action::syncToggle,       key ('s'));
    set (Action::setMaster,        key ('t'));
    set (Action::keyLockToggle,    key ('k'));
    set (Action::keyShiftDown,     key ('['));
    set (Action::keyShiftUp,       key (']'));
    set (Action::keySync,          key ('\''));
    set (Action::hotcue1,          key ('1'));
    set (Action::hotcue2,          key ('2'));
    set (Action::hotcue3,          key ('3'));
    set (Action::hotcue4,          key ('4'));
    set (Action::hotcue5,          key ('5'));
    set (Action::hotcue6,          key ('6'));
    set (Action::hotcue7,          key ('7'));
    set (Action::hotcue8,          key ('8'));
    set (Action::deleteHotcue1,    key ('1', false, false, true));
    set (Action::deleteHotcue2,    key ('2', false, false, true));
    set (Action::deleteHotcue3,    key ('3', false, false, true));
    set (Action::deleteHotcue4,    key ('4', false, false, true));
    set (Action::deleteHotcue5,    key ('5', false, false, true));
    set (Action::deleteHotcue6,    key ('6', false, false, true));
    set (Action::deleteHotcue7,    key ('7', false, false, true));
    set (Action::deleteHotcue8,    key ('8', false, false, true));
    set (Action::loopToggle,       key ('l'));
    set (Action::loopHalve,        key (','));
    set (Action::loopDouble,       key ('.'));
    set (Action::loopIn,           key ('i'));
    set (Action::loopOut,          key ('o'));
    set (Action::beatJumpBack,     key (juce::KeyPress::leftKey));
    set (Action::beatJumpForward,  key (juce::KeyPress::rightKey));
    return b;
}

void KeyMap::resetToDefaults()
{
    bindings = getDefaultBindings();
    sendChangeMessage();
}

std::optional<Action> KeyMap::setBinding (Action action, KeyBinding binding)
{
    binding.keyCode = normaliseKeyCode (binding.keyCode);

    std::optional<Action> previousOwner;

    if (binding.isValid())
    {
        for (int i = 0; i < numActions; ++i)
        {
            if (i != (int) action && bindings[(size_t) i] == binding)
            {
                previousOwner = (Action) i;
                bindings[(size_t) i] = {};
            }
        }
    }

    bindings[(size_t) action] = binding;
    sendChangeMessage();
    return previousOwner;
}

void KeyMap::clearBinding (Action action)
{
    bindings[(size_t) action] = {};
    sendChangeMessage();
}

std::optional<Action> KeyMap::findExact (const KeyBinding& binding) const
{
    for (int i = 0; i < numActions; ++i)
        if (bindings[(size_t) i].isValid() && bindings[(size_t) i] == binding)
            return (Action) i;

    return std::nullopt;
}

std::optional<Action> KeyMap::findAction (const KeyBinding& binding, bool& isFine) const
{
    isFine = false;

    if (auto exact = findExact (binding))
        return exact;

    if (binding.shift)
    {
        if (auto unshifted = findExact (binding.withoutShift()))
        {
            if (getActionInfo (*unshifted).supportsFine)
            {
                isFine = true;
                return unshifted;
            }
        }
    }

    return std::nullopt;
}

std::unique_ptr<juce::XmlElement> KeyMap::toXml() const
{
    auto root = std::make_unique<juce::XmlElement> (rootTag);
    root->setAttribute ("version", 1);

    for (int i = 0; i < numActions; ++i)
    {
        auto* entry = root->createNewChildElement (entryTag);
        entry->setAttribute ("action", getActionInfo ((Action) i).id);
        entry->setAttribute ("key", bindings[(size_t) i].isValid() ? bindings[(size_t) i].toString() : juce::String());
    }

    return root;
}

bool KeyMap::loadFromXml (const juce::XmlElement& xml)
{
    if (! xml.hasTagName (rootTag))
        return false;

    std::array<KeyBinding, numActions> loaded {};
    std::array<bool, numActions> present {};

    for (auto* entry : xml.getChildWithTagNameIterator (entryTag))
    {
        if (const auto* info = findActionById (entry->getStringAttribute ("action")))
        {
            present[(size_t) info->action] = true;

            if (const auto text = entry->getStringAttribute ("key"); text.isNotEmpty())
                loaded[(size_t) info->action] = KeyBinding::fromString (text);
        }
    }

    // Actions added in newer versions are not in older files: give them their
    // default key, unless the user already uses that key for something else.
    const auto defaults = getDefaultBindings();

    for (int i = 0; i < numActions; ++i)
    {
        if (present[(size_t) i] || ! defaults[(size_t) i].isValid())
            continue;

        const auto inUse = std::any_of (loaded.begin(), loaded.end(),
                                        [&] (const KeyBinding& b) { return b == defaults[(size_t) i]; });
        if (! inUse)
            loaded[(size_t) i] = defaults[(size_t) i];
    }

    bindings = loaded;
    sendChangeMessage();
    return true;
}

} // namespace bati
