#include "autodj/AlbumWallForm.h"

#include "autodj/Planner.h"
#include "genre/StyleCatalog.h"

namespace bati::autodj
{

namespace
{
    const char* shapeName (CurveShape s)
    {
        switch (s)
        {
            case CurveShape::flat: return "flat";
            case CurveShape::desc: return "desc";
            case CurveShape::wave: return "wave";
            case CurveShape::asc:  break;
        }
        return "asc";
    }

    CurveShape shapeFrom (const juce::String& s)
    {
        if (s == "flat") return CurveShape::flat;
        if (s == "desc") return CurveShape::desc;
        if (s == "wave") return CurveShape::wave;
        return CurveShape::asc;
    }

    /** A plain number ("8", "8.5", "8s", "60m"): the value, or nothing. Commas count as
        decimal points. */
    std::optional<double> number (juce::String text, const char* unit = nullptr)
    {
        text = text.trim().replaceCharacter (',', '.');
        if (unit != nullptr && text.endsWithIgnoreCase (unit))
            text = text.dropLastCharacters ((int) strlen (unit)).trim();

        if (text.isEmpty() || ! text.containsOnly ("0123456789.") || text.indexOfChar ('.') != text.lastIndexOfChar ('.'))
            return std::nullopt;

        return text.getDoubleValue();
    }
}

//==============================================================================
juce::String FormState::toJson() const
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("styles", styles);
    o->setProperty ("bpmMin", bpmMin);
    o->setProperty ("bpmMax", bpmMax);
    o->setProperty ("bySegments", bySegments);
    o->setProperty ("minutes", minutes);
    o->setProperty ("infinite", infinite);

    juce::Array<juce::var> rows;
    for (const auto& seg : segments)
    {
        auto* r = new juce::DynamicObject();
        r->setProperty ("minutes", seg.minutes);
        r->setProperty ("bpm", seg.bpm);
        r->setProperty ("styles", seg.styles);
        rows.add (juce::var (r));
    }
    o->setProperty ("segments", rows);

    o->setProperty ("shape", shapeName (shape));
    o->setProperty ("tolerance", tolerance);
    o->setProperty ("halfDouble", halfDouble);
    o->setProperty ("trim", trim);
    o->setProperty ("crossfade", crossfade);
    o->setProperty ("seed", seed);
    o->setProperty ("library", sources.library);
    o->setProperty ("audius", sources.audius);
    o->setProperty ("archive", sources.archive);
    o->setProperty ("playlist", sources.playlist);
    juce::Array<juce::var> ids;
    for (const auto id : sources.playlists)
        ids.add (juce::String (id));
    o->setProperty ("playlists", ids);
    return juce::JSON::toString (juce::var (o), true);
}

FormState FormState::fromJson (const juce::String& json)
{
    FormState f;
    const auto v = juce::JSON::parse (json);
    if (! v.isObject())
        return f;

    const auto str = [&v] (const char* key, juce::String& out) { if (v.hasProperty (key)) out = v[key].toString(); };
    const auto flag = [&v] (const char* key, bool& out) { if (v.hasProperty (key)) out = (bool) v[key]; };

    str ("styles", f.styles);
    str ("bpmMin", f.bpmMin);
    str ("bpmMax", f.bpmMax);
    flag ("bySegments", f.bySegments);
    str ("minutes", f.minutes);
    flag ("infinite", f.infinite);

    if (const auto* rows = v["segments"].getArray(); rows != nullptr && ! rows->isEmpty())
    {
        f.segments.clear();
        for (const auto& r : *rows)
            f.segments.push_back ({ r["minutes"].toString(), r["bpm"].toString(), r["styles"].toString() });
    }

    if (v.hasProperty ("shape"))
        f.shape = shapeFrom (v["shape"].toString());
    str ("tolerance", f.tolerance);
    flag ("halfDouble", f.halfDouble);
    str ("trim", f.trim);
    str ("crossfade", f.crossfade);
    str ("seed", f.seed);
    flag ("library", f.sources.library);
    flag ("audius", f.sources.audius);
    flag ("archive", f.sources.archive);
    flag ("playlist", f.sources.playlist);
    if (const auto* ids = v["playlists"].getArray())
        for (const auto& id : *ids)
            if (const auto n = id.toString().getLargeIntValue(); n > 0)
                f.sources.playlists.push_back (n);
    return f;
}

