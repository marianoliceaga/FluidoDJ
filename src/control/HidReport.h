#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

#include <map>
#include <vector>

namespace bati
{

/** HID controllers send "input reports": a block of bytes that holds the state of every
    button, knob and wheel at once. FluidoDJ turns the parts of a report that change into
    ordinary MIDI messages (a "virtual" note or CC per control), so the rest of the controller
    code - presets, MIDI LEARN, LEDs, soft takeover - works the same for HID and MIDI.

    In a .controller.xml file (numbers in decimal or 0x hex):

        <CONTROLLER ... hid="06f8:b105">               (USB vendor:product; several separated by spaces)
          <HID byte="1" mask="0x01" note="0x10"/>      (a button bit: note on/off)
          <HID byte="5" cc="0x20"/>                    (an 8-bit knob: CC 0-127)
          <HID byte="5" size="16" max="4095" cc="0x20" lsb="0x40"/>
                                                       (a 12-bit fader in 2 bytes, little-endian)
          <HID byte="7" kind="delta" cc="0x30"/>       (a signed step count: relative CC)
          <HID byte="7" kind="counter" cc="0x30"/>     (a position that wraps: relative CC)
          <HIDOUT byte="3" mask="0x02" note="0x10"/>   (an LED bit, lit when note 0x10's LED is on)
          <HIDOUT byte="9" note="0x11"/>               (an LED byte: takes the LED's value 0-127)
          <GLOBAL ch="1"> ... MAPs on those notes and CCs as for MIDI ... </GLOBAL>
        </CONTROLLER>

    A signed absolute value takes signed="yes" min="-1000" max="1000".

    Optional attributes: report="1" (report ID, when the device numbers its reports),
    ch="1" (the virtual MIDI channel, default 1), endian="big" (16-bit values),
    invert="yes" (a button that reads 0 when pressed). The controller takes
    hidout="report-id size" ("0x80 25") for its LED report, or several pairs
    ("0x80 37 0x81 32"); a HIDOUT then says report="0x81" (default: the first). A device with
    several HID interfaces takes hidusage="usage-page usage" ("0xff01 0x1") and/or hidif="3"
    so that the right one opens.

    Relative CCs use two's complement (1 = one step forward, 127 = one step back), so map
    them with mode="relative". */
struct HidField
{
    enum class Kind { button, absolute, delta, counter };

    Kind kind = Kind::absolute;
    int reportId = 0;       // 0: the device sends unnumbered reports
    int byte = 0;           // offset in the report, the report ID byte (if any) not counted
    int size = 8;           // 8 or 16 bits
    int mask = 0;           // 0: every bit of the value
    bool bigEndian = false;
    bool invert = false;    // buttons only
    int max = 0;            // 0: the largest value the mask allows
    int min = 0;            // absolute only: the value that maps to 0
    bool isSigned = false;  // signed="yes": two's complement (no mask)

    int channel = 1;
    bool isNote = false;
    int number = 0;
    int lsb = -1;           // absolute only: 14-bit output, low 7 bits on this CC
};

struct HidOutField
{
    int reportId = 0;       // which output report (see HidLayout::outReports)
    int byte = 0;
    int mask = 0;           // 0: the whole byte takes the value (0-127)
    int channel = 1;
    bool isNote = false;
    int number = 0;
};

struct HidLayout
{
    int vendor = 0, product = 0;
    std::vector<std::pair<int, int>> moreIds; // hid="057e:0306 057e:0330": other vendor:product pairs
    int usagePage = 0, usage = 0;   // hidusage="0xff01 0x1": the HID collection to open (0: any)
    int interfaceNumber = -1;       // hidif="3": the USB interface to open (-1: any)
    std::vector<HidField> inputs;
    std::vector<HidOutField> outputs;
    std::vector<std::pair<int, int>> outReports; // LED reports: report ID, bytes after the report ID

    bool isHid() const { return vendor != 0 || product != 0; }

    /** True for a device hid_enumerate lists with these numbers (usagePage 0 / interface -1: unknown). */
    bool answers (int vendorId, int productId, int devUsagePage = 0, int devUsage = 0, int devInterface = -1) const;

    /** The MIDI messages for what changed between two input reports (the report ID byte, if
        any, removed). An empty `previous` report counts every button as released and every
        knob as unknown: knobs are sent, released buttons are not. */
    std::vector<juce::MidiMessage> decode (const juce::MemoryBlock& previous, const juce::MemoryBlock& current,
                                           int reportId = 0) const;

    /** Writes an LED's value into the output report with that ID (sized and zeroed by the
        caller); returns false when no HIDOUT of that report answers that note or CC. */
    bool setLed (juce::MemoryBlock& report, int reportId, int channel, bool isNote, int number, int value) const;

    /** Problems are added to `errors`. */
    static HidLayout fromXml (const juce::XmlElement& controller, juce::StringArray& errors);
};

} // namespace bati
