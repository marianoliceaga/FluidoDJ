#pragma once

#include <juce_events/juce_events.h>

namespace bati
{

/** Which deck receives the deck-scoped keyboard actions. */
class DeckFocus : public juce::ChangeBroadcaster
{
public:
    int get() const { return focused; }

    void set (int deck)
    {
        if (deck != focused)
        {
            focused = deck;
            sendChangeMessage();
        }
    }

    void toggle() { set (1 - focused); }

private:
    int focused = 0;
};

} // namespace bati
