#pragma once

#include "autodj/AlbumWallController.h"
#include "autodj/AutoDjTypes.h"

/** AlbumWall's session form as the user typed it, and the session it asks for. Ported from
    AlbumWall-DJ apps/web/src/form.ts (the text plan syntax is replaced by segment rows). */
namespace bati::autodj
{

struct FormSegment
{
    juce::String minutes, bpm, styles; // "15", "124" / "124>128" / "120-124", "house, techno"
    bool operator== (const FormSegment&) const = default;
};

struct FormState
{
    juce::String styles;
    juce::String bpmMin { "125" }, bpmMax { "132" };
    bool bySegments = false;
    juce::String minutes { "60" };
    bool infinite = false;
    std::vector<FormSegment> segments { { "10", "118", {} }, { "20", "122", {} }, { "15", "124>128", {} }, { "5", "120", {} } };
    CurveShape shape = CurveShape::asc;
    juce::String tolerance { "3" };
    bool halfDouble = true;
    juce::String trim { "0" }, crossfade { "8" }, seed;
    AlbumWallSources sources { true, true, false };

    juce::String toJson() const;
    /** The defaults for anything missing or unreadable. */
    static FormState fromJson (const juce::String&);

    bool operator== (const FormState&) const = default;
};

/** A segment's tempo: "124", a ramp "124>128" or a range "120-124". */
std::optional<BpmSpec> parseSegmentBpm (const juce::String&);

struct FormResult
{
    std::optional<SessionSpec> spec;  // set when there are no errors
    juce::StringArray errors;         // for the user, translated
    juce::StringArray warnings;
};

/** The session the form asks for, checked with the planner's rules. An empty seed picks a
    random one. */
FormResult toSpec (const FormState&);

} // namespace bati::autodj
