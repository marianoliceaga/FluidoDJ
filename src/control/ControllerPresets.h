#pragma once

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
          </DECKS>
        </CONTROLLER>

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
    juce::StringArray match;
    std::vector<Variable> variables;
    std::vector<MidiMapping> mappings; // device left empty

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

    /** Handles set./cycle. targets; returns false for any other target. */
    bool applyVariableTarget (const juce::String& targetId);
};

class ControllerPresets
{
public:
    /** The presets embedded in the app, read once. */
    static const std::vector<ControllerPreset>& getBuiltIn();

    /** The built-in preset for a MIDI input, or nullptr. */
    static const ControllerPreset* findFor (const juce::String& deviceName);

    /** The mappings that act on a message from a device: the user's own mappings of
        that control if there are any (they replace the built-in ones), otherwise the
        built-in mappings of the control whose condition holds. */
    static std::vector<const MidiMapping*> resolve (const MidiMap& user, const ControllerState* builtIn,
                                                    const juce::String& device, const juce::MidiMessage&);
};

} // namespace bati
