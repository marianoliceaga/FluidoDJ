#pragma once

#include "audio/AudioEngine.h"
#include "library/History.h"

namespace bati
{

/** Watches the decks and records a play in the history once a track has been
    playing and audible on the master for 30 seconds (headphone-only preview
    does not count). Each loaded track is recorded at most once. */
class PlayTracker : private juce::Timer
{
public:
    static constexpr double secondsToCount = 30.0;

    PlayTracker (AudioEngine&, History&);

    /** Advances the tracker by `seconds` (called by the timer; public for tests). */
    void update (double seconds);

private:
    void timerCallback() override;

    struct DeckState
    {
        LoadedTrack::Ptr track;
        double audibleSeconds = 0.0;
        bool recorded = false;
    };

    AudioEngine& engine;
    History& history;
    std::array<DeckState, AudioEngine::numDecks> decks;
    double lastTimeMs = 0.0;
};

} // namespace bati
