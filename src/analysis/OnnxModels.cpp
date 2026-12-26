#include "analysis/OnnxModels.h"

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#endif

namespace bati::onnx
{

juce::File besideExecutable (const juce::String& name)
{
    return juce::File::getSpecialLocation (juce::File::currentExecutableFile).getSiblingFile (name);
}

bool isReady()
{
   #if FLUIDODJ_CLAP
    static const bool ready = []
    {
       #if JUCE_WINDOWS
        // Loaded by hand from next to the exe first: when it (or the Visual C++ runtime
        // it needs) is missing, this fails quietly, where the delay-load would throw.
        const auto dll = besideExecutable ("onnxruntime.dll");
        if (! dll.existsAsFile()
            || LoadLibraryExW (dll.getFullPathName().toWideCharPointer(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH) == nullptr)
            return false;
       #endif
        // An older onnxruntime.dll (Windows has one) gives no API of this version.
        const auto* api = OrtGetApiBase()->GetApi (ORT_API_VERSION);
        if (api == nullptr)
            return false;
        Ort::InitApi (api);
        return true;
    }();
    return ready;
   #else
    return false;
   #endif
}

#if FLUIDODJ_CLAP
std::unique_ptr<Ort::Session> openModel (Ort::Env& env, const juce::File& file)
{
    Ort::SessionOptions options;
    // One thread, the analysis thread (low priority): never compete with the audio while
    // a set is playing.
    options.SetIntraOpNumThreads (1);
    options.SetInterOpNumThreads (1);
    options.SetExecutionMode (ExecutionMode::ORT_SEQUENTIAL);
    options.AddConfigEntry ("session.intra_op.allow_spinning", "0");
    options.DisableCpuMemArena();

    const auto path = file.getFullPathName();
   #if JUCE_WINDOWS
    return std::make_unique<Ort::Session> (env, path.toWideCharPointer(), options);
   #else
    return std::make_unique<Ort::Session> (env, path.toRawUTF8(), options);
   #endif
}
#endif

} // namespace bati::onnx
