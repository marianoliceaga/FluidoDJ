#pragma once

#include <juce_core/juce_core.h>

namespace bati::Sync
{

/** Where a deck is within the current beat: 0 = on the beat, 0.5 = half way. */
inline double beatPhase (double positionSeconds, double bpm, double firstBeat)
{
    const auto beats = (positionSeconds - firstBeat) * bpm / 60.0;
    return beats - std::floor (beats);
}

/** How far the follower is behind the master, in beats (-0.5 .. 0.5).
    Positive = the follower must move forward. */
inline double phaseError (double masterPhase, double followerPhase)
{
    auto error = masterPhase - followerPhase;
    error -= std::floor (error + 0.5);
    return error;
}

/** Errors larger than this are corrected with a jump instead of a speed change. */
constexpr double snapThresholdBeats = 0.12;

/** Speed factor that closes a small phase error in about `seconds` (limited to ±4 %). */
inline double correctionFactor (double errorBeats, double bpm, double seconds = 0.3)
{
    const auto errorSeconds = errorBeats * 60.0 / bpm;
    return 1.0 + juce::jlimit (-0.04, 0.04, errorSeconds / seconds);
}

/** Tempo (fraction) for the follower so its BPM equals the master's effective BPM. */
inline double matchingTempo (double masterBpm, double masterTempo, double followerBpm)
{
    return masterBpm * (1.0 + masterTempo) / followerBpm - 1.0;
}

} // namespace bati::Sync
