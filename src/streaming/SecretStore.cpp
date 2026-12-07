#include "streaming/SecretStore.h"

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <dpapi.h>
#endif

namespace bati::secrets
{

juce::MemoryBlock protect (const juce::MemoryBlock& in)
{
   #if JUCE_WINDOWS
    DATA_BLOB input { (DWORD) in.getSize(), (BYTE*) in.getData() };
    DATA_BLOB output {};

    if (! CryptProtectData (&input, L"FluidoDJ", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &output))
        return {};

    juce::MemoryBlock result (output.pbData, output.cbData);
    LocalFree (output.pbData);
    return result;
   #else
    return in;
   #endif
}

bool unprotect (const juce::MemoryBlock& in, juce::MemoryBlock& out)
{
   #if JUCE_WINDOWS
    DATA_BLOB input { (DWORD) in.getSize(), (BYTE*) in.getData() };
    DATA_BLOB output {};

    if (! CryptUnprotectData (&input, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &output))
        return false;

    out = juce::MemoryBlock (output.pbData, output.cbData);
    LocalFree (output.pbData);
    return true;
   #else
    out = in;
    return true;
   #endif
}

bool save (const juce::File& file, const juce::String& text)
{
    const juce::MemoryBlock plain (text.toRawUTF8(), text.getNumBytesAsUTF8());
    const auto data = protect (plain);

    if (data.isEmpty() && ! plain.isEmpty())
        return false;

    file.getParentDirectory().createDirectory();
    return file.replaceWithData (data.getData(), data.getSize());
}

juce::String load (const juce::File& file)
{
    juce::MemoryBlock data, plain;

    if (! file.loadFileAsData (data) || data.isEmpty() || ! unprotect (data, plain))
        return {};

    return plain.toString();
}

} // namespace bati::secrets
