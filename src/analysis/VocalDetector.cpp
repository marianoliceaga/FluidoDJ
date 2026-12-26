#include "analysis/VocalDetector.h"

#include "analysis/OnnxModels.h"

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_dsp/juce_dsp.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <mutex>

namespace bati::VocalDetector
{

namespace
{
    // Spleeter's own numbers: the networks were trained on these spectrograms.
    constexpr double modelRate = 44100.0;
    constexpr int fftOrder = 12;
    constexpr int frameSize = 1 << fftOrder;
    constexpr int hop = 1024;
    constexpr int modelBins = 1024;   // up to 11 kHz
    constexpr int modelFrames = 512;  // 11.9 s
    constexpr int blocksPerRun = 2;   // the networks take a stereo pair: two stretches of mono instead

    // The voice is looked for where voices are.
    constexpr double lowestHz = 150.0, highestHz = 6000.0;

    // Chosen on the Jamendo corpus (docs/ANALYSIS.md). A stricter level than the most
    // accurate one there: synths taken for voices are the usual mistake in dance music.
    constexpr double minShareDb = -16.0; // voice against everything, at that moment
    constexpr double minLevelDb = -14.0; // voice against the track's loud moments
    constexpr int smoothFrames = 15;     // a third of a second
    constexpr int medianFrames = 43;     // a second

    std::vector<double> movingAverage (const std::vector<double>& values, int width)
    {
        const auto n = (int) values.size();
        const auto half = width / 2;
        std::vector<double> prefix ((size_t) n + 1, 0.0), out ((size_t) n);
        for (int i = 0; i < n; ++i)
            prefix[(size_t) i + 1] = prefix[(size_t) i] + values[(size_t) i];
        for (int i = 0; i < n; ++i)
        {
            const auto from = std::max (0, i - half), to = std::min (n, i + half + 1);
            out[(size_t) i] = std::max (0.0, prefix[(size_t) to] - prefix[(size_t) from]) / (to - from);
        }
        return out;
    }

   #if FLUIDODJ_CLAP
    juce::File modelFile (const char* name) { return onnx::besideExecutable (name); }

    struct Networks
    {
        Ort::Env env { ORT_LOGGING_LEVEL_ERROR, "FluidoDJ" };
        std::unique_ptr<Ort::Session> voice, rest;
    };

    std::mutex networksLock;
    std::unique_ptr<Networks> networks;
    bool networksFailed = false;

    /** Loaded on first use and kept for the session. Call with networksLock held. */
    Networks* getNetworks()
    {
        if (networks == nullptr && ! networksFailed)
        {
            try
            {
                auto n = std::make_unique<Networks>();
                n->voice = onnx::openModel (n->env, modelFile ("spleeter_vocals.onnx"));
                n->rest  = onnx::openModel (n->env, modelFile ("spleeter_accompaniment.onnx"));
                networks = std::move (n);
            }
            catch (const std::exception& ex)
            {
                DBG ("Vocal detection: " << ex.what());
                networksFailed = true;
            }
        }
        return networks.get();
    }

    /** Magnitudes of one frame (Hann window), centred nowhere: it starts at `start`. */
    void spectrum (juce::dsp::FFT& fft, const std::vector<float>& window, const float* mono, int numSamples, int start,
                   std::vector<float>& buffer, float* out)
    {
        const auto n = juce::jlimit (0, frameSize, numSamples - start);
        for (int i = 0; i < n; ++i)
            buffer[(size_t) i] = mono[start + i] * window[(size_t) i];
        std::fill (buffer.begin() + n, buffer.end(), 0.0f);
        fft.performFrequencyOnlyForwardTransform (buffer.data(), true);
        std::copy (buffer.begin(), buffer.begin() + modelBins, out);
    }

