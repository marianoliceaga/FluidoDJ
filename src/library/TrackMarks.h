#pragma once

#include <juce_core/juce_core.h>

#include <vector>

namespace bati
{

/** What a stretch of a track is, as a DJ would call it. */
enum class PhraseKind { intro, groove, build, drop, breakdown, outro };

inline constexpr int numPhraseKinds = 6;

/** The phrases of a track, in order: each one lasts until the next starts (the last, until
    the end). Times are seconds, so they do not depend on the beat grid's format. */
class PhraseMap
{
public:
    struct Phrase
    {
        double start = 0.0;
        PhraseKind kind = PhraseKind::groove;

        bool operator== (const Phrase& o) const { return std::abs (start - o.start) < 0.0006 && kind == o.kind; }
    };

    PhraseMap() = default;
    /** An analysis result; an empty list means that the track has no clear phrases. */
    explicit PhraseMap (std::vector<Phrase>);

    /** False until the track has been analysed (or its phrases read from somewhere). */
    bool isKnown() const  { return known; }
    /** Corrected by hand: analyses must leave them alone. */
    bool isEdited() const { return edited; }
    bool isEmpty() const  { return phrases.empty(); }
    const std::vector<Phrase>& getPhrases() const { return phrases; }

    /** The phrase a time is in, -1 = none. */
    int indexAt (double seconds) const noexcept;

    //== Corrections by hand (all of them mark the map as edited) ===================
    PhraseMap withKind (int index, PhraseKind) const;
    /** Moves where a phrase starts. The time must stay between the starts of its
        neighbours (minLength apart); otherwise nothing changes. */
    PhraseMap withStart (int index, double seconds) const;
    bool canMoveStart (int index, double seconds) const;
    /** Takes a phrase out: the one before it takes over its stretch (for the first one,
        the one after it). */
    PhraseMap without (int index) const;

    static constexpr double minLength = 0.25; // seconds

    /** "1;0.000:intro;30.720:drop" ("1e;..." when edited); empty when not known. */
    juce::String toString() const;
    static PhraseMap fromString (const juce::String&);

    bool operator== (const PhraseMap& o) const { return known == o.known && edited == o.edited && phrases == o.phrases; }
    bool operator!= (const PhraseMap& o) const { return ! operator== (o); }

private:
    std::vector<Phrase> phrases;
    bool known = false, edited = false;
};

/** Where somebody sings or speaks in a track. */
class VocalMap
{
public:
    struct Stretch
    {
        double start = 0.0, end = 0.0;

        bool operator== (const Stretch& o) const { return std::abs (start - o.start) < 0.006 && std::abs (end - o.end) < 0.006; }
    };

    VocalMap() = default;
    /** An analysis result; an empty list means an instrumental. */
    explicit VocalMap (std::vector<Stretch>);

    bool isKnown() const { return known; }
    const std::vector<Stretch>& getStretches() const { return stretches; }
    bool isVocalAt (double seconds) const noexcept;

    /** "1;12.30-20.15;..."; "1" for an instrumental; empty when not known. */
    juce::String toString() const;
    static VocalMap fromString (const juce::String&);

    bool operator== (const VocalMap& o) const { return known == o.known && stretches == o.stretches; }
    bool operator!= (const VocalMap& o) const { return ! operator== (o); }

private:
    std::vector<Stretch> stretches;
    bool known = false;
};

} // namespace bati
