#pragma once

#include <juce_core/juce_core.h>

namespace bati
{

class Licence;

/** The trial / licence window: days left or "trial over", a button to buy, and (direct
    channel) the box to enter the licence key. Shown at start-up when the trial is over,
    when something tries to play while it is over, and from the top bar. One at a time. */
class LicenceWindow
{
public:
    static void show (Licence&);

    /** Short text for the top-bar button ("Trial: 5 days", "Buy"); empty when licensed. */
    static juce::String badgeText (const Licence&);
};

} // namespace bati
