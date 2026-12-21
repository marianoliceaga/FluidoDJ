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
    constexpr double spreadSeconds = 10.1; // a spread window, with a little room for resampling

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

std::vector<float> middleView (const std::vector<float>& input)
{
    if ((int) input.size() != inputSize)
        return {};
    return { input.begin(), input.begin() + embeddingSize };
}

std::vector<float> collectionView (const std::vector<float>& input)
{
    if ((int) input.size() != inputSize)
        return {};
    return { input.begin() + embeddingSize, input.end() };
}

std::vector<float> combineWindows (const float* windows, int numMiddle, int numSpread)
{
    if (windows == nullptr || numMiddle <= 0)
        return {};

    std::vector<float> out ((size_t) inputSize, 0.0f);

    // The middle: the raw embeddings averaged, as the shipped classifier was trained.
    for (int w = 0; w < numMiddle; ++w)
        for (int i = 0; i < embeddingSize; ++i)
            out[(size_t) i] += windows[w * embeddingSize + i] / (float) numMiddle;

    // The spread windows (or the middle ones for a short track), each normalised.
    const auto first = numSpread > 0 ? numMiddle : 0;
    const auto count = numSpread > 0 ? numSpread : numMiddle;
    std::vector<std::vector<double>> unit;
    for (int w = first; w < first + count; ++w)
    {
        const auto* e = windows + w * embeddingSize;
        double norm = 0.0;
        for (int i = 0; i < embeddingSize; ++i)
            norm += (double) e[i] * e[i];
        norm = std::sqrt (norm);
        std::vector<double> u ((size_t) embeddingSize, 0.0);
        if (norm > 0.0)
            for (int i = 0; i < embeddingSize; ++i)
                u[(size_t) i] = e[i] / norm;
        unit.push_back (std::move (u));
    }

    std::vector<double> mean ((size_t) embeddingSize, 0.0);
    for (const auto& u : unit)
        for (int i = 0; i < embeddingSize; ++i)
            mean[(size_t) i] += u[(size_t) i] / (double) count;
    double meanNorm = 0.0;
    for (auto v : mean)
        meanNorm += v * v;
    meanNorm = std::sqrt (meanNorm);

    for (int i = 0; i < embeddingSize; ++i)
    {
        double variance = 0.0;
        for (const auto& u : unit)
            variance += (u[(size_t) i] - mean[(size_t) i]) * (u[(size_t) i] - mean[(size_t) i]);
        out[(size_t) (embeddingSize + i)] = meanNorm > 0.0 ? (float) (mean[(size_t) i] / meanNorm) : 0.0f;
        out[(size_t) (2 * embeddingSize + i)] = (float) std::sqrt (variance / (double) count);
    }
    return out;
}

namespace
{
    /** Where the spread windows start, in samples of a track numSamples long (none for a
        track under a minute). */
    std::vector<juce::int64> spreadStarts (juce::int64 numSamples, double sampleRate)
    {
        std::vector<juce::int64> starts;
        if ((double) numSamples < 60.0 * sampleRate)
            return starts;
        for (int w = 0; w < spreadWindows; ++w)
        {
            const auto centre = 0.2 + 0.6 * w / (spreadWindows - 1); // 20 %, 32 %, ... 80 %
            const auto start = (juce::int64) (centre * (double) numSamples - 5.0 * sampleRate);
            starts.push_back (juce::jlimit ((juce::int64) 0, numSamples - (juce::int64) (spreadSeconds * sampleRate), start));
        }
        return starts;
    }

