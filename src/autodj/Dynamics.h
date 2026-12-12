#pragma once

#include <atomic>
#include <vector>

/** AlbumWall's "Normalizar" master: a gentle glue compressor followed by a lookahead limiter
    whose ceiling no sample ever exceeds. Ported from AlbumWall-DJ
    apps/web/src/player/dynamics.ts. Real-time safe once constructed. */
namespace bati::autodj
{

struct DynamicsOptions
{
    /** Highest sample level that leaves the limiter, in dBFS. */
    double ceilingDb = -3.0;
    /** Compressor threshold (dBFS of the short-term RMS level), ratio and soft knee. */
    double thresholdDb = -18.0;
    double ratio = 2.0;
    double kneeDb = 6.0;
    double attackSec = 0.02;
    double releaseSec = 0.25;
    /** Window of the compressor's RMS detector. */
    double rmsSec = 0.05;
    /** How far ahead the limiter looks, and how fast it lets go. */
    double lookaheadSec = 0.005;
    double limiterReleaseSec = 0.08;
};

/** Gain reduction (dB, at most 0) of the soft-knee compressor for an input level. */
double compressorCurve (double levelDb, const DynamicsOptions& = {});

class MasterDynamics
{
public:
    explicit MasterDynamics (double sampleRate, DynamicsOptions = {});

    /** Samples between input and output (the limiter's lookahead). */
    int getLatency() const { return delay; }

    /** How long switching on or off takes to glide (time constant). */
    static constexpr double switchSec = 0.15;

    /** Processes one block in place. `enabled` false passes the audio through untouched,
        with the same delay, so that switching never makes it jump; the gain reduction
        glides in or out over switchSec. */
    void process (float* left, float* right, int numSamples, bool enabled) noexcept;

    /** Gain the compressor and the limiter applied over about the last second, in dB
        (0 or less; 0 when disabled): the loudness that left against the loudness that
        came in. Any thread. */
    double getGainDb() const { return shownGainDb.load(); }

private:
    DynamicsOptions options;
    double ceiling;
    int delay;
    double rmsCoef, attackCoef, releaseCoef, limiterReleaseCoef;

    double meanSquare = 0.0, reductionDb = 0.0;
    std::vector<float> lineL, lineR;
    std::vector<double> needed, mins;
    std::vector<long long> minQueue;
    size_t queueHead = 0, queueTail = 0;
    double minSum;
    double envelope = 1.0;
    long long n = 0;
    double averageCoef = 0.0, averageIn = 0.0, averageOut = 0.0; // mean squares over about a second
    double switchCoef = 1.0, amount = 1.0; // how much of the processing is applied (glides)
    bool started = false;
    std::atomic<double> shownGainDb { 0.0 };
};

} // namespace bati::autodj
