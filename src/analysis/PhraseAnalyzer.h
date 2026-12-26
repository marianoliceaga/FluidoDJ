#pragma once

#include "library/TempoMap.h"
#include "library/TrackMarks.h"

#include <atomic>
#include <vector>

namespace bati
{

/** Finds the phrases of a track: intro, groove, build-up, drop, breakdown and outro.

    1. The level of twelve frequency bands is measured bar by bar, on the track's own grid.
    2. The bars are split where the sound changes, by finding the cut that leaves the most
       even stretches with the fewest cuts. Dance music changes every 8 or 16 bars, so
       stretches of 8 bars cost less than those of 4, and those less than odd ones.
    3. Each stretch gets a name from its low end (kick and bass) and its loudness against
       the track's own: a breakdown lacks the low end, a build-up is the last part of one
       and rises, a drop is where the low end comes back in full, a groove has the beat
       without being any of these, and the intro and outro are what comes before and after
       the full arrangement.

    It works best on dance music. A song without breakdowns has no drops or build-ups, only
    intro, groove, breaks and outro. Measured in docs/ANALYSIS.md. */
namespace PhraseAnalyzer
{
    /** `grid`: the track's beat grid; without one the bars are taken as two seconds long.
        Known but empty when the track is too short or silent; not known when cancelled. */
    PhraseMap analyse (const float* mono, int numSamples, double sampleRate, const TempoMap& grid,
                       const std::atomic<bool>* cancel = nullptr);

    /** One stretch and what its name was decided on (for the bench). */
    struct Stretch
    {
        int firstBar = 0, numBars = 0;
        double start = 0.0;
        double bassDb = 0.0;     // low end against the track's own full low end
        double loudnessDb = 0.0; // everything against the track's loud parts
        double textureDb = 0.0;  // how much of the arrangement plays: every band against its loud bars
        double riseDb = 0.0;     // how much the mids and highs grow from its start to its end
        PhraseKind kind = PhraseKind::groove;
    };

    std::vector<Stretch> findStretches (const float* mono, int numSamples, double sampleRate, const TempoMap& grid,
                                        const std::atomic<bool>* cancel = nullptr);
}

} // namespace bati
