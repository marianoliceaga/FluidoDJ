#include "control/HidReport.h"

#include <limits>

namespace bati
{

namespace
{
    int number (const juce::String& text, int fallback = -1)
    {
        const auto t = text.trim();
        if (t.isEmpty())
            return fallback;
        if (t.startsWithIgnoreCase ("0x"))
            return t.substring (2).getHexValue32();
        if (t.startsWith ("-") && t.length() > 1 && t.substring (1).containsOnly ("0123456789"))
            return t.getIntValue();
        return t.containsOnly ("0123456789") ? t.getIntValue() : -1;
    }

    bool yes (const juce::String& text)
    {
        return text.equalsIgnoreCase ("yes") || text.equalsIgnoreCase ("true") || text == "1";
    }

    int byteAt (const juce::MemoryBlock& b, int i)
    {
        return i >= 0 && i < (int) b.getSize() ? (int) static_cast<const juce::uint8*> (b.getData())[i] : -1;
    }

    constexpr int missing = std::numeric_limits<int>::min();

    /** The raw value of a field, or `missing` if the report is too short. */
    int rawValue (const HidField& f, const juce::MemoryBlock& report)
    {
        int value = byteAt (report, f.byte);
        if (value < 0)
            return missing;

        if (f.size == 16)
        {
            const auto other = byteAt (report, f.byte + 1);
            if (other < 0)
                return missing;
            value = f.bigEndian ? (value << 8) | other : value | (other << 8);
        }

        if (f.isSigned && f.mask == 0)
        {
            const auto bits = f.size;
            if (value >= (1 << (bits - 1)))
                value -= (1 << bits);
            return value;
        }

        if (f.mask != 0)
        {
            value &= f.mask;
            int shift = 0;
            while (((f.mask >> shift) & 1) == 0)
                ++shift;
            value >>= shift;
        }

        return value;
    }

    int largest (const HidField& f)
    {
        if (f.max > 0)
            return f.max;

        if (f.mask != 0)
        {
            int m = f.mask;
            while ((m & 1) == 0)
                m >>= 1;
            return m;
        }

        return f.size == 16 ? 0xFFFF : 0xFF;
    }

    juce::MidiMessage relativeStep (const HidField& f, int steps)
    {
        steps = juce::jlimit (-63, 63, steps);
        return juce::MidiMessage::controllerEvent (f.channel, f.number, steps >= 0 ? steps : 128 + steps);
    }

