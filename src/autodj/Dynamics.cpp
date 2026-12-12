#include "autodj/Dynamics.h"

#include <algorithm>
#include <cmath>

namespace bati::autodj
{

namespace
{
    double coefficient (double seconds, double sampleRate) { return std::exp (-1.0 / std::max (1.0, seconds * sampleRate)); }
    double toDb (double gain)                              { return 20.0 * std::log10 (std::max (gain, 1e-12)); }
    double fromDb (double db)                              { return std::pow (10.0, db / 20.0); }
}

double compressorCurve (double levelDb, const DynamicsOptions& o)
{
    const auto over = levelDb - o.thresholdDb;
    const auto slope = 1.0 / o.ratio - 1.0;
    if (2.0 * over < -o.kneeDb) return 0.0;
    if (2.0 * over > o.kneeDb)  return slope * over;
    return slope * (over + o.kneeDb / 2.0) * (over + o.kneeDb / 2.0) / (2.0 * o.kneeDb);
}

MasterDynamics::MasterDynamics (double sampleRate, DynamicsOptions o)
    : options (o),
      ceiling (fromDb (o.ceilingDb)),
      delay (std::max (1, (int) std::lround (o.lookaheadSec * sampleRate))),
      rmsCoef (coefficient (o.rmsSec, sampleRate)),
      attackCoef (coefficient (o.attackSec, sampleRate)),
      releaseCoef (coefficient (o.releaseSec, sampleRate)),
      limiterReleaseCoef (coefficient (o.limiterReleaseSec, sampleRate)),
      averageCoef (coefficient (1.0, sampleRate)),
      switchCoef (1.0 - coefficient (switchSec, sampleRate))
{
    const auto size = (size_t) delay + 1;
    lineL.assign (size, 0.0f);
    lineR.assign (size, 0.0f);
    needed.assign (size, 1.0);
    mins.assign (size, 1.0);
    minQueue.assign (size + 1, 0);
    minSum = (double) size;
}

void MasterDynamics::process (float* left, float* right, int numSamples, bool enabled) noexcept
{
    const auto size = (long long) delay + 1;
    const auto qsize = minQueue.size();

    // The very first block starts where it is asked to, without gliding.
    if (! started)
    {
        amount = enabled ? 1.0 : 0.0;
        started = true;
    }

    for (int i = 0; i < numSamples; ++i)
    {
        double l = left[i], r = right[i];

        // Compressor: stereo-linked RMS level, soft-knee curve, attack/release on the reduction.
        meanSquare = rmsCoef * meanSquare + (1.0 - rmsCoef) * 0.5 * (l * l + r * r);
        const auto target = compressorCurve (toDb (std::sqrt (meanSquare)), options);
        const auto c = target < reductionDb ? attackCoef : releaseCoef;
        reductionDb = c * reductionDb + (1.0 - c) * target;

        // Switching on or off glides over a few hundred milliseconds, so nothing jumps.
        amount += ((enabled ? 1.0 : 0.0) - amount) * switchCoef;
        if (amount > 1.0e-4)
        {
            const auto g = fromDb (reductionDb * amount);
            l *= g;
            r *= g;
        }

        // Limiter: the gain each sample needs, the minimum of that over the lookahead window,
        // and the average of those minimums over the window again. When a sample leaves the
        // delay line every minimum in the average already includes its own need, so it never
        // exceeds the ceiling.
        const auto slot = (size_t) (n % size);
        const auto peak = std::max (std::abs (l), std::abs (r));
        const auto need = peak > ceiling ? ceiling / peak : 1.0;
        needed[slot] = need;

        while (queueTail != queueHead && needed[(size_t) (minQueue[(queueTail + qsize - 1) % qsize] % size)] >= need)
            queueTail = (queueTail + qsize - 1) % qsize;

        minQueue[queueTail] = n;
        queueTail = (queueTail + 1) % qsize;

        while (minQueue[queueHead] <= n - size)
            queueHead = (queueHead + 1) % qsize;

        const auto windowMin = needed[(size_t) (minQueue[queueHead] % size)];
        minSum += windowMin - mins[slot];
        mins[slot] = windowMin;
        const auto smooth = std::min (1.0, minSum / (double) size);
        envelope = smooth < envelope ? smooth : limiterReleaseCoef * envelope + (1.0 - limiterReleaseCoef) * smooth;

        // Out goes the sample from `delay` samples ago.
        const auto outSlot = (size_t) ((n + 1) % size);
        const auto gain = 1.0 + (envelope - 1.0) * amount;
        const auto inL = (double) lineL[outSlot], inR = (double) lineR[outSlot];
        const auto dry = left[i], dryR = right[i]; // before the compressor, `delay` samples ahead
        left[i] = (float) (inL * gain);
        right[i] = (float) (inR * gain);

        // Loudness in and out, so the gain shown is what the ear gets (kicks weigh most).
        averageIn = averageCoef * averageIn + (1.0 - averageCoef) * 0.5 * ((double) dry * dry + (double) dryR * dryR);
        averageOut = averageCoef * averageOut + (1.0 - averageCoef) * 0.5 * ((double) left[i] * left[i] + (double) right[i] * right[i]);
        lineL[slot] = (float) l;
        lineR[slot] = (float) r;
        ++n;
    }

    shownGainDb = averageIn > 1.0e-12 ? std::min (0.0, 10.0 * std::log10 (std::max (averageOut, 1.0e-24) / averageIn)) : 0.0;
}

} // namespace bati::autodj
