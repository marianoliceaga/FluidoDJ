#include "audio/AlbumWallChannel.h"

#include <algorithm>
#include <cmath>

namespace bati
{

namespace
{
    /** Filter coefficients are refreshed this often while they move. */
    constexpr int subBlock = 32;
    constexpr double pi = juce::MathConstants<double>::pi;

    struct Biquad
    {
        double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
        std::array<std::array<double, 4>, 2> state {}; // x1, x2, y1, y2 per channel

        void set (double nb0, double nb1, double nb2, double a0, double na1, double na2) noexcept
        {
            b0 = nb0 / a0; b1 = nb1 / a0; b2 = nb2 / a0; a1 = na1 / a0; a2 = na2 / a0;
        }

        void highPass (double hz, double q, double rate) noexcept
        {
            const auto w0 = 2.0 * pi * hz / rate, c = std::cos (w0), alpha = std::sin (w0) / (2.0 * q);
            set ((1.0 + c) / 2.0, -(1.0 + c), (1.0 + c) / 2.0, 1.0 + alpha, -2.0 * c, 1.0 - alpha);
        }

        void bandPass (double hz, double q, double rate) noexcept
        {
            const auto w0 = 2.0 * pi * hz / rate, c = std::cos (w0), alpha = std::sin (w0) / (2.0 * q);
            set (alpha, 0.0, -alpha, 1.0 + alpha, -2.0 * c, 1.0 - alpha);
        }

        /** Shelf slope 1, as Web Audio's lowshelf. */
        void lowShelf (double hz, double db, double rate) noexcept
        {
            const auto a = std::pow (10.0, db / 40.0);
            const auto w0 = 2.0 * pi * hz / rate, c = std::cos (w0);
            const auto alpha = std::sin (w0) / 2.0 * std::sqrt (2.0);
            const auto k = 2.0 * std::sqrt (a) * alpha;
            set (a * ((a + 1.0) - (a - 1.0) * c + k), 2.0 * a * ((a - 1.0) - (a + 1.0) * c), a * ((a + 1.0) - (a - 1.0) * c - k),
                 (a + 1.0) + (a - 1.0) * c + k, -2.0 * ((a - 1.0) + (a + 1.0) * c), (a + 1.0) + (a - 1.0) * c - k);
        }

        double process (int ch, double x) noexcept
        {
            auto& s = state[(size_t) ch];
            const auto y = b0 * x + b1 * s[0] + b2 * s[1] - a1 * s[2] - a2 * s[3];
            s = { x, s[0], y, s[2] };
            return y;
        }

        void reset() noexcept { state = {}; }
    };

    enum class Curve { linear, fadeOut, powerIn, powerOut };

    struct Segment
    {
        juce::int64 start = 0;
        double samples = 1.0;
        double to = 0.0;
        double from = 0.0;
        Curve curve = Curve::linear;
    };

    /** A few scheduled moves of one parameter, ordered by start; adding one drops every move
        that starts at or after it. */
    template <typename Event, size_t capacity = 16>
    struct Schedule
    {
        std::array<Event, capacity> events {};
        size_t size = 0;

        void clear() noexcept { size = 0; }

        void add (const Event& e) noexcept
        {
            size_t keep = 0;
            while (keep < size && events[keep].start < e.start)
                ++keep;
            size = keep;
            if (size < capacity)
                events[size++] = e;
        }

        bool due (juce::int64 t) const noexcept { return size > 0 && events[0].start <= t; }

        Event pop() noexcept
        {
            const auto e = events[0];
            for (size_t i = 1; i < size; ++i)
                events[i - 1] = events[i];
            --size;
            return e;
        }
    };

    struct LowCutEvent
    {
        juce::int64 start = 0;
        double db = 0.0;
    };
}

//==============================================================================
struct AlbumWallChannel::Voice
{
    Deck deck;
    juce::AudioBuffer<float> buffer;

    // Gain (fades and switches)
    double gain = 1.0;
    Schedule<Segment> gainMoves;
    bool gainRunning = false;
    Segment gainNow;
    std::atomic<double> shownGain { 1.0 };

    // Low shelf (the bass swap)
    Schedule<LowCutEvent> lowCuts;
    double lowDb = 0.0, lowTarget = 0.0, lowCoeffDb = 1.0;
    Biquad shelf;

    // High-pass (the build-up)
    Schedule<Segment> sweeps;
    bool sweepRunning = false;
    Segment sweepNow;
    double hz = autodj::filterOpenHz, coeffHz = -1.0;
    Biquad highPass;

