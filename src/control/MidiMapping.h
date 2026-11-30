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

struct MidiMapping
{
    enum class Mode { button, absolute, relative };

    juce::String device;   // input device name ("" = any)
    int channel = 1;       // 1..16
    bool isNote = true;    // note or CC
    int number = 0;        // 0..127
    Mode mode = Mode::button;
    MidiTarget target;

    bool matches (const juce::String& deviceName, const juce::MidiMessage&) const;

    /** "Ch 1 CC 21", "Ch 10 Note 36" */
    juce::String describeControl() const;

    std::unique_ptr<juce::XmlElement> toXml() const;
    static std::optional<MidiMapping> fromXml (const juce::XmlElement&);

    /** Relative encoder value (1..63 = up, 65..127 = down, two's complement) to steps. */
    static int relativeSteps (int value) { return value < 64 ? value : value - 128; }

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
