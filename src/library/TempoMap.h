#pragma once

#include <juce_core/juce_core.h>

#include <vector>

namespace bati
{

/** The beat grid of a track, as a list of markers.

    Each marker sits on a beat and gives the tempo from there to the next one, so a track
    whose tempo drifts (a live drummer) or changes has several. A track with a steady tempo
    has one marker (its first downbeat): the fixed grid TrackInfo keeps as bpm + firstBeat.

    There is always a whole number of beats between two markers: the tempo of every marker
    but the last is worked out from the distance to the next one, so the beats never skip.
    Each marker also knows which beat of the bar it is on, so a bar of 2 or 3 beats in the
    middle of a song does not leave every later "beat 1" in the wrong place.

    Beats are counted from the first marker (beat 0), and go negative before it. */
class TempoMap
{
public:
    struct Marker
    {
        double seconds = 0.0;
        double bpm = 0.0;
        int beatInBar = 0;    // 0 = beat 1 of the bar .. 3
        juce::int64 beat = 0; // beats since the first marker (worked out by the map)
    };

    static constexpr double minBpm = 20.0, maxBpm = 400.0;

    TempoMap() = default;

    /** Sorts the markers and fits their tempos to whole beats. Markers that are not finite,
        have an impossible tempo or sit less than half a beat after the previous one are
        left out. */
    explicit TempoMap (std::vector<Marker>);

    /** A steady tempo with a downbeat at `firstDownbeat`; empty when either is unknown. */
    static TempoMap fixed (double bpm, double firstDownbeat);

    bool isEmpty() const    { return markers.empty(); }
    /** More than one tempo. */
    bool isVariable() const { return markers.size() > 1; }
    const std::vector<Marker>& getMarkers() const & { return markers; }
    std::vector<Marker> getMarkers() && { return std::move (markers); } // safe in a range-for

    /** The marker whose stretch a time is in (the first one also covers what is before
        it); -1 when empty. */
    int markerAt (double seconds) const noexcept;

    double bpmAt (double seconds) const noexcept;
    /** Time in beats since the first marker, with its fraction. */
    double beatAt (double seconds) const noexcept;
    double timeOfBeat (double beat) const noexcept;
    /** 0 (beat 1) .. 3, for a whole beat. */
    int beatInBar (juce::int64 beat) const noexcept;

    /** Beats per minute over the whole track: what the library shows and the BPM tag holds. */
    double averageBpm (double trackSeconds) const noexcept;
    /** The first beat 1 at or after the start of the track. */
    double firstDownbeat() const noexcept;

    /** Whether a BPM can be another program's figure for a tempo that varies around
        `average`, rather than its half or double. */
    static bool isNearTempo (double bpm, double average) noexcept { return bpm > average * 0.75 && bpm < average * 1.32; }

    /** How far apart the slowest and the fastest tempo in a stretch are (0.06 = 6 %). */
    double tempoSpread (double fromSeconds, double toSeconds) const noexcept;

    /** The same beats counted twice (2) or half (0.5) as fast. */
    TempoMap scaled (double factor) const;

    //== Editing (GRID tab) =======================================================
    /** A marker on the beat nearest to `seconds`, moved to exactly there: the beats before
        and after stretch to meet it. On an existing marker, moves that marker. */
    TempoMap withMarkerAt (double seconds) const;
    /** Without the marker nearest to `seconds`. */
    TempoMap withoutMarkerNear (double seconds) const;
    /** Makes the beat nearest to `seconds` fall exactly there by moving the markers at both
        ends of its stretch; the other stretches keep their other ends. */
    TempoMap withBeatAt (double seconds) const;
    /** Makes the beat nearest to `seconds` beat 1, from its stretch's marker up to the next. */
    TempoMap withDownbeatAt (double seconds) const;

    //== Text, for the library and the file's tags =================================
    /** "12.345678:118.2034:1;..." = seconds, tempo and beat of the bar (1-4). Empty for a
        grid that is not variable. */
    juce::String toString() const;
    static TempoMap fromString (const juce::String&);

    bool operator== (const TempoMap&) const;
    bool operator!= (const TempoMap& other) const { return ! operator== (other); }

private:
    std::vector<Marker> markers;

    int markerOfBeat (double beat) const noexcept;
};

} // namespace bati
