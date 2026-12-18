#include "control/ControllerPresets.h"

#include "control/Actions.h"

#include <BinaryData.h>

#include <algorithm>
#include <cstring>

namespace bati
{

namespace
{
    int parseNumber (const juce::String& text)
    {
        const auto t = text.trim();
        if (t.startsWithIgnoreCase ("0x"))
            return t.substring (2).getHexValue32();
        return t.containsOnly ("0123456789") && t.isNotEmpty() ? t.getIntValue() : -1;
    }

    bool parseBool (const juce::String& text)
    {
        return text.equalsIgnoreCase ("yes") || text.equalsIgnoreCase ("true") || text == "1";
    }

    /** Value of an attribute for a deck: "1 5" -> "1" for deck 0, "5" for deck 1. */
    juce::String perDeck (const juce::XmlElement& e, const char* name, int deck)
    {
        auto parts = juce::StringArray::fromTokens (e.getStringAttribute (name), " ", "");
        parts.removeEmptyStrings();
        if (parts.isEmpty())
            return {};
        if (deck >= 0 && deck < parts.size())
            return parts[deck];
        return deck >= 0 && deck % 2 < parts.size() ? parts[deck % 2] : parts[0]; // decks 3/4 = decks 1/2
    }

    juce::String perDeckOrAll (const juce::XmlElement& e, const char* name, int deck)
    {
        return deck >= 0 ? perDeck (e, name, deck) : e.getStringAttribute (name);
    }

    juce::String deckLetter (int deck) { return deck >= 0 && deck % 2 == 1 ? "B" : "A"; }

    bool isGlobalTarget (const juce::String& id)
    {
        if (const auto* info = findActionById (id))
            return info->scope == ActionScope::global;

        return id.startsWith ("master.") || id == MidiSpecial::scroll || id == MidiSpecial::treeScroll || id == MidiSpecial::none
            || id.startsWith (MidiSpecial::setPrefix) || id.startsWith (MidiSpecial::cyclePrefix)
            || id.startsWith (MidiSpecial::holdPrefix);
    }

    bool isKnownTarget (const juce::String& id)
    {
        return findActionById (id) != nullptr || MidiParams::isParameter (id) || MidiSpecial::isSpecial (id);
    }

