#pragma once

#include "library/TrackMarks.h"

#include <atomic>
#include <vector>

namespace bati
{

/** Finds where a track has vocals, sung or spoken.

    Spleeter (Deezer, MIT), a pair of neural networks that split a song into the voice and
    everything else, says how much of each moment is voice; nothing is separated or kept,
    only that share is used. A moment counts as vocal when the voice is a fair part of the
    sound and loud enough against the rest of the track. Accuracy: docs/ANALYSIS.md.

    The networks run with ONNX Runtime from spleeter_vocals.onnx and
    spleeter_accompaniment.onnx (20 MB each) next to the executable. */
namespace VocalDetector
{
    /** True when the build has ONNX Runtime and the two model files are there. */
    bool isAvailable();

    /** Not known when not available, cancelled or failed; known and empty for an
        instrumental. */
    VocalMap analyse (const float* mono, int numSamples, double sampleRate, const std::atomic<bool>* cancel = nullptr);

    //== The decision, apart from the networks (for the tests) ======================
    /** Energy of the voice and of everything in one frame, 150 Hz to 6 kHz. */
    struct Frame { double voice = 0.0, total = 0.0; };
    inline constexpr double framesPerSecond = 44100.0 / 1024.0;

    std::vector<VocalMap::Stretch> decide (const std::vector<Frame>&);
}

} // namespace bati