//==============================================================================
std::optional<BpmSpec> parseSegmentBpm (const juce::String& raw)
{
    const auto text = raw.removeCharacters (" ");

    for (const auto separator : { '>', '-' })
    {
        if (text.containsChar (separator))
        {
            const auto a = number (text.upToFirstOccurrenceOf (juce::String::charToString (separator), false, false));
            const auto b = number (text.fromFirstOccurrenceOf (juce::String::charToString (separator), false, false));
            if (! a || ! b || *a <= 0.0 || *b <= 0.0)
                return std::nullopt;

            if (separator == '>')
                return BpmSpec::ramp (*a, *b);
            return BpmSpec::range (std::min (*a, *b), std::max (*a, *b));
        }
    }

    const auto v = number (text);
    if (! v || *v <= 0.0)
        return std::nullopt;
    return BpmSpec::fixed (*v);
}

FormResult toSpec (const FormState& form)
{
    FormResult result;
    SessionSpec spec;
    auto& errors = result.errors;

    spec.styles = styles::parseList (form.styles);

    const auto min = form.bpmMin.trim(), max = form.bpmMax.trim();
    if (min.isNotEmpty() && max.isNotEmpty())
    {
        const auto lo = number (min), hi = number (max);
        if (! lo || ! hi || *lo <= 0.0 || *hi < *lo)
            errors.add (TRANS ("BPM: the minimum and maximum must be numbers, the maximum not below the minimum."));
        else
            spec.bpmRange = BpmBand { *lo, *hi };
    }
    else if (min.isNotEmpty() || max.isNotEmpty())
    {
        errors.add (TRANS ("BPM: give the minimum and the maximum, or leave both empty."));
    }

    if (form.bySegments)
    {
        for (size_t i = 0; i < form.segments.size(); ++i)
        {
            const auto& row = form.segments[i];
            const auto label = TRANS ("Segment {n}").replace ("{n}", juce::String ((int) i + 1)) + ": ";
            const auto minutes = number (row.minutes, "m");
            const auto bpm = parseSegmentBpm (row.bpm);

            if (! minutes || *minutes <= 0.0)
                errors.add (label + TRANS ("the length is minutes, like 15."));
            if (! bpm)
                errors.add (label + TRANS ("the BPM is a number (124), a ramp (124>128) or a range (120-124)."));

            if (minutes && bpm)
                spec.segments.push_back ({ *minutes * 60.0, *bpm, styles::parseList (row.styles) });
        }

        if (form.segments.empty())
            errors.add (TRANS ("Add at least one segment."));
    }
    else if (form.infinite)
    {
        spec.infinite = true;
    }
    else
    {
        const auto minutes = number (form.minutes, "m");
        if (! minutes || *minutes <= 0.0)
            errors.add (TRANS ("Length: minutes, like 60."));
        else
            spec.durationSec = *minutes * 60.0;
    }

    if (form.sources.playlist && form.sources.playlists.empty())
        errors.add (TRANS ("Playlist: choose at least one playlist."));

    // The playlist decides what plays: the styles are left out.
    if (form.sources.playlist)
    {
        spec.playlist = true;
        spec.styles.clear();
        for (auto& seg : spec.segments)
            seg.styles.clear();
    }

    spec.shape = form.shape;
    spec.allowHalfDouble = form.halfDouble;

    if (const auto v = number (form.tolerance, "%"); v && *v > 0.0)
        spec.bpmTolerancePct = *v;
    else
        errors.add (TRANS ("Tolerance: a percentage above 0, like 3."));

    if (const auto v = number (form.trim.isEmpty() ? juce::String ("0") : form.trim, "s"))
        spec.maxTrimSec = *v;
    else
        errors.add (TRANS ("Max trim: seconds, like 30 (0 never trims)."));

    if (const auto v = number (form.crossfade.isEmpty() ? juce::String ("0") : form.crossfade, "s"))
        spec.crossfadeSec = *v;
    else
        errors.add (TRANS ("Crossfade: seconds, like 8."));

    if (form.seed.trim().isEmpty())
        spec.seed = (juce::uint32) juce::Random::getSystemRandom().nextInt (1 << 30) + 1;
    else if (form.seed.trim().containsOnly ("0123456789") && form.seed.trim().length() <= 9)
        spec.seed = (juce::uint32) form.seed.trim().getLargeIntValue();
    else
        errors.add (TRANS ("Seed: a whole number, or empty for a new one each time."));

    if (! errors.isEmpty())
        return result;

    const auto validation = validateSpec (spec);
    for (const auto& e : validation.errors)
        errors.add (e.message);
    for (const auto& w : validation.warnings)
        result.warnings.add (w.message);

    if (errors.isEmpty())
        result.spec = spec;

    return result;
}

} // namespace bati::autodj