    /** One MAP element (with {n} already replaced) into a mapping. */
    void addMapping (ControllerPreset& preset, const juce::XmlElement& e, int channel, int deck,
                     juce::String targetText, const juce::String& when, int number, juce::StringArray& errors)
    {
        MidiMapping m;
        m.channel = channel;
        m.isNote = e.hasAttribute ("note");
        m.isPitchBend = parseBool (e.getStringAttribute ("pitch"));
        m.number = m.isPitchBend ? 0 : number;
        m.outputOnly = e.hasTagName ("LED");
        m.lsb = e.hasAttribute ("lsb") ? parseNumber (perDeckOrAll (e, "lsb", deck)) : -1;
        m.ticksPerTurn = e.getIntAttribute ("ticks", 0);
        m.ledNumber = e.hasAttribute ("led") ? parseNumber (perDeckOrAll (e, "led", deck)) : -1;
        m.ledChannel = e.hasAttribute ("ledch") ? parseNumber (perDeckOrAll (e, "ledch", deck)) : -1;
        m.ledOn = e.hasAttribute ("on") ? parseNumber (e.getStringAttribute ("on")) : 127;
        m.ledOff = e.hasAttribute ("off") ? parseNumber (e.getStringAttribute ("off")) : 0;
        m.ledMax = e.hasAttribute ("max") ? parseNumber (e.getStringAttribute ("max")) : 127;
        m.invert = parseBool (e.getStringAttribute ("invert"));
        m.when = when;

        targetText = targetText.replace ("{deck}", deckLetter (deck));

        auto target = MidiTarget::fromString (targetText);
        if (! targetText.containsChar ('@') && ! isGlobalTarget (target.id))
            target.deck = deck < 0 ? deck : deck % 2;
        if (e.getStringAttribute ("deck") == "fx")
            target.deck = MidiTarget::fxDecks;
        m.target = target;

        const auto mode = e.getStringAttribute ("mode");
        if (mode == "relative")         m.mode = MidiMapping::Mode::relative;
        else if (mode == "relative64")  m.mode = MidiMapping::Mode::relativeOffset;
        else if (mode == "incdec")      m.mode = MidiMapping::Mode::incDec;
        else if (mode == "absolute")    m.mode = MidiMapping::Mode::absolute;
        else if (mode == "button")      m.mode = MidiMapping::Mode::button;
        else m.mode = (! m.isNote && MidiParams::isParameter (target.id)) ? MidiMapping::Mode::absolute
                                                                           : MidiMapping::Mode::button;

        const auto where = preset.id + ": " + e.toString (juce::XmlElement::TextFormat().singleLine().withoutHeader());

        const auto inRange = [] (int v) { return v >= 0 && v <= 127; };

        if (channel < 1 || channel > 16 || ! inRange (m.number))
            errors.add (where + " - bad channel or number");
        else if (! inRange (m.ledOn) || ! inRange (m.ledOff) || ! inRange (m.ledMax)
                 || (e.hasAttribute ("led") && ! inRange (m.ledNumber))
                 || (e.hasAttribute ("lsb") && ! inRange (m.lsb))
                 || (e.hasAttribute ("ledch") && (m.ledChannel < 1 || m.ledChannel > 16)))
            errors.add (where + " - bad LED, lsb or channel value");
        else if ((target.id == MidiSpecial::vu || target.id == MidiSpecial::masterVu) && ! m.outputOnly)
            errors.add (where + " - level meters are LED elements");
        else if (! isKnownTarget (target.id))
            errors.add (where + " - unknown target " + target.id);
        else if ((target.id == MidiSpecial::jog || target.id == MidiSpecial::scroll || target.id == MidiSpecial::treeScroll)
                 && ! m.isRelative() && ! m.outputOnly)
            errors.add (where + " - needs a relative mode");
        else
            preset.mappings.push_back (m);
    }

