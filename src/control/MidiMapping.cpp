#include "control/MidiMapping.h"

namespace bati
{

MidiTarget MidiTarget::fromString (const juce::String& text)
{
    if (text.containsChar ('@'))
        return { text.upToLastOccurrenceOf ("@", false, false), text.fromLastOccurrenceOf ("@", false, false).getIntValue() };

    return { text, -1 };
}

bool MidiParams::isParameter (const juce::String& id)
{
    for (auto* p : { tempo, gain, high, mid, low, filter, volume, fxWet, fxAmount, crossfader, masterVolume, cueMix, phones })
        if (id == p)
            return true;

    return false;
}

bool MidiSpecial::isSpecial (const juce::String& id)
{
    return id == jog || id == jogTouch || id == vinyl || id == vu || id == masterVu || id == scroll || id == treeScroll || id == fxRoute || id == fxRouteOnly || id == none
        || id.startsWith (setPrefix) || id.startsWith (cyclePrefix) || id.startsWith (holdPrefix);
}

//==============================================================================
bool MidiMapping::matches (const juce::String& deviceName, const juce::MidiMessage& m) const
{
    if (m.getChannel() != channel || (device.isNotEmpty() && device != deviceName))
        return false;

    if (outputOnly)
        return false;

    if (isPitchBend)
        return m.isPitchWheel();

    if (isNote)
        return (m.isNoteOn() || m.isNoteOff()) && m.getNoteNumber() == number;

    return m.isController() && (m.getControllerNumber() == number || (lsb >= 0 && m.getControllerNumber() == lsb));
}

juce::String MidiMapping::describeControl() const
{
    if (isPitchBend)
        return "Ch " + juce::String (channel) + " Pitch bend";
    return "Ch " + juce::String (channel) + (isNote ? " Note " : " CC ") + juce::String (number);
}

std::unique_ptr<juce::XmlElement> MidiMapping::toXml() const
{
    auto e = std::make_unique<juce::XmlElement> ("MAPPING");
    e->setAttribute ("device", device);
    e->setAttribute ("channel", channel);
    e->setAttribute ("type", isPitchBend ? "pitch" : isNote ? "note" : "cc");
    e->setAttribute ("number", number);
    e->setAttribute ("mode", mode == Mode::button ? "button" : mode == Mode::absolute ? "absolute"
                           : mode == Mode::relative ? "relative" : mode == Mode::incDec ? "incdec" : "relative64");
    if (invert)
        e->setAttribute ("invert", true);
    if (when.isNotEmpty())
        e->setAttribute ("when", when);
    e->setAttribute ("target", target.toString());
    return e;
}

std::optional<MidiMapping> MidiMapping::fromXml (const juce::XmlElement& e)
{
    MidiMapping m;
    m.device  = e.getStringAttribute ("device");
    m.channel = e.getIntAttribute ("channel", 1);
    m.isNote  = e.getStringAttribute ("type") == "note";
    m.isPitchBend = e.getStringAttribute ("type") == "pitch";
    m.number  = e.getIntAttribute ("number", -1);
    const auto mode = e.getStringAttribute ("mode");
    m.mode = mode == "absolute" ? Mode::absolute : mode == "relative" ? Mode::relative
           : mode == "relative64" ? Mode::relativeOffset : mode == "incdec" ? Mode::incDec : Mode::button;
    m.invert = e.getBoolAttribute ("invert");
    m.when = e.getStringAttribute ("when");
    m.target = MidiTarget::fromString (e.getStringAttribute ("target"));

    if (m.channel < 1 || m.channel > 16 || m.number < 0 || m.number > 127 || ! m.target.isValid())
        return std::nullopt;

    return m;
}

MidiMapping::Mode MidiMapping::detectContinuousMode (const std::vector<int>& values)
{
    for (size_t i = 1; i < values.size(); ++i)
        if (values[i] == values[i - 1])
            return Mode::relative;

    return Mode::absolute;
}

//==============================================================================
void MidiMap::set (const MidiMapping& mapping)
{
    mappings.erase (std::remove_if (mappings.begin(), mappings.end(), [&] (const MidiMapping& m)
    {
        // Several controls may be set to do nothing.
        const auto sameTarget = m.target == mapping.target && mapping.target.id != MidiSpecial::none;
        return m.sameControl (mapping) || sameTarget;
    }), mappings.end());

    mappings.push_back (mapping);
}

void MidiMap::removeTarget (const MidiTarget& target)
{
    mappings.erase (std::remove_if (mappings.begin(), mappings.end(), [&] (const MidiMapping& m) { return m.target == target; }),
                    mappings.end());
}

const MidiMapping* MidiMap::findForTarget (const MidiTarget& target) const
{
    for (const auto& m : mappings)
        if (m.target == target)
            return &m;

    return nullptr;
}

std::vector<const MidiMapping*> MidiMap::findForMessage (const juce::String& device, const juce::MidiMessage& message) const
{
    std::vector<const MidiMapping*> found;

    for (const auto& m : mappings)
        if (m.matches (device, message))
            found.push_back (&m);

    return found;
}

std::unique_ptr<juce::XmlElement> MidiMap::toXml() const
{
    auto root = std::make_unique<juce::XmlElement> ("BATIMIDI");
    root->setAttribute ("version", 1);

    for (const auto& m : mappings)
        root->addChildElement (m.toXml().release());

    return root;
}

void MidiMap::fromXml (const juce::XmlElement& root)
{
    mappings.clear();

    for (auto* e : root.getChildWithTagNameIterator ("MAPPING"))
        if (auto m = MidiMapping::fromXml (*e))
            mappings.push_back (*m);
}

} // namespace bati