    void readTarget (const juce::XmlElement& e, int& channel, bool& isNote, int& num)
    {
        channel = juce::jlimit (1, 16, number (e.getStringAttribute ("ch"), 1));
        isNote = e.hasAttribute ("note");
        num = number (e.getStringAttribute (isNote ? "note" : "cc"));
    }
}

std::vector<juce::MidiMessage> HidLayout::decode (const juce::MemoryBlock& previous, const juce::MemoryBlock& current,
                                                  int reportId) const
{
    std::vector<juce::MidiMessage> out;

    for (const auto& f : inputs)
    {
        if (f.reportId != reportId)
            continue;

        const auto now = rawValue (f, current);
        if (now == missing)
            continue;

        const auto before = previous.isEmpty() ? missing : rawValue (f, previous);

        switch (f.kind)
        {
            case HidField::Kind::button:
            {
                const auto down = (now != 0) != f.invert;
                const auto wasDown = before != missing && ((before != 0) != f.invert);
                if (down == wasDown)
                    break;
                out.push_back (f.isNote ? (down ? juce::MidiMessage::noteOn (f.channel, f.number, (juce::uint8) 127)
                                                : juce::MidiMessage::noteOff (f.channel, f.number))
                                        : juce::MidiMessage::controllerEvent (f.channel, f.number, down ? 127 : 0));
                break;
            }

            case HidField::Kind::absolute:
            {
                if (now == before)
                    break;
                const auto top = largest (f);
                const auto bottom = f.min;
                const auto scaled14 = top > bottom ? juce::roundToInt (16383.0 * (juce::jlimit (bottom, top, now) - bottom) / (double) (top - bottom)) : 0;
                if (f.lsb >= 0)
                {
                    out.push_back (juce::MidiMessage::controllerEvent (f.channel, f.number, scaled14 >> 7));
                    out.push_back (juce::MidiMessage::controllerEvent (f.channel, f.lsb, scaled14 & 0x7F));
                }
                else
                {
                    out.push_back (juce::MidiMessage::controllerEvent (f.channel, f.number, scaled14 >> 7));
                }
                break;
            }

            case HidField::Kind::delta:
            {
                // A signed step count since the last report (two's complement in the field's width).
                const auto bits = f.mask != 0 ? juce::findHighestSetBit ((juce::uint32) largest (f)) + 1 : f.size;
                auto steps = now;
                if (steps >= (1 << (bits - 1)))
                    steps -= (1 << bits);
                if (steps != 0)
                    out.push_back (relativeStep (f, steps));
                break;
            }

            case HidField::Kind::counter:
            {
                // An absolute position that wraps around: the shortest way from the old one.
                if (before == missing || now == before)
                    break;
                const auto span = largest (f) + 1;
                auto steps = (now - before) % span;
                if (steps > span / 2)
                    steps -= span;
                else if (steps < -span / 2)
                    steps += span;
                if (steps != 0)
                    out.push_back (relativeStep (f, steps));
                break;
            }
        }
    }

    return out;
}

bool HidLayout::setLed (juce::MemoryBlock& report, int reportId, int channel, bool isNote, int num, int value) const
{
    bool found = false;
    auto* bytes = static_cast<juce::uint8*> (report.getData());

    for (const auto& o : outputs)
    {
        if (o.reportId != reportId || o.channel != channel || o.isNote != isNote || o.number != num || o.byte >= (int) report.getSize())
            continue;

        found = true;
        if (o.mask == 0)
            bytes[o.byte] = (juce::uint8) juce::jlimit (0, 127, value);
        else if (value > 0)
            bytes[o.byte] = (juce::uint8) (bytes[o.byte] | o.mask);
        else
            bytes[o.byte] = (juce::uint8) (bytes[o.byte] & ~o.mask);
    }

    return found;
}

bool HidLayout::answers (int vendorId, int productId, int devUsagePage, int devUsage, int devInterface) const
{
    if (! isHid())
        return false;

    bool idMatches = vendorId == vendor && productId == product;
    for (const auto& [v, p] : moreIds)
        idMatches = idMatches || (vendorId == v && productId == p);

    if (! idMatches)
        return false;

    // Unknown numbers (0 / -1) never rule a device out: not every system reports them.
    if (usagePage != 0 && devUsagePage != 0 && (devUsagePage != usagePage || devUsage != usage))
        return false;

    return interfaceNumber < 0 || devInterface < 0 || devInterface == interfaceNumber;
}

HidLayout HidLayout::fromXml (const juce::XmlElement& controller, juce::StringArray& errors)
{
    HidLayout layout;
    const auto id = controller.getStringAttribute ("id");
    const auto pairs = juce::StringArray::fromTokens (controller.getStringAttribute ("hid"), " ", "");
    if (pairs.isEmpty())
        return layout;

    for (const auto& pair : pairs)
    {
        const auto ids = juce::StringArray::fromTokens (pair, ":", "");
        if (ids.size() != 2)
        {
            errors.add (id + ": hid must be vendor:product");
            return {};
        }

        const auto hex = [] (const juce::String& s) { return s.startsWithIgnoreCase ("0x") ? s.substring (2) : s; };
        const auto vendorId = hex (ids[0].trim()).getHexValue32();
        const auto productId = hex (ids[1].trim()).getHexValue32();

        if (layout.vendor == 0 && layout.product == 0)
        {
            layout.vendor = vendorId;
            layout.product = productId;
        }
        else
        {
            layout.moreIds.emplace_back (vendorId, productId);
        }
    }

    if (const auto u = juce::StringArray::fromTokens (controller.getStringAttribute ("hidusage"), " ", ""); u.size() == 2)
    {
        layout.usagePage = number (u[0], 0);
        layout.usage = number (u[1], 0);
    }
    layout.interfaceNumber = number (controller.getStringAttribute ("hidif"), -1);

    const auto out = juce::StringArray::fromTokens (controller.getStringAttribute ("hidout"), " ", "");
    if (out.size() % 2 != 0)
        errors.add (id + ": hidout must be report-id size pairs");
    for (int i = 0; i + 1 < out.size(); i += 2)
        layout.outReports.emplace_back (number (out[i], 0), number (out[i + 1], 0));

    for (auto* e : controller.getChildWithTagNameIterator ("HID"))
    {
        HidField f;
        f.reportId = number (e->getStringAttribute ("report"), 0);
        f.byte = number (e->getStringAttribute ("byte"));
        f.size = number (e->getStringAttribute ("size"), 8);
        f.mask = number (e->getStringAttribute ("mask"), 0);
        f.max = number (e->getStringAttribute ("max"), 0);
        f.min = number (e->getStringAttribute ("min"), 0);
        f.isSigned = yes (e->getStringAttribute ("signed"));
        f.bigEndian = e->getStringAttribute ("endian").equalsIgnoreCase ("big");
        f.invert = yes (e->getStringAttribute ("invert"));
        f.lsb = number (e->getStringAttribute ("lsb"), -1);
        readTarget (*e, f.channel, f.isNote, f.number);

        const auto kind = e->getStringAttribute ("kind");
        if (kind == "delta")        f.kind = HidField::Kind::delta;
        else if (kind == "counter") f.kind = HidField::Kind::counter;
        else if (kind == "button" || (kind.isEmpty() && (f.isNote || (f.mask != 0 && f.size == 8 && juce::isPowerOfTwo (f.mask)))))
            f.kind = HidField::Kind::button;
        else                        f.kind = HidField::Kind::absolute;

        if (f.byte < 0 || f.number < 0 || f.number > 127 || (f.size != 8 && f.size != 16) || f.lsb > 127)
            errors.add (id + ": bad HID element " + e->toString (juce::XmlElement::TextFormat().singleLine()));
        else if (f.isNote && f.kind != HidField::Kind::button)
            errors.add (id + ": a HID note must be a button (byte " + juce::String (f.byte) + ")");
        else
            layout.inputs.push_back (f);
    }

    for (auto* e : controller.getChildWithTagNameIterator ("HIDOUT"))
    {
        HidOutField o;
        o.reportId = number (e->getStringAttribute ("report"), layout.outReports.empty() ? 0 : layout.outReports.front().first);
        o.byte = number (e->getStringAttribute ("byte"));
        int size = -1;
        for (const auto& [rid, bytes] : layout.outReports)
            if (rid == o.reportId)
                size = bytes;
        o.mask = number (e->getStringAttribute ("mask"), 0);
        readTarget (*e, o.channel, o.isNote, o.number);

        if (o.byte < 0 || o.number < 0 || o.number > 127 || o.byte >= size)
            errors.add (id + ": bad HIDOUT element (byte " + juce::String (o.byte) + ", report "
                        + juce::String (o.reportId) + " size " + juce::String (size) + ")");
        else
            layout.outputs.push_back (o);
    }

    if (layout.inputs.empty())
        errors.add (id + ": a HID controller needs HID elements");

    return layout;
}

} // namespace bati
