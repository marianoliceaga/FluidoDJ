#pragma once

#include <juce_core/juce_core.h>

#include <memory>

#if FLUIDODJ_CLAP
 // onnxruntime.dll is delay-loaded (see CMakeLists.txt): the app starts without it, and
 // the API is set up by hand only once the library is known to be there.
 #define ORT_API_MANUAL_INIT
 #include <onnxruntime_cxx_api.h>
 #undef ORT_API_MANUAL_INIT
#endif

/** What the ONNX models (CLAP for genres, Spleeter for vocals) share. */
namespace bati::onnx
{

/** Where the models and the runtime are: next to the executable. */
juce::File besideExecutable (const juce::String& name);

/** True when the build has ONNX Runtime and its library loads. */
bool isReady();

#if FLUIDODJ_CLAP
/** Opens a model to run on the calling thread alone. Only once isReady(); throws when the
    file is not a model. */
std::unique_ptr<Ort::Session> openModel (Ort::Env&, const juce::File&);
#endif

} // namespace bati::onnx
