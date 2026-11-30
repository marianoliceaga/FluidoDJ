#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace bati
{

/** "About FluidoDJ": version, copyright, support contact, the end user license agreement
    and the third-party notices. The texts are embedded in the executable so that the
    portable build carries them too. Only one window is open at a time. */
class AboutWindow
{
public:
    static void show();

    static constexpr const char* supportEmail = "support@ideapixel.com.ar";
};

} // namespace bati
