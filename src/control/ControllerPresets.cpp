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
        return deck >= 0 && deck < parts.size() ? parts[deck] : parts[0];
    }

    juce::String deckLetter (int deck) { return deck == 1 ? "B" : "A"; }

    bool isGlobalTarget (const juce::String& id)
    {
        if (const auto* info = findActionById (id))
            return info->scope == ActionScope::global;

        return id.startsWith ("master.") || id == MidiSpecial::scroll || id == MidiSpecial::none
            || id.startsWith (MidiSpecial::setPrefix) || id.startsWith (MidiSpecial::cyclePrefix);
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
        m.number = number;
        m.invert = parseBool (e.getStringAttribute ("invert"));
        m.when = when;

        targetText = targetText.replace ("{deck}", deckLetter (deck));

        auto target = MidiTarget::fromString (targetText);
        if (! targetText.containsChar ('@') && ! isGlobalTarget (target.id))
            target.deck = deck;
        if (e.getStringAttribute ("deck") == "fx")
            target.deck = MidiTarget::fxDecks;
        m.target = target;

        const auto mode = e.getStringAttribute ("mode");
        if (mode == "relative")         m.mode = MidiMapping::Mode::relative;
        else if (mode == "relative64")  m.mode = MidiMapping::Mode::relativeOffset;
        else if (mode == "absolute")    m.mode = MidiMapping::Mode::absolute;
        else if (mode == "button")      m.mode = MidiMapping::Mode::button;
        else m.mode = (! m.isNote && MidiParams::isParameter (target.id)) ? MidiMapping::Mode::absolute
                                                                           : MidiMapping::Mode::button;

        const auto where = preset.id + ": " + e.toString (juce::XmlElement::TextFormat().singleLine().withoutHeader());

        if (channel < 1 || channel > 16 || number < 0 || number > 127)
            errors.add (where + " - bad channel or number");
        else if (! isKnownTarget (target.id))
            errors.add (where + " - unknown target " + target.id);
        else if ((target.id == MidiSpecial::jog || target.id == MidiSpecial::scroll) && ! m.isRelative())
            errors.add (where + " - needs a relative mode");
        else
            preset.mappings.push_back (m);
    }

    void addElement (ControllerPreset& preset, const juce::XmlElement& e, int channel, int deck, juce::StringArray& errors)
    {
        const auto numberText = e.getStringAttribute (e.hasAttribute ("note") ? "note" : "cc");
        const auto base = parseNumber (numberText);
        const auto when = (deck >= 0 ? perDeck (e, "when", deck) : e.getStringAttribute ("when")).replace ("{deck}", deckLetter (deck));
        const auto target = e.getStringAttribute ("target");

        if (e.hasTagName ("MAP"))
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

    for (const auto& m : juce::StringArray::fromTokens (root.getStringAttribute ("match"), "|", ""))
        if (normalise (m).isNotEmpty())
            p.match.add (normalise (m));

    if (p.id.isEmpty() || p.name.isEmpty() || p.match.isEmpty())
    {
        errors.add ("controller needs id, name and match");
        return {};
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
            for (int deck = 0; deck < 2; ++deck)
            {
                const auto channel = perDeck (*group, "ch", deck).getIntValue();
                for (auto* e : group->getChildIterator())
                    addElement (p, *e, channel, deck, errors);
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
    if (when.isEmpty())
        return true;

    const auto name = when.upToFirstOccurrenceOf ("=", false, false);
    const auto value = when.fromFirstOccurrenceOf ("=", false, false);
    const auto it = variables.find (name);
    return it != variables.end() && it->second == value;
}

bool ControllerState::applyVariableTarget (const juce::String& id)
{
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

const ControllerPreset* ControllerPresets::findFor (const juce::String& deviceName)
{
    // The longest matching fragment wins ("ddjflx4" over a shorter one).
    const ControllerPreset* best = nullptr;
    int bestLength = 0;
    const auto n = ControllerPreset::normalise (deviceName);

    for (const auto& p : getBuiltIn())
        for (const auto& m : p.match)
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
    for (const auto& m : builtIn->preset->mappings)
        if (m.matches ({}, message) && builtIn->conditionHolds (m.when))
            found.push_back (&m);

    return found;
}

} // namespace bati
