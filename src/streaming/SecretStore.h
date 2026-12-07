#pragma once

#include <juce_core/juce_core.h>

namespace bati::secrets
{

/** Keeps small secrets (a service's sign-in tokens) in a file only this Windows user can
    read back: the bytes are encrypted with DPAPI (CryptProtectData), tied to the user's
    Windows account. On other systems (only the tests run there) they are stored as is. */

juce::MemoryBlock protect (const juce::MemoryBlock&);
bool unprotect (const juce::MemoryBlock& in, juce::MemoryBlock& out);

/** Writes text to the file, protected. False if it cannot be written. */
bool save (const juce::File&, const juce::String& text);

/** The text saved with save(); empty if the file is missing or cannot be read back
    (another user, another computer). */
juce::String load (const juce::File&);

} // namespace bati::secrets