    // Trim (the levelling)
    double level = 1.0, levelTarget = 1.0, levelStep = 0.0;
    std::atomic<double> shownLevel { 1.0 };

    // Handover to or from a deck
    double hand = 1.0, handFrom = 1.0, handTo = 1.0;
    juce::int64 handPos = 0, handLength = 0;
    bool handCurved = false;

    void render (int n, juce::int64 clock, double rate) noexcept
    {
        auto* l = buffer.getWritePointer (0);
        auto* r = buffer.getWritePointer (1);
        deck.render (l, r, n);
        const auto knob = 1.0 - std::exp (-1.0 / (knobSec * rate));

        for (int from = 0; from < n; from += subBlock)
        {
            const auto to = std::min (n, from + subBlock);
            const auto t0 = clock + from;

            // Filters follow their moves once per sub-block.
            while (sweeps.due (t0))
            {
                sweepNow = sweeps.pop();
                sweepNow.from = std::max (autodj::filterOpenHz, hz);
                sweepRunning = true;
            }

            if (sweepRunning)
            {
                const auto p = (double) (t0 - sweepNow.start) / sweepNow.samples;
                if (p >= 1.0 || sweepNow.samples <= 1.0)
                {
                    hz = sweepNow.to;
                    sweepRunning = false;
                }
                else
                {
                    // Exponential, so that the sweep rises evenly by ear.
                    hz = sweepNow.from * std::pow (sweepNow.to / sweepNow.from, p);
                }
            }

            if (! juce::exactlyEqual (hz, coeffHz))
            {
                highPass.highPass (juce::jlimit (autodj::filterOpenHz, rate * 0.45, hz), highPassQ, rate);
                coeffHz = hz;
            }

            if (std::abs (lowDb - lowCoeffDb) > 0.01)
            {
                shelf.lowShelf (lowCutHz, lowDb, rate);
                lowCoeffDb = lowDb;
            }

            for (int i = from; i < to; ++i)
            {
                const auto t = clock + i;

                while (lowCuts.due (t))
                    lowTarget = lowCuts.pop().db;
                lowDb += (lowTarget - lowDb) * knob;

                while (gainMoves.due (t))
                {
                    gainNow = gainMoves.pop();
                    gainNow.from = gain;
                    gainRunning = true;
                }

                if (gainRunning)
                {
                    const auto p = (double) (t - gainNow.start) / gainNow.samples;
                    if (p >= 1.0)
                    {
                        gain = gainNow.to;
                        gainRunning = false;
                    }
                    else
                    {
                        const auto f = gainNow.from, g = gainNow.to;
                        switch (gainNow.curve)
                        {
                            case Curve::linear:   gain = g + (f - g) * (1.0 - p); break;
                            case Curve::fadeOut:  gain = g + (f - g) * autodj::fadeOutCurve (p); break;
                            case Curve::powerIn:  gain = f + (1.0 - f) * std::sin (p * pi / 2.0); break;
                            case Curve::powerOut: gain = f * std::cos (p * pi / 2.0); break;
                        }
                    }
                }

                if (! juce::exactlyEqual (level, levelTarget))
                {
                    level += levelStep;
                    if ((levelStep >= 0.0 && level >= levelTarget) || (levelStep < 0.0 && level <= levelTarget))
                        level = levelTarget;
                }

                if (handPos < handLength)
                {
                    const auto p = (double) ++handPos / (double) handLength;
                    hand = handTo > handFrom ? handFrom + (handTo - handFrom) * handoverShape (p, true, handCurved)
                                             : handTo + (handFrom - handTo) * handoverShape (p, false, handCurved);
                }

                const auto g = gain * level * hand;
                l[i] = (float) (shelf.process (0, highPass.process (0, l[i])) * g);
                r[i] = (float) (shelf.process (1, highPass.process (1, r[i])) * g);
            }
        }

        shownGain = gain;
        shownLevel = level;
    }
};

//==============================================================================
/** Band-passed white noise rising from riserFromHz to riserToHz while it swells. */
struct AlbumWallChannel::Riser
{
    bool active = false;
    juce::int64 start = 0, end = 0, stopAt = 0;
    bool releasing = false;
    double releaseGain = 0.0;
    juce::uint32 seed = 0x9e3779b9u;
    Biquad band;

    double noise() noexcept
    {
        seed ^= seed << 13;
        seed ^= seed >> 17;
        seed ^= seed << 5;
        return seed / 4294967295.0 * 2.0 - 1.0;
    }