    std::vector<Frame> measure (Networks& nets, const float* mono, int numSamples, const std::atomic<bool>* cancel)
    {
        const auto count = juce::jmax (1, (numSamples - frameSize) / hop + 1);
        const auto firstBin = (int) std::ceil (lowestHz * frameSize / modelRate);
        const auto lastBin = (int) std::floor (highestHz * frameSize / modelRate);

        juce::dsp::FFT fft (fftOrder);
        std::vector<float> window ((size_t) frameSize), buffer ((size_t) frameSize * 2);
        for (int i = 0; i < frameSize; ++i)
            window[(size_t) i] = 0.5f - 0.5f * std::cos (2.0f * juce::MathConstants<float>::pi * (float) i / (float) frameSize);

        constexpr size_t blockSize = (size_t) modelFrames * modelBins;
        std::vector<float> input (blockSize * blocksPerRun);
        const std::array<int64_t, 4> shape { blocksPerRun, 1, modelFrames, modelBins };
        const auto memory = Ort::MemoryInfo::CreateCpu (OrtArenaAllocator, OrtMemTypeDefault);
        const char* inputs[] { "x" };
        const char* outputs[] { "y" };
        std::vector<Frame> frames ((size_t) count);

        for (int first = 0; first < count; first += modelFrames * blocksPerRun)
        {
            if (cancel != nullptr && cancel->load())
                return {};

            std::fill (input.begin(), input.end(), 0.0f);
            const auto here = std::min (modelFrames * blocksPerRun, count - first);
            for (int f = 0; f < here; ++f)
                spectrum (fft, window, mono, numSamples, (first + f) * hop, buffer, input.data() + (size_t) f * modelBins);

            auto tensor = Ort::Value::CreateTensor<float> (memory, input.data(), input.size(), shape.data(), shape.size());
            const auto voice = nets.voice->Run (Ort::RunOptions { nullptr }, inputs, &tensor, 1, outputs, 1);
            if (cancel != nullptr && cancel->load())
                return {};
            const auto rest = nets.rest->Run (Ort::RunOptions { nullptr }, inputs, &tensor, 1, outputs, 1);

            if (voice[0].GetTensorTypeAndShapeInfo().GetElementCount() != input.size()
                 || rest[0].GetTensorTypeAndShapeInfo().GetElementCount() != input.size())
                return {};

            const auto* v = voice[0].GetTensorData<float>();
            const auto* r = rest[0].GetTensorData<float>();

            for (int f = 0; f < here; ++f)
            {
                auto& frame = frames[(size_t) (first + f)];
                for (int k = firstBin; k <= lastBin; ++k)
                {
                    const auto i = (size_t) f * modelBins + (size_t) k;
                    const auto vv = (double) v[i] * v[i], rr = (double) r[i] * r[i];
                    const auto share = vv / (vv + rr + 1.0e-10);
                    const auto mix = (double) input[i];
                    frame.voice += share * mix * share * mix;
                    frame.total += mix * mix;
                }
            }
        }
        return frames;
    }
   #endif
}

bool isAvailable()
{
   #if FLUIDODJ_CLAP
    static const bool available = modelFile ("spleeter_vocals.onnx").existsAsFile()
                                   && modelFile ("spleeter_accompaniment.onnx").existsAsFile() && onnx::isReady();
    return available;
   #else
    return false;
   #endif
}

std::vector<VocalMap::Stretch> decide (const std::vector<Frame>& frames)
{
    if (frames.empty())
        return {};

    std::vector<double> voice, total;
    for (const auto& f : frames)
    {
        voice.push_back (f.voice);
        total.push_back (f.total);
    }
    voice = movingAverage (voice, smoothFrames);
    total = movingAverage (total, smoothFrames);

    auto sorted = total;
    const auto loud = sorted.begin() + (ptrdiff_t) (sorted.size() * 9 / 10);
    std::nth_element (sorted.begin(), loud, sorted.end());
    const auto reference = *loud;
    if (reference <= 1.0e-9)
        return {}; // silence

    const auto minShare = std::pow (10.0, minShareDb / 10.0), minLevel = std::pow (10.0, minLevelDb / 10.0) * reference;
    const auto n = (int) frames.size();
    std::vector<int> prefix ((size_t) n + 1, 0);
    for (size_t i = 0; i < (size_t) n; ++i)
        prefix[i + 1] = prefix[i] + (voice[i] > minShare * total[i] && voice[i] > minLevel ? 1 : 0);

    // The majority over a second: short gaps between words close, blips go.
    std::vector<VocalMap::Stretch> stretches;
    const auto timeOf = [] (int frame) { return frame <= 0 ? 0.0 : (frame + 0.5 * frameSize / hop - 0.5) / framesPerSecond; };
    auto inside = false;

    for (int i = 0; i <= n; ++i)
    {
        auto vocal = false;
        if (i < n)
        {
            const auto from = std::max (0, i - medianFrames / 2), to = std::min (n, i + medianFrames / 2 + 1);
            vocal = 2 * (prefix[(size_t) to] - prefix[(size_t) from]) > to - from;
        }
        if (vocal && ! inside)
            stretches.push_back ({ timeOf (i), 0.0 });
        else if (! vocal && inside)
            stretches.back().end = timeOf (i);
        inside = vocal;
    }
    return stretches;
}

VocalMap analyse (const float* mono, int numSamples, double sampleRate, const std::atomic<bool>* cancel)
{
    if (! isAvailable() || mono == nullptr || numSamples <= 0 || sampleRate <= 0.0)
        return {};

   #if FLUIDODJ_CLAP
    std::vector<float> resampled;
    if (std::abs (sampleRate - modelRate) > 0.5)
    {
        const auto ratio = sampleRate / modelRate;
        std::vector<float> in (mono, mono + numSamples);
        in.resize ((size_t) numSamples + 256, 0.0f); // the interpolator reads a little ahead
        numSamples = (int) std::floor (numSamples / ratio);
        resampled.resize ((size_t) numSamples);
        juce::WindowedSincInterpolator().process (ratio, in.data(), resampled.data(), numSamples);
        mono = resampled.data();
    }

    const std::lock_guard<std::mutex> sl (networksLock);
    auto* nets = getNetworks();
    if (nets == nullptr)
        return {};

    try
    {
        const auto frames = measure (*nets, mono, numSamples, cancel);
        return frames.empty() ? VocalMap {} : VocalMap (decide (frames));
    }
    catch (const std::exception& ex)
    {
        DBG ("Vocal detection: " << ex.what());
        return {};
    }
   #else
    juce::ignoreUnused (cancel);
    return {};
   #endif
}

} // namespace bati::VocalDetector
