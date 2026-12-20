#include "genre/ClapGenre.h"

#include "genre/StyleCatalog.h"

#include <map>
#include "audio/TrackRepair.h"

#include "genre/GenreFeatures.h"

#include <mutex>

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#endif

#if FLUIDODJ_CLAP
 // onnxruntime.dll is delay-loaded (see CMakeLists.txt): the app starts without it, and
 // the API is set up by hand only once the library is known to be there.
 #define ORT_API_MANUAL_INIT
 #include <onnxruntime_cxx_api.h>
#endif

namespace bati::genre::clap
{

namespace
{
    constexpr double encoderRate = 48000.0;
    constexpr int windowSamples = 480000; // 10 s at 48 kHz: the encoder's input
    constexpr int maxWindows = 3;
    constexpr double clipSeconds = 30.0;  // the middle of the track, as in training

    juce::File besideExecutable (const juce::String& name)
    {
        return juce::File::getSpecialLocation (juce::File::currentExecutableFile).getSiblingFile (name);
    }

    /** Linear-phase resampling to 48 kHz (windowed sinc). */
    std::vector<float> to48k (const float* mono, int numSamples, double sampleRate)
    {
        if (std::abs (sampleRate - encoderRate) < 0.5)
            return { mono, mono + numSamples };

        const auto ratio = sampleRate / encoderRate;
        const auto outSamples = (int) std::floor ((double) numSamples / ratio);
        std::vector<float> in (mono, mono + numSamples);
        in.resize ((size_t) numSamples + 256, 0.0f); // the interpolator reads a little ahead
        std::vector<float> out ((size_t) juce::jmax (0, outSamples));
        juce::WindowedSincInterpolator interpolator;
        interpolator.process (ratio, in.data(), out.data(), outSamples);
        return out;
    }

   #if FLUIDODJ_CLAP
    /** The encoder, loaded on first use and kept for the session. */
    struct Encoder
    {
        Ort::Env env { ORT_LOGGING_LEVEL_ERROR, "FluidoDJ" };
        std::unique_ptr<Ort::Session> session;
    };

    std::mutex encoderLock;
    std::unique_ptr<Encoder> encoder;
    bool encoderFailed = false;

    bool runtimeReady()
    {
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
    }

    /** The encoder's session; null when it can't be loaded. Call with encoderLock held. */
    Ort::Session* session()
    {
        if (encoder == nullptr && ! encoderFailed)
        {
            try
            {
                auto e = std::make_unique<Encoder>();
                Ort::SessionOptions options;
                // One thread, the analysis thread (low priority): never compete with the
                // audio while a set is playing.
                options.SetIntraOpNumThreads (1);
                options.SetInterOpNumThreads (1);
                options.SetExecutionMode (ExecutionMode::ORT_SEQUENTIAL);
                options.AddConfigEntry ("session.intra_op.allow_spinning", "0");
                options.DisableCpuMemArena();
                const auto path = encoderFile().getFullPathName();
               #if JUCE_WINDOWS
                e->session = std::make_unique<Ort::Session> (e->env, path.toWideCharPointer(), options);
               #else
                e->session = std::make_unique<Ort::Session> (e->env, path.toRawUTF8(), options);
               #endif
                encoder = std::move (e);
            }
            catch (const std::exception& ex)
            {
                DBG ("CLAP encoder: " << ex.what());
                encoderFailed = true;
            }
        }
        return encoder != nullptr ? encoder->session.get() : nullptr;
    }
   #endif
}

const ModelData& classifierData() { return clapModelData(); }

juce::File encoderFile() { return besideExecutable ("clap_audio.onnx"); }

bool isAvailable()
{
   #if FLUIDODJ_CLAP
    const auto& m = classifierData();
    static const bool filesThere = encoderFile().existsAsFile() && runtimeReady();
    return filesThere && m.realMusic && m.featureVersion == embeddingVersion && ! m.classes.empty()
        && (int) m.mean.size() == embeddingSize;
   #else
    return false;
   #endif
}

std::vector<float> embed (const float* mono, int numSamples, double sampleRate)
{
    if (! isAvailable() || mono == nullptr || sampleRate <= 0.0)
        return {};

    // The middle 30 seconds, then 10-second windows (at least one).
    const auto clip = (int) juce::jmin ((double) numSamples, clipSeconds * sampleRate);
    const auto start = (numSamples - clip) / 2;
    const auto audio = to48k (mono + start, clip, sampleRate);
    const auto windows = juce::jmin (maxWindows, (int) audio.size() / windowSamples);
    if (windows == 0)
        return {};

   #if FLUIDODJ_CLAP
    const std::lock_guard<std::mutex> sl (encoderLock);
    auto* s = session();
    if (s == nullptr)
        return {};

    try
    {
        std::vector<float> input (audio.begin(), audio.begin() + (ptrdiff_t) windows * windowSamples);
        const std::array<int64_t, 2> shape { windows, windowSamples };
        const auto memory = Ort::MemoryInfo::CreateCpu (OrtArenaAllocator, OrtMemTypeDefault);
        auto tensor = Ort::Value::CreateTensor<float> (memory, input.data(), input.size(), shape.data(), shape.size());
        const char* inputs[] { "audio" };
        const char* outputs[] { "embedding" };
        auto result = s->Run (Ort::RunOptions { nullptr }, inputs, &tensor, 1, outputs, 1);

        const auto info = result[0].GetTensorTypeAndShapeInfo();
        const auto dims = info.GetShape();
        if (dims.size() != 2 || dims[0] != windows || dims[1] != embeddingSize)
            return {};

        const auto* e = result[0].GetTensorData<float>();
        std::vector<float> mean ((size_t) embeddingSize, 0.0f);
        for (int w = 0; w < windows; ++w)
            for (int i = 0; i < embeddingSize; ++i)
                mean[(size_t) i] += e[w * embeddingSize + i] / (float) windows;
        return mean;
    }
    catch (const std::exception& ex)
    {
        DBG ("CLAP encoder: " << ex.what());
        return {};
    }
   #else
    return {};
   #endif
}

std::vector<float> embedFile (const juce::File& file, juce::AudioFormatManager& formats)
{
    if (! isAvailable())
        return {};

    auto reader = TrackRepair::openReader (formats, file); // a repaired copy stands in for a damaged file
    if (reader == nullptr || reader->lengthInSamples <= 0 || reader->sampleRate <= 0)
        return {};

    const auto rate = reader->sampleRate;
    const auto wanted = (juce::int64) (rate * clipSeconds);
    const auto start = juce::jmax ((juce::int64) 0, (reader->lengthInSamples - wanted) / 2);
    const auto length = (int) juce::jmin (reader->lengthInSamples - start, wanted);
    juce::AudioBuffer<float> buffer (2, length);
    reader->read (&buffer, 0, length, start, true, true);

    std::vector<float> mono ((size_t) length);
    for (int i = 0; i < length; ++i)
        mono[(size_t) i] = 0.5f * (buffer.getSample (0, i) + buffer.getSample (1, i));

    return embed (mono.data(), length, rate);
}

Prediction predict (const std::vector<float>& embedding)
{
    const auto& m = classifierData();
    if (m.featureVersion != embeddingVersion || (int) embedding.size() != embeddingSize)
        return {};
    return runModel (embedding, m);
}

} // namespace bati::genre::clap