    void render (float* l, float* r, int n, juce::int64 clock, double rate) noexcept
    {
        if (! active)
            return;

        const auto release = 1.0 - std::exp (-1.0 / (0.02 * rate));

        for (int from = 0; from < n; from += subBlock)
        {
            const auto to = std::min (n, from + subBlock);
            const auto t0 = clock + from;
            const auto span = (double) std::max<juce::int64> (1, end - start);
            const auto p = juce::jlimit (0.0, 1.0, (double) (t0 - start) / span);
            band.bandPass (riserFromHz * std::pow (riserToHz / riserFromHz, p), 0.8, rate);

            for (int i = from; i < to; ++i)
            {
                const auto t = clock + i;
                if (t < start)
                    continue;

                if (releasing ? t >= stopAt : t >= end)
                {
                    active = false;
                    band.reset();
                    return;
                }

                // Swells slowly, then fast at the end; cut dead when the silence starts.
                double g;
                if (releasing)
                {
                    releaseGain += (0.0 - releaseGain) * release;
                    g = releaseGain;
                }
                else
                {
                    const auto q = (double) (t - start) / span;
                    g = 0.0001 * std::pow (riserGain / 0.0001, q);
                    releaseGain = g;
                }

                const auto v = (float) (band.process (0, noise()) * g);
                l[i] += v;
                r[i] += v;
            }
        }
    }
};

//==============================================================================
AlbumWallChannel::AlbumWallChannel()
{
    for (auto& v : voices)
    {
        v = std::make_unique<Voice>();
        v->deck.setKeyLock (true);
    }

    riserVoice = std::make_unique<Riser>();
}

AlbumWallChannel::~AlbumWallChannel() = default;

Deck& AlbumWallChannel::getDeck (int voice)            { return voices[(size_t) voice]->deck; }
double AlbumWallChannel::getGain (int voice) const     { return voices[(size_t) voice]->shownGain.load(); }

void AlbumWallChannel::push (const Command& c)
{
    const auto scope = fifo.write (1);
    if (scope.blockSize1 > 0)
        commands[(size_t) scope.startIndex1] = c;
    else
        jassertfalse; // the audio thread is not running or is far behind
}

void AlbumWallChannel::setGain (int voice, double value)
{
    push ({ Command::Type::gain, voice, value });
}

void AlbumWallChannel::fade (int voice, bool in, double durationSec)
{
    Command c { Command::Type::fade, voice, in ? 1.0 : 0.0, std::max (0.01, durationSec) };
    push (c);
}

void AlbumWallChannel::ramp (int voice, double to, double durationSec, double delaySec, autodj::GainCurve curve)
{
    push ({ Command::Type::ramp, voice, to, std::max (0.01, durationSec), std::max (0.0, delaySec), curve });
}

void AlbumWallChannel::setLowCut (int voice, bool on, double delaySec)
{
    Command c { Command::Type::lowCut, voice, on ? lowCutDb : 0.0, 0.0, std::max (0.0, delaySec) };
    push (c);
}

void AlbumWallChannel::setLevel (int voice, double gain, double rampSec)
{
    push ({ Command::Type::level, voice, gain, std::max (0.0, rampSec) });
}

void AlbumWallChannel::sweepHighPass (int voice, double hz, double durationSec, double delaySec)
{
    push ({ Command::Type::highPass, voice, hz, std::max (0.0, durationSec), std::max (0.0, delaySec) });
}

void AlbumWallChannel::riser (double durationSec, double delaySec)
{
    push ({ Command::Type::riser, 0, 0.0, std::max (0.1, durationSec), std::max (0.0, delaySec) });
}

void AlbumWallChannel::cancelRiser()
{
    push ({ Command::Type::cancelRiser });
}

//==============================================================================
void AlbumWallChannel::prepare (double rate, int maxBlockSize)
{
    sampleRate = rate;

    for (auto& v : voices)
    {
        v->deck.prepare (rate, maxBlockSize);
        v->buffer.setSize (2, maxBlockSize);
        v->coeffHz = -1.0;
        v->lowCoeffDb = 1.0;
    }

    scratch.setSize (2, maxBlockSize);
    dynamics = std::make_unique<autodj::MasterDynamics> (rate);
}

double AlbumWallChannel::getLevel (int voice) const
{
    return voices[(size_t) juce::jlimit (0, numVoices - 1, voice)]->shownLevel.load();
}

double AlbumWallChannel::getDynamicsGainDb() const
{
    return dynamics != nullptr ? dynamics->getGainDb() : 0.0;
}

void AlbumWallChannel::setHandoverGain (int voice, double value)
{
    Command c;
    c.type = Command::Type::handover;
    c.voice = voice;
    c.value = value;
    push (c);
}

void AlbumWallChannel::handoverRamp (int voice, double to, int samples, bool curved) noexcept
{
    auto& p = pendingRamps[(size_t) juce::jlimit (0, numVoices - 1, voice)];
    p.to = to;
    p.samples = samples;
    p.curved = curved;
    p.set = true;
}

double AlbumWallChannel::handoverShape (double p, bool in, bool curved) noexcept
{
    // At the middle each side is at 0.6: -1.4 dB for unrelated audio, +1.6 dB for the same.
    constexpr double exponent = 1.47;
    p = juce::jlimit (0.0, 1.0, p);
    if (! curved)
        return in ? p : 1.0 - p;

    const auto angle = p * juce::MathConstants<double>::halfPi;
    return std::pow (in ? std::sin (angle) : std::cos (angle), exponent);
}

int AlbumWallChannel::getLatency() const
{
    return dynamics != nullptr ? dynamics->getLatency() : 0;
}

void AlbumWallChannel::handle (const Command& c) noexcept
{
    const auto at = clock + (juce::int64) std::llround (c.delaySec * sampleRate);
    const auto samples = std::max (1.0, c.durationSec * sampleRate);
    auto& v = *voices[(size_t) juce::jlimit (0, numVoices - 1, c.voice)];

    switch (c.type)
    {
        case Command::Type::gain:
            v.gainMoves.clear();
            v.gainRunning = false;
            v.gain = c.value;
            break;

        case Command::Type::fade:
            v.gainMoves.clear();
            v.gainNow = { clock, samples, c.value, v.gain, c.value > 0.5 ? Curve::powerIn : Curve::powerOut };
            v.gainRunning = true;
            break;

        case Command::Type::ramp:
            v.gainMoves.add ({ at, samples, c.value, 0.0, c.curve == autodj::GainCurve::fadeOut ? Curve::fadeOut : Curve::linear });
            break;

        case Command::Type::lowCut:
            v.lowCuts.add ({ at, c.value });
            break;

        case Command::Type::level:
            v.levelTarget = c.value;
            if (c.durationSec <= 0.0)
                v.level = c.value;
            v.levelStep = (v.levelTarget - v.level) / samples;
            break;

        case Command::Type::highPass:
            v.sweeps.add ({ at, c.durationSec > 0.0 ? samples : 0.0, c.value, 0.0, Curve::linear });
            break;

        case Command::Type::riser:
        {
            auto& riser = *riserVoice;
            riser.active = true;
            riser.releasing = false;
            riser.start = at;
            riser.end = at + (juce::int64) samples;
            riser.band.reset();
            break;
        }

        case Command::Type::handover:
            v.hand = v.handFrom = v.handTo = c.value;
            v.handPos = v.handLength = 0;
            break;

        case Command::Type::cancelRiser:
            if (riserVoice->active)
            {
                riserVoice->releasing = true;
                riserVoice->stopAt = clock + (juce::int64) (0.1 * sampleRate);
            }
            break;
    }
}

void AlbumWallChannel::render (float* left, float* right, int numSamples) noexcept
{
    {
        const auto scope = fifo.read (fifo.getNumReady());
        for (int i = 0; i < scope.blockSize1; ++i) handle (commands[(size_t) (scope.startIndex1 + i)]);
        for (int i = 0; i < scope.blockSize2; ++i) handle (commands[(size_t) (scope.startIndex2 + i)]);
    }

    for (size_t i = 0; i < pendingRamps.size(); ++i)
    {
        auto& p = pendingRamps[i];
        if (! p.set)
            continue;

        auto& v = *voices[i];
        v.handFrom = v.hand;
        v.handTo = p.to;
        v.handPos = 0;
        v.handLength = std::max (1, p.samples);
        v.handCurved = p.curved;
        p.set = false;
    }

    juce::FloatVectorOperations::clear (left, numSamples);
    juce::FloatVectorOperations::clear (right, numSamples);

    for (auto& v : voices)
    {
        v->render (numSamples, clock, sampleRate);
        juce::FloatVectorOperations::add (left, v->buffer.getReadPointer (0), numSamples);
        juce::FloatVectorOperations::add (right, v->buffer.getReadPointer (1), numSamples);
    }

    riserVoice->render (left, right, numSamples, clock, sampleRate);

    if (dynamics != nullptr)
        dynamics->process (left, right, numSamples, normalize.load());

    clock += numSamples;
}

} // namespace bati
