#pragma once

#include <juce_core/juce_core.h>

#include <functional>
#include <vector>

namespace bati::bench
{

/** Rhythm styles of the synthetic tracks, with their usual tempo ranges. */
enum class Style { house, techno, trance, drumAndBass, hipHop, reggaeton, dubstep, disco, ambient };

juce::String styleName (Style);

/** One synthetic track and what an analyser should find in it. */
struct TrackSpec
{
    Style style = Style::house;
    double bpm = 124.0;
    int tonic = 0;          // pitch class, C = 0
    bool major = false;
    int progression = 0;    // index into the progressions of the mode
    double tuningCents = 0.0;
    juce::int64 seed = 1;

    /** For a tempo that varies: the time in seconds of a beat (with its fraction), instead
        of a steady `bpm`. */
    std::function<double (double beat)> timeOfBeat;
    /** How far each drum hit falls from its place, at random (seconds): a live drummer. */
    double jitterSeconds = 0.0;
};

/** Renders a track of about 40 bars: drums alone, the full mix, a breakdown with no
    drums, the full mix again. Mono, normalised to -1 dBFS. The ambient style has no
    drums at all (its tempo comes only from an arpeggio). */
std::vector<float> render (const TrackSpec&, double sampleRate);

/** A fixed set of tracks covering every style, all 24 keys, whole and fractional
    tempos and small tuning offsets. The same count gives the same tracks every time. */
std::vector<TrackSpec> makeCorpus (int count);

/** MIREX key score: 1 same key, 0.5 a fifth away (same mode), 0.3 relative,
    0.2 parallel, 0 anything else. */
double keyScore (int trueTonic, bool trueMajor, int tonic, bool major);

} // namespace bati::bench
