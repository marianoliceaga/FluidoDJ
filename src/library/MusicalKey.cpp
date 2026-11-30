#include "library/MusicalKey.h"

namespace bati
{

namespace
{
    // Musical names by Camelot number (index 1..12), as commonly written by DJ tools.
    const char* const minorNames[] { "", "Abm", "Ebm", "Bbm", "Fm", "Cm", "Gm", "Dm", "Am", "Em", "Bm", "F#m", "Dbm" };
    const char* const majorNames[] { "", "B", "F#", "Db", "Ab", "Eb", "Bb", "F", "C", "G", "D", "A", "E" };

    /** Pitch class (C = 0) of a note name like "C", "F#", "Bb", or -1. */
    int pitchClass (juce::String note)
    {
        static const int naturals[] { 9, 11, 0, 2, 4, 5, 7 }; // A B C D E F G

        if (note.isEmpty())
            return -1;

        const auto letter = juce::CharacterFunctions::toUpperCase (note[0]);
        if (letter < 'A' || letter > 'G')
            return -1;

        auto pc = naturals[letter - 'A'];
        const auto accidentals = note.substring (1);

        for (auto c : accidentals)
        {
            if (c == '#' || c == 0x266f)      ++pc;   // ♯
            else if (c == 'b' || c == 0x266d) --pc;   // ♭
            else return -1;
        }

        return (pc % 12 + 12) % 12;
    }

    int wheel (int value) { value %= 12; return value == 0 ? 12 : value; }
}

MusicalKey MusicalKey::fromPitchClass (int pc, bool major)
{
    // Each step of a fifth (7 semitones) is one step on the wheel.
    pc = (pc % 12 + 12) % 12;
    return { wheel (pc * 7 + (major ? 8 : 5)), major };
}

MusicalKey MusicalKey::parse (const juce::String& input)
{
    auto text = input.trim().removeCharacters (" \t-_");

    if (text.isEmpty())
        return {};

    const auto lower = text.toLowerCase();

    // Camelot / Open Key: digits followed by one letter.
    const auto digits = lower.initialSectionContainingOnly ("0123456789");

    if (digits.isNotEmpty() && lower.length() == digits.length() + 1)
    {
        const auto number = digits.getIntValue();
        const auto suffix = lower.getLastCharacter();

        if (number >= 1 && number <= 12)
        {
            if (suffix == 'a' || suffix == 'b')
                return { number, suffix == 'b' };

            if (suffix == 'm' || suffix == 'd') // Open Key: 1d = C major = 8B
                return { wheel (number + 7), suffix == 'd' };
        }

        return {};
    }

    // Musical: note + optional mode.
    auto note = text.substring (0, 1);
    auto rest = text.substring (1);

    while (rest.isNotEmpty() && (rest[0] == '#' || rest[0] == 'b' || rest[0] == 0x266f || rest[0] == 0x266d))
    {
        // "b" could start "bmaj"? No mode word starts with b, so it is a flat.
        note += rest.substring (0, 1);
        rest = rest.substring (1);
    }

    const auto mode = rest.toLowerCase();
    bool major;

    if (mode.isEmpty() || mode == "maj" || mode == "major")
        major = true;
    else if (mode == "m" || mode == "min" || mode == "minor")
        major = false;
    else
        return {};

    // A lone upper-case "M" is sometimes used for major ("CM"); "m" is minor.
    if (rest == "M")
        major = true;

    const auto pc = pitchClass (note);
    return pc < 0 ? MusicalKey {} : fromPitchClass (pc, major);
}

juce::String MusicalKey::toString (KeyNotation notation) const
{
    if (! isValid())
        return {};

    switch (notation)
    {
        case KeyNotation::camelot: return juce::String (number) + (major ? "B" : "A");
        case KeyNotation::openKey: return juce::String (wheel (number + 5)) + (major ? "d" : "m");
        case KeyNotation::musical: return major ? majorNames[number] : minorNames[number];
    }

    return {};
}

bool MusicalKey::isCompatibleWith (const MusicalKey& other) const
{
    if (! isValid() || ! other.isValid())
        return false;

    if (major == other.major)
    {
        const auto distance = std::abs (number - other.number);
        return distance == 0 || distance == 1 || distance == 11;
    }

    return number == other.number; // relative major/minor
}

juce::Colour MusicalKey::getColour() const
{
    if (! isValid())
        return juce::Colours::grey;

    // Hues go around the wheel like the usual Camelot colour chart; majors are brighter.
    const auto hue = std::fmod (0.42f + (number - 1) / 12.0f, 1.0f);
    return juce::Colour::fromHSV (hue, 0.62f, major ? 0.95f : 0.78f, 1.0f);
}

} // namespace bati
