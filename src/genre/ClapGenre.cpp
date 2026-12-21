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
    // From the measurement on the own library with a fixed test set of artists the shipped
    // classifier never heard (21/12/2026, improve_genre.py): 0.65 was right only 79 % of the
    // time; from 0.80, 92 % (on 2.5 % of the tracks). The 20/12 figure (85 % from 0.65) was
    // flattered by tracks the classifier had been trained on.
    static const Blend b { 0.80 };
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
    return mixOpinions (runModelProbabilities (input, m), clap::zeroShot (input), collection, m.writeThreshold);
}

Prediction mixOpinions (const std::vector<std::pair<juce::String, double>>& classifier,
                        const clap::ZeroShot& zero, const GenreMemory::Vote& collection,
                        double classifierThreshold)
{
    std::map<juce::String, double> result;
    double threshold = classifierThreshold;

    std::map<juce::String, double> known; // the shipped classifier's families, without "Otros"
    double other = 0.0;
    for (const auto& [family, p] : classifier)
        (family == styles::otherFamily ? other : known[family]) += p;

    if (! collection.isEmpty())
    {
        // Gated: the Collection decides how much goes to the classifier's families, and the
        // classifier splits that share among them (it knows them better). Families it
        // doesn't know keep the Collection's own probability.
        double knownTotal = 0.0;
        for (const auto& [family, p] : known)
            knownTotal += p;

        double gate = 0.0;
        for (const auto& [family, p] : collection.families)
        {
            if (known.count (family) > 0)
                gate += p;
            else
                result[family] += p;
        }
        for (const auto& [family, p] : known)
            result[family] += knownTotal > 0.0 ? gate * p / knownTotal : 0.0;
        threshold = blend().writeThreshold;
    }
    else
    {
        // The classifier alone: its "Otros" goes to the families it never learned, as
        // zero-shot sees them.
        result = known;
        double unknownTotal = 0.0;
        for (const auto& [family, p] : zero.families)
            if (known.count (family) == 0)
                unknownTotal += p;
        for (const auto& [family, p] : zero.families)
            if (known.count (family) == 0 && unknownTotal > 0.0 && other > 0.0)
                result[family] += other * p / unknownTotal;
        if (unknownTotal <= 0.0 && other > 0.0)
            result[styles::otherFamily] += other;

        // No classifier either: zero-shot alone, never sure enough to write.
        if (result.empty())
        {
            for (const auto& [family, p] : zero.families)
                result[family] = p;
            threshold = 2.0;
        }
    }

    if (result.empty())
        return {};

    const auto best = std::max_element (result.begin(), result.end(), [] (const auto& a, const auto& b) { return a.second < b.second; });
    Prediction p;
    p.family = best->first;
    p.confidence = best->second;
    p.sure = p.confidence >= threshold;
    return p;
}

} // namespace bati::genre
