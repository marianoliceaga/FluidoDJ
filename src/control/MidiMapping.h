#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

#include <optional>
#include <vector>

namespace bati
{

/** What a MIDI control drives: an action (same ids as the keyboard, "deck.play") or a
    continuous parameter ("mixer.volume"), on a deck (0/1) or global (-1). */
struct MidiTarget
{
    juce::String id;
    int deck = -1;

    /** deck value of the FX controls of controllers with one FX section for both decks:
        they drive the decks chosen with the controller's FX channel switch. */
    static constexpr int fxDecks = -2;

    bool operator== (const MidiTarget& o) const { return id == o.id && deck == o.deck; }
    bool isValid() const { return id.isNotEmpty(); }

    /** "mixer.volume@1" (deck B), "global.xfLeft" (global). */
    juce::String toString() const { return deck >= 0 ? id + "@" + juce::String (deck) : id; }
    static MidiTarget fromString (const juce::String&);
};

/** Continuous parameters that can be learned. */
namespace MidiParams
{
    inline constexpr const char* tempo     = "deck.tempo";
    inline constexpr const char* gain      = "mixer.gain";
    inline constexpr const char* high      = "mixer.high";
    inline constexpr const char* mid       = "mixer.mid";
    inline constexpr const char* low       = "mixer.low";
    inline constexpr const char* filter    = "mixer.filter";
    inline constexpr const char* volume    = "mixer.volume";
    inline constexpr const char* fxWet     = "fx.wet";
    inline constexpr const char* fxAmount  = "fx.amount";
    inline constexpr const char* crossfader   = "master.crossfader";
    inline constexpr const char* masterVolume = "master.volume";
    inline constexpr const char* cueMix       = "master.cueMix";
    inline constexpr const char* phones       = "master.phones";

    bool isParameter (const juce::String& id);
}

/** Targets that only built-in controller mappings use (besides actions and parameters). */
namespace MidiSpecial
{
    inline constexpr const char* jog       = "deck.jog";       // relative: nudges, scratches while touched (vinyl), searches when paused
    inline constexpr const char* jogTouch  = "deck.jogTouch";  // button: the top of the jog wheel is touched
    inline constexpr const char* vinyl     = "deck.vinyl";     // button: vinyl mode on/off (touching the jog scratches)
    inline constexpr const char* vu        = "deck.vu";        // output only: the deck's level meter
    inline constexpr const char* masterVu  = "master.vu";      // output only: the master level meter
    inline constexpr const char* scroll    = "library.scroll"; // relative: moves in the track list
    inline constexpr const char* treeScroll = "library.treeScroll"; // relative: moves in the library tree
    inline constexpr const char* fxRoute   = "fx.route";       // held = FX on that deck, released = off
    inline constexpr const char* fxRouteOnly = "fx.routeOnly"; // pressed = FX on that deck only (-1: both)
    inline constexpr const char* none      = "none";           // a user's "do nothing" over a built-in control
    inline constexpr const char* setPrefix = "set.";           // "set.padA.loop": a controller variable
    inline constexpr const char* cyclePrefix = "cycle.";       // "cycle.padA": next value of the variable
    inline constexpr const char* holdPrefix = "hold.";         // "hold.shift.on": held = that value, released = the first

    bool isSpecial (const juce::String& id);
}

struct MidiMapping
{
    /** relative: two's complement steps (1 = +1, 127 = -1); relativeOffset: steps around
        64 (65 = +1, 63 = -1), as Pioneer jog wheels send them (0 = no move); incDec: one
        step per message, up below 64 and down from 64 (Denon MC6000MK2 knobs: 0 = up, 127 = down). */
    enum class Mode { button, absolute, relative, relativeOffset, incDec };

    juce::String device;   // input device name ("" = any)
    int channel = 1;       // 1..16
    bool isNote = true;    // note or CC
    bool isPitchBend = false; // the channel's pitch bend (14 bits; number unused): pitch faders of some controllers
    int number = 0;        // 0..127
    Mode mode = Mode::button;
    bool invert = false;   // absolute: 127 = minimum; relative: turns the other way
    juce::String when;     // built-in mappings: "padA=loop" (a controller variable's value)
    MidiTarget target;

    // Built-in mappings only.
    int lsb = -1;          // CC carrying the low 7 bits of a 14-bit fader (MSB = number)
    int ticksPerTurn = 0;  // jog: steps per wheel revolution (scratch speed); 0 = default;
                           // library.scroll / treeScroll: steps per row (0 = one row per step)
    bool outputOnly = false; // LED element: drives a light, never read
    int ledNumber = -1;    // LED on another note/CC than the control (-1 = same)
    int ledChannel = -1;   // LED on another channel (-1 = same)
    int ledOn = 127;       // value sent for "on" (a colour on RGB pads)
    int ledOff = 0;        // value sent for "off" (dim colour)
    int ledMax = 127;      // meters: value of a full meter (ledOff = empty)

    bool matches (const juce::String& deviceName, const juce::MidiMessage&) const;

    /** "Ch 1 CC 21", "Ch 10 Note 36" */
    juce::String describeControl() const;

    std::unique_ptr<juce::XmlElement> toXml() const;
    static std::optional<MidiMapping> fromXml (const juce::XmlElement&);

    /** Relative encoder value (1..63 = up, 65..127 = down, two's complement) to steps. */
    static int relativeSteps (int value) { return value < 64 ? value : value - 128; }

    /** Steps of a relative control in this mapping's mode. */
    /** Steps of a relative control; invert="yes" flips the direction. */
    int stepsFor (int value) const
    {
        int steps = relativeSteps (value);
        if (mode == Mode::relativeOffset)
            steps = value == 0 ? 0 : value - 64;
        else if (mode == Mode::incDec)
            steps = value < 64 ? 1 : -1;
        return invert ? -steps : steps;
    }

    bool isRelative() const { return mode == Mode::relative || mode == Mode::relativeOffset || mode == Mode::incDec; }

    /** Same physical control (device, channel, note or CC number). */
    bool sameControl (const MidiMapping& o) const
    {
        return device == o.device && channel == o.channel && isNote == o.isNote && isPitchBend == o.isPitchBend
            && (isPitchBend || number == o.number);
    }

    /** Learning a CC: a knob or fader sends each value once while it moves; an endless
        encoder repeats the same value ("+1, +1, +1"). */
    static Mode detectContinuousMode (const std::vector<int>& values);
};

/** All mappings, saved as a .batimidi XML file. */
class MidiMap
{
public:
    const std::vector<MidiMapping>& getMappings() const { return mappings; }

    /** Adds or replaces: one control drives one target, and a target has one control. */
    void set (const MidiMapping&);
    void removeTarget (const MidiTarget&);
    void clear() { mappings.clear(); }

    const MidiMapping* findForTarget (const MidiTarget&) const;
    std::vector<const MidiMapping*> findForMessage (const juce::String& device, const juce::MidiMessage&) const;

    std::unique_ptr<juce::XmlElement> toXml() const;
    void fromXml (const juce::XmlElement&);

private:
    std::vector<MidiMapping> mappings;
};

} // namespace bati