namespace bati::genre
{

std::vector<float> modelInput (const float* mono, int numSamples, double sampleRate)
{
    if (auto e = clap::embed (mono, numSamples, sampleRate); ! e.empty())
        return e;
    return extract (mono, numSamples, sampleRate);
}

std::vector<float> modelInputFromFile (const juce::File& file, juce::AudioFormatManager& formats)
{
    if (auto e = clap::embedFile (file, formats); ! e.empty())
        return e;
    return extractFromFile (file, formats);
}

Prediction predictWithBestModel (const std::vector<float>& input)
{
    return predictWithBestModel (input, nullptr);
}

const Blend& blend()
{
    // Placeholder values until the measurement on the own library (eval_genre.py).
    static const Blend b { 1.0, 0.5, 0.25, 0.6 };
    return b;
}

Prediction predictWithBestModel (const std::vector<float>& input, const GenreMemory* memory, const juce::File& self)
{
    if ((int) input.size() != clap::embeddingSize || ! clap::isAvailable())
        return isModelAvailable() ? predict (input) : Prediction {};

    const auto& m = clap::classifierData();
    if (m.featureVersion != clap::embeddingVersion)
        return {};

    // What the Collection says: the classifier trained on it on the PC, or (until that
    // has run) the closest tracks' vote.
    auto collection = memory != nullptr ? memory->classify (input) : GenreMemory::Vote {};
    if (collection.isEmpty() && memory != nullptr)
        collection = memory->vote (input, self);
    return mixOpinions (runModelProbabilities (input, m), clap::zeroShot (input), collection);
}

Prediction mixOpinions (const std::vector<std::pair<juce::String, double>>& classifier,
                        const clap::ZeroShot& zero, const GenreMemory::Vote& collection)
{
    // The classifier's "Otros" goes to the families it never learned, as zero-shot sees them.
    double other = 0.0;
    std::map<juce::String, double> base;
    for (const auto& [family, p] : classifier)
        (family == styles::otherFamily ? other : base[family]) += p;

    double unknownTotal = 0.0;
    for (const auto& [family, p] : zero.families)
        if (base.count (family) == 0)
            unknownTotal += p;
    for (const auto& [family, p] : zero.families)
        if (base.count (family) == 0 && unknownTotal > 0.0)
            base[family] += other * p / unknownTotal;
    if (unknownTotal <= 0.0 && other > 0.0)
        base[styles::otherFamily] += other;

    // Log-linear: every opinion multiplies in, raised to its weight. A family one opinion
    // doesn't know gets a tiny probability from it instead of ruling it out.
    std::map<juce::String, double> zeroMap, collectionMap;
    for (const auto& [family, p] : zero.families)
        zeroMap[family] = p;
    for (const auto& [family, p] : collection.families)
        collectionMap[family] = p;

    std::map<juce::String, bool> all;
    for (const auto* m : { &base, &zeroMap, &collectionMap })
        for (const auto& [family, p] : *m)
            all[family] = true;
    if (all.empty())
        return {};

    const auto& w = blend();
    const auto logOf = [] (const std::map<juce::String, double>& m, const juce::String& family)
    {
        const auto it = m.find (family);
        return std::log (std::max (it != m.end() ? it->second : 0.0, 1e-6));
    };

    std::vector<std::pair<juce::String, double>> logits;
    for (const auto& [family, unused] : all)
    {
        double l = 0.0;
        if (! base.empty())          l += w.classifier * logOf (base, family);
        if (! collectionMap.empty()) l += w.collection * logOf (collectionMap, family);
        if (! zeroMap.empty())       l += w.zeroShot * logOf (zeroMap, family);
        logits.emplace_back (family, l);
    }

    const auto top = std::max_element (logits.begin(), logits.end(), [] (const auto& a, const auto& b) { return a.second < b.second; });
    double total = 0.0;
    for (const auto& [family, l] : logits)
        total += std::exp (l - top->second);

    Prediction p;
    p.family = top->first;
    p.confidence = 1.0 / total;
    p.sure = p.confidence >= w.writeThreshold;
    return p;
}

} // namespace bati::genre
