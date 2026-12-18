#pragma once

#include "control/HidReport.h"
#include "control/MidiMapping.h"

#include <map>
#include <vector>

namespace bati
{

/** A built-in mapping for one DJ controller model (the .controller.xml files in resources/controllers).

    It loads by itself when a MIDI input whose name matches is connected. The user can
    change it with MIDI LEARN: what they learn on a control replaces the built-in
    mapping of that control and is saved apart, in the user's mappings file.

    File format (numbers in decimal or 0x hex):

        <CONTROLLER id="pioneer-ddj-400" name="Pioneer DDJ-400" match="ddj400"
                    source="..." verified="no">
          <VAR name="padA" values="hotcue loop sampler"/>     (state kept for the controller)
          <GLOBAL ch="7">
            <MAP cc="0x40" mode="relative" target="library.scroll"/>
          </GLOBAL>
          <DECKS ch="1 2">                                   (MIDI channel of deck A, deck B)
            <MAP note="0x0B" target="deck.play"/>            (becomes deck.play@0 / @1)
            <MAP cc="0x00" target="deck.tempo" invert="yes"/>
            <PADS note="0x00" count="8" target="deck.hotcue{n}" first="1"/>
            <MAP note="0x14" target="global.sampler{n}" when="pad{deck}=sampler"/>
            <MAP note="0x15" target="deck.deleteHotcue1" when="pad{deck}=hotcue,shift=on"/>
                                                     (when: every comma-separated condition holds)
          </DECKS>
        </CONTROLLER>

    More elements and attributes:

        <INIT bytes="F0 00 20 7F 03 01 F7"/>       (sent when the controller is found: SysEx, LED modes)
        <MAP note="0x40" target="hold.shift.on"/>   (a SHIFT button the software handles: VAR "shift"
                                                     is "on" while held, its first value once released)
        <MAP note="0x36" target="deck.jogTouch"/>   (top of the jog touched: scratch in vinyl mode)
        <MAP cc="0x21" mode="relative64" ticks="2048" target="deck.jog"/>  (ticks: steps per turn)
        <MAP cc="0x29" mode="relative64" ticks="24" target="library.scroll"/>  (ticks: steps per row)
        <MAP pitch="yes" target="deck.tempo"/>      (the channel's 14-bit pitch bend)
        <MAP cc="0x13" lsb="0x33" target="mixer.volume"/>  (14-bit fader: low 7 bits on CC 0x33)
        <MAP note="0x0B" target="deck.play" led="0x4B" ledch="3" on="0x15" off="0x01"/>
                                                    (LED at another address, colour values)
        <LED cc="0x02" target="deck.vu" off="0" max="0x7F"/>   (output only: lights and meters)

    DECKS may list four channels ("1 2 3 4"): a four-deck controller's decks 3 and 4 drive
    decks A and B. Per-deck attribute values then repeat for decks 3 and 4.

    In DECKS, "{deck}" is A or B, "{n}" is the pad's number (first, first+1...) and an
    attribute may hold one value per deck separated by a space ("first" = "1 5").
    "match" lists name fragments separated by "|", compared without case, spaces or
    punctuation. A CC drives a parameter as an absolute knob unless "mode" says otherwise;
    "deck.jog" and "library.scroll" need mode="relative" or "relative64".
*/
struct ControllerPreset
{
    struct Variable
    {
        juce::String name;
        juce::StringArray values; // the first is the starting value
    };

    juce::String id, name, source;
    bool verified = false;          // checked on the hardware
    bool player = false;            // kind="player": a deck unit (media player), no mixer
    juce::StringArray lacks;        // lacks="mixer.filter albumwall": controls the hardware has none of
    juce::StringArray match;
    std::vector<Variable> variables;
    std::vector<MidiMapping> mappings; // device left empty
    std::vector<juce::MidiMessage> init; // sent to the controller when it is found (LED mode, SysEx)
    HidLayout hid;                  // hid="vendor:product": a HID controller (see HidReport.h)
    juce::String twin;              // twin="preset-id": the same hardware's MIDI preset. Some
                                    // drivers show a HID controller as a MIDI input as well;
                                    // while that input is open the HID messages are ignored.

    bool matches (const juce::String& deviceName) const;

    /** Problems are added to `errors` (an empty preset is returned on a fatal one). */
    static ControllerPreset fromXml (const juce::XmlElement&, juce::StringArray& errors);

    /** "DDJ-400 (2)" -> "ddj4002". */
    static juce::String normalise (const juce::String& name);
};

/** A connected controller's built-in mapping and its variables (pad modes...). */
struct ControllerState
{
    const ControllerPreset* preset = nullptr;
    std::map<juce::String, juce::String> variables;

    explicit ControllerState (const ControllerPreset* p = nullptr);

    bool conditionHolds (const juce::String& when) const;

    /** Handles set./cycle./hold. targets (set. and cycle. act on the press only); returns
        false for any other target. */
    bool applyVariableTarget (const juce::String& targetId, bool down = true);
};

class ControllerPresets
{
public:
    /** The presets embedded in the app, read once. */
    static const std::vector<ControllerPreset>& getBuiltIn();

    /** The built-in preset for a MIDI input, or nullptr. A HID controller's device name is
        hidDeviceName (preset), which finds that preset. */
    static const ControllerPreset* findFor (const juce::String& deviceName);

    /** The built-in preset for a HID device, or nullptr. */
    static const ControllerPreset* findForHid (int vendor, int product, int usagePage = 0, int usage = 0,
                                               int interfaceNumber = -1);

    /** The device name a HID controller goes by: "HID: " + the preset's name. */
    static juce::String hidDeviceName (const ControllerPreset&);

    /** The mappings that act on a message from a device: the user's own mappings of
        that control if there are any (they replace the built-in ones), otherwise the
        built-in mappings of the control whose condition holds. */
    static std::vector<const MidiMapping*> resolve (const MidiMap& user, const ControllerState* builtIn,
                                                    const juce::String& device, const juce::MidiMessage&);
};

} // namespace bati
