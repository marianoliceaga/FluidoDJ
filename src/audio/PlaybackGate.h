#pragma once

#include <functional>

namespace bati
{

/** Whether playback may start: closed when the trial has ended and there is no licence.
    Only starting is gated (decks, cue preview, AlbumWall); what already plays goes on, so
    the music never stops in the middle of a party. Open by default. */
namespace PlaybackGate
{
    void setOpen (bool open);
    bool isOpen();

    /** Called on the message thread when something tried to start while closed. */
    void setOnBlocked (std::function<void()>);

    /** True when playback may start; otherwise reports it (once per message loop turn)
        and returns false. Call it from the message thread. */
    bool request();
}

} // namespace bati