    void addElement (ControllerPreset& preset, const juce::XmlElement& e, int channel, int deck, juce::StringArray& errors)
    {
        const auto numberText = perDeckOrAll (e, e.hasAttribute ("note") ? "note" : "cc", deck);
        const auto base = parseBool (e.getStringAttribute ("pitch")) ? 0 : parseNumber (numberText);
        const auto when = (deck >= 0 ? perDeck (e, "when", deck) : e.getStringAttribute ("when")).replace ("{deck}", deckLetter (deck));
        const auto target = e.getStringAttribute ("target");

        if (e.hasTagName ("MAP") || e.hasTagName ("LED"))
        {
            addMapping (preset, e, channel, deck, target, when, base, errors);
        }
        else if (e.hasTagName ("PADS"))
        {
            const auto count = e.getIntAttribute ("count", 0);
            const auto firstText = deck >= 0 ? perDeck (e, "first", deck) : e.getStringAttribute ("first");
            const auto first = firstText.isNotEmpty() ? firstText.getIntValue() : 1;

            for (int i = 0; i < count; ++i)
                addMapping (preset, e, channel, deck, target.replace ("{n}", juce::String (first + i)), when, base + i, errors);
        }
    }
}

//==============================================================================
juce::String ControllerPreset::normalise (const juce::String& name)
{
    return name.toLowerCase().retainCharacters ("abcdefghijklmnopqrstuvwxyz0123456789");
}

bool ControllerPreset::matches (const juce::String& deviceName) const
{
    const auto n = normalise (deviceName);

    for (const auto& m : match)
        if (m.isNotEmpty() && n.contains (m))
            return true;

    return false;
}

ControllerPreset ControllerPreset::fromXml (const juce::XmlElement& root, juce::StringArray& errors)
{
    ControllerPreset p;

    if (! root.hasTagName ("CONTROLLER"))
    {
        errors.add ("not a CONTROLLER element");
        return p;
    }

    p.id = root.getStringAttribute ("id");
    p.name = root.getStringAttribute ("name");
    p.source = root.getStringAttribute ("source");
    p.verified = parseBool (root.getStringAttribute ("verified"));
    p.player = root.getStringAttribute ("kind") == "player";
    p.twin = root.getStringAttribute ("twin");
    p.lacks = juce::StringArray::fromTokens (root.getStringAttribute ("lacks"), " ", "");
    p.lacks.removeEmptyStrings();

    for (const auto& m : juce::StringArray::fromTokens (root.getStringAttribute ("match"), "|", ""))
        if (normalise (m).isNotEmpty())
            p.match.add (normalise (m));

    p.hid = HidLayout::fromXml (root, errors);

    if (p.id.isEmpty() || p.name.isEmpty() || (p.match.isEmpty() && ! p.hid.isHid()))
    {
        errors.add ("controller needs id, name and match (or hid)");
        return {};
    }

    for (auto* init : root.getChildWithTagNameIterator ("INIT"))
    {
        juce::MemoryBlock bytes;
        for (const auto& b : juce::StringArray::fromTokens (init->getStringAttribute ("bytes"), " ", ""))
            if (b.isNotEmpty())
            {
                const auto byte = (juce::uint8) b.getHexValue32();
                bytes.append (&byte, 1);
            }

        if (bytes.isEmpty())
            errors.add (p.id + ": empty INIT");
        else
            p.init.push_back (juce::MidiMessage (bytes.getData(), (int) bytes.getSize()));
    }

    for (auto* v : root.getChildWithTagNameIterator ("VAR"))
    {
        Variable variable;
        variable.name = v->getStringAttribute ("name");
        variable.values = juce::StringArray::fromTokens (v->getStringAttribute ("values"), " ", "");
        variable.values.removeEmptyStrings();
        if (variable.name.isNotEmpty() && ! variable.values.isEmpty())
            p.variables.push_back (variable);
    }

    for (auto* group : root.getChildIterator())
    {
        if (group->hasTagName ("GLOBAL"))
        {
            const auto channel = group->getIntAttribute ("ch", 1);
            for (auto* e : group->getChildIterator())
                addElement (p, *e, channel, -1, errors);
        }
        else if (group->hasTagName ("DECKS"))
        {
            // Four-deck controllers list four channels: their decks 3 and 4 drive decks A and B.
            const auto layers = juce::jlimit (2, 4, juce::StringArray::fromTokens (group->getStringAttribute ("ch"), " ", "").size());
            for (int layer = 0; layer < layers; ++layer)
            {
                const auto channel = perDeck (*group, "ch", layer).getIntValue();
                for (auto* e : group->getChildIterator())
                    addElement (p, *e, channel, layer, errors);
            }
        }
    }

    return p;
}

//==============================================================================
ControllerState::ControllerState (const ControllerPreset* p)
    : preset (p)
{
    if (preset != nullptr)
        for (const auto& v : preset->variables)
            variables[v.name] = v.values[0];
}

bool ControllerState::conditionHolds (const juce::String& when) const
{
    // "padA=hotcue,shift=off": every condition must hold.
    for (const auto& condition : juce::StringArray::fromTokens (when, ",", ""))
    {
        if (condition.isEmpty())
            continue;

        const auto name = condition.upToFirstOccurrenceOf ("=", false, false);
        const auto value = condition.fromFirstOccurrenceOf ("=", false, false);
        const auto it = variables.find (name);
        if (it == variables.end() || it->second != value)
            return false;
    }

    return true;
}

bool ControllerState::applyVariableTarget (const juce::String& id, bool down)
{
    if (id.startsWith (MidiSpecial::holdPrefix))
    {
        // A SHIFT-style button: the value while held, the variable's first value once released.
        const auto rest = id.substring ((int) strlen (MidiSpecial::holdPrefix));
        const auto name = rest.upToFirstOccurrenceOf (".", false, false);

        if (down)
            variables[name] = rest.fromFirstOccurrenceOf (".", false, false);
        else if (preset != nullptr)
            for (const auto& v : preset->variables)
                if (v.name == name)
                    variables[name] = v.values[0];
        return true;
    }

    if (! down)
        return id.startsWith (MidiSpecial::setPrefix) || id.startsWith (MidiSpecial::cyclePrefix);

    if (id.startsWith (MidiSpecial::setPrefix))
    {
        const auto rest = id.substring ((int) strlen (MidiSpecial::setPrefix));
        variables[rest.upToFirstOccurrenceOf (".", false, false)] = rest.fromFirstOccurrenceOf (".", false, false);
        return true;
    }

    if (id.startsWith (MidiSpecial::cyclePrefix) && preset != nullptr)
    {
        const auto name = id.substring ((int) strlen (MidiSpecial::cyclePrefix));
        for (const auto& v : preset->variables)
        {
            if (v.name == name)
            {
                const auto index = v.values.indexOf (variables[name]);
                variables[name] = v.values[(index + 1) % v.values.size()];
            }
        }
        return true;
    }

    return false;
}

//==============================================================================
const std::vector<ControllerPreset>& ControllerPresets::getBuiltIn()
{
    static const std::vector<ControllerPreset> presets = []
    {
        std::vector<ControllerPreset> list;

        for (int i = 0; i < BinaryData::namedResourceListSize; ++i)
        {
            const juce::String file (BinaryData::originalFilenames[i]);
            if (! file.endsWithIgnoreCase (".controller.xml"))
                continue;

            int size = 0;
            const auto* data = BinaryData::getNamedResource (BinaryData::namedResourceList[i], size);
            const auto xml = juce::XmlDocument::parse (juce::String::fromUTF8 (data, size));
            if (xml == nullptr)
            {
                jassertfalse;
                continue;
            }

            juce::StringArray errors;
            auto preset = ControllerPreset::fromXml (*xml, errors);
            jassert (errors.isEmpty()); // tests list them
            if (preset.id.isNotEmpty())
                list.push_back (std::move (preset));
        }

        std::sort (list.begin(), list.end(), [] (const auto& a, const auto& b) { return a.name < b.name; });
        return list;
    }();

    return presets;
}

juce::String ControllerPresets::hidDeviceName (const ControllerPreset& p)
{
    return "HID: " + p.name;
}

const ControllerPreset* ControllerPresets::findForHid (int vendor, int product, int usagePage, int usage, int interfaceNumber)
{
    for (const auto& p : getBuiltIn())
        if (p.hid.answers (vendor, product, usagePage, usage, interfaceNumber))
            return &p;
    return nullptr;
}

const ControllerPreset* ControllerPresets::findFor (const juce::String& deviceName)
{
    // A HID controller goes by its preset's own name; HID presets never answer a MIDI name.
    if (deviceName.startsWith ("HID: "))
    {
        for (const auto& p : getBuiltIn())
            if (p.hid.isHid() && hidDeviceName (p) == deviceName)
                return &p;
        return nullptr;
    }

    // The longest matching fragment wins ("ddjflx4" over a shorter one).
    const ControllerPreset* best = nullptr;
    int bestLength = 0;
    const auto n = ControllerPreset::normalise (deviceName);

    for (const auto& p : getBuiltIn())
        for (const auto& m : p.hid.isHid() ? juce::StringArray() : p.match)
            if (n.contains (m) && m.length() > bestLength)
            {
                best = &p;
                bestLength = m.length();
            }

    return best;
}

std::vector<const MidiMapping*> ControllerPresets::resolve (const MidiMap& user, const ControllerState* builtIn,
                                                            const juce::String& device, const juce::MidiMessage& message)
{
    auto found = user.findForMessage (device, message);
    if (! found.empty() || builtIn == nullptr || builtIn->preset == nullptr)
        return found;

    // Built-in mappings have no device name: they belong to the device they were found for.
    // Letting go of a jog wheel always counts, even if a condition (SHIFT) changed while it
    // was touched: a scratch must never stay on.
    const auto release = message.isNoteOff() || (message.isNoteOn() && message.getVelocity() == 0);

    for (const auto& m : builtIn->preset->mappings)
        if (m.matches ({}, message)
            && (builtIn->conditionHolds (m.when) || (release && m.target.id == MidiSpecial::jogTouch)))
            found.push_back (&m);

    return found;
}

} // namespace bati
