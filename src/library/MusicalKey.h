#pragma once

#include <juce_graphics/juce_graphics.h>

namespace bati
{

enum class KeyNotation { openKey = 0, camelot = 1, musical = 2 };

/** One of the 24 major/minor keys, stored by its position on the Camelot wheel
    (1..12, A = minor, B = major). */
struct MusicalKey
{
    int number = 0;     // 1..12, 0 = unknown
    bool major = false;

    bool isValid() const { return number >= 1 && number <= 12; }
    bool operator== (const MusicalKey&) const = default;

    /** Accepts Camelot ("8A", "08a"), Open Key ("1m", "6d") and musical names
        ("Am", "A minor", "Bbm", "F#", "C major", "Ebmin"). Returns an invalid key
        if the text is not recognised. */
    static MusicalKey parse (const juce::String& text);

    /** Key from its tonic (pitch class, C = 0) and mode. */
    static MusicalKey fromPitchClass (int pitchClass, bool major);

    juce::String toString (KeyNotation) const;
    juce::String toCamelot() const { return toString (KeyNotation::camelot); }

    /** The key moved up or down by semitones (each semitone is 7 steps on the wheel). */
    MusicalKey transposed (int semitones) const
    {
        if (! isValid())
            return {};
        const auto n = ((number - 1 + 7 * semitones) % 12 + 12) % 12 + 1;
        return { n, major };
    }

    /** Same key, one step around the wheel (same mode), or the relative major/minor. */
    bool isCompatibleWith (const MusicalKey& other) const;

    /** Colour of this key on the Camelot wheel. */
    juce::Colour getColour() const;

    /** Sort order: wheel position, minor before major. */
    int sortIndex() const { return isValid() ? number * 2 + (major ? 1 : 0) : 0; }
};

} // namespace bati
