#include "library/PlayTracker.h"

namespace bati
{

PlayTracker::PlayTracker (AudioEngine& e, History& h)
    : engine (e), history (h)
{
    lastTimeMs = juce::Time::getMillisecondCounterHiRes();
    startTimerHz (4);
}

void PlayTracker::timerCallback()
{
    const auto now = juce::Time::getMillisecondCounterHiRes();
    update ((now - lastTimeMs) * 0.001);
    lastTimeMs = now;
}

void PlayTracker::update (double seconds)
{
    for (int d = 0; d < AudioEngine::numDecks; ++d)
    {
        auto& state = decks[(size_t) d];
        auto& deck = engine.getDeck (d);
        const auto track = deck.getTrack();

        if (track != state.track)
            state = { track, 0.0, false };

        if (track == nullptr || state.recorded)
            continue;

        if (deck.isPlaying() && engine.isAudibleOnMaster (d))
            state.audibleSeconds += seconds;

        if (state.audibleSeconds >= secondsToCount)
        {
            history.recordPlay (track->info, d);
            state.recorded = true;
        }
    }
}

} // namespace bati
