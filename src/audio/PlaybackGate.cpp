#include "audio/PlaybackGate.h"

#include <juce_events/juce_events.h>

#include <atomic>

namespace bati::PlaybackGate
{

namespace
{
    std::atomic<bool> open { true };
    std::function<void()> onBlocked;
    bool reportPending = false;
}

void setOpen (bool shouldBeOpen) { open = shouldBeOpen; }
bool isOpen()                    { return open.load(); }

void setOnBlocked (std::function<void()> f) { onBlocked = std::move (f); }

bool request()
{
    if (open.load())
        return true;

    // A MIDI pad or key repeat can ask many times in a row: one report is enough.
    if (onBlocked != nullptr && ! reportPending)
    {
        reportPending = true;
        juce::MessageManager::callAsync ([]
        {
            reportPending = false;
            if (onBlocked != nullptr)
                onBlocked();
        });
    }

    return false;
}

} // namespace bati::PlaybackGate