    /** The middle clip and the spread windows (at the track's rate) through the encoder. */
    std::vector<float> embedParts (const float* middle, int middleSamples,
                                   const std::vector<std::vector<float>>& spread, double sampleRate)
    {
        const auto audio = to48k (middle, middleSamples, sampleRate);
        const auto numMiddle = juce::jmin (maxWindows, (int) audio.size() / windowSamples);
        if (numMiddle == 0)
            return {};

        std::vector<float> input (audio.begin(), audio.begin() + (ptrdiff_t) numMiddle * windowSamples);
        int numSpread = 0;
        for (const auto& s : spread)
        {
            const auto w = to48k (s.data(), (int) s.size(), sampleRate);
            if ((int) w.size() < windowSamples)
            {
                // one window too short: use the middle ones for all of them
                input.resize ((size_t) numMiddle * windowSamples);
                numSpread = 0;
                break;
            }
            input.insert (input.end(), w.begin(), w.begin() + windowSamples);
            ++numSpread;
        }

       #if FLUIDODJ_CLAP
        const std::lock_guard<std::mutex> sl (encoderLock);
        auto* s = session();
        if (s == nullptr)
            return {};

        try
        {
            const auto windows = numMiddle + numSpread;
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

            return combineWindows (result[0].GetTensorData<float>(), numMiddle, numSpread);
        }
        catch (const std::exception& ex)
        {
            DBG ("CLAP encoder: " << ex.what());
            return {};
        }
       #else
        juce::ignoreUnused (numSpread);
        return {};
       #endif
    }
}

std::vector<float> embed (const float* mono, int numSamples, double sampleRate)
{
    if (! isAvailable() || mono == nullptr || sampleRate <= 0.0)
        return {};

    // The middle 30 seconds, then 10-second windows (at least one).
    const auto clip = (int) juce::jmin ((double) numSamples, clipSeconds * sampleRate);
    const auto start = (numSamples - clip) / 2;

    std::vector<std::vector<float>> spread;
    const auto length = (int) (spreadSeconds * sampleRate);
    for (auto s : spreadStarts (numSamples, sampleRate))
        spread.emplace_back (mono + s, mono + s + juce::jmin ((juce::int64) length, (juce::int64) numSamples - s));

    return embedParts (mono + start, clip, spread, sampleRate);
}

std::vector<float> embedFile (const juce::File& file, juce::AudioFormatManager& formats)
{
    if (! isAvailable())
        return {};

    auto reader = TrackRepair::openReader (formats, file); // a repaired copy stands in for a damaged file
    if (reader == nullptr || reader->lengthInSamples <= 0 || reader->sampleRate <= 0)
        return {};

    const auto rate = reader->sampleRate;
    const auto readMono = [&reader] (juce::int64 start, juce::int64 wanted)
    {
        const auto length = (int) juce::jmax ((juce::int64) 0, juce::jmin (reader->lengthInSamples - start, wanted));
        juce::AudioBuffer<float> buffer (2, length);
        reader->read (&buffer, 0, length, start, true, true);
        std::vector<float> mono ((size_t) length);
        for (int i = 0; i < length; ++i)
            mono[(size_t) i] = 0.5f * (buffer.getSample (0, i) + buffer.getSample (1, i));
        return mono;
    };

    const auto wanted = (juce::int64) (rate * clipSeconds);
    const auto middle = readMono (juce::jmax ((juce::int64) 0, (reader->lengthInSamples - wanted) / 2), wanted);

    std::vector<std::vector<float>> spread;
    for (auto s : spreadStarts (reader->lengthInSamples, rate))
        spread.push_back (readMono (s, (juce::int64) (spreadSeconds * rate)));

    return embedParts (middle.data(), (int) middle.size(), spread, rate);
}

Prediction predict (const std::vector<float>& embedding)
{
    const auto& m = classifierData();
    if ((int) embedding.size() == inputSize)
        return predict (middleView (embedding));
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
    if ((int) input.size() != clap::inputSize || ! clap::isAvailable())
        return isModelAvailable() ? predict (input) : Prediction {};

    const auto& m = clap::classifierData();
    if (m.featureVersion != clap::embeddingVersion)
        return {};

    // What the Collection says (from the spread windows): the classifier trained on it on
    // the PC, or (until that has run) the closest tracks' vote.
    const auto middle = clap::middleView (input);
    const auto spread = clap::collectionView (input);
    auto collection = memory != nullptr ? memory->classify (spread) : GenreMemory::Vote {};
    if (collection.isEmpty() && memory != nullptr)
        collection = memory->vote (spread, self);
    return mixOpinions (runModelProbabilities (middle, m), clap::zeroShot (middle), collection, m.writeThreshold);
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
