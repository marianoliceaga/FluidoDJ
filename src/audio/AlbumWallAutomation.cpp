#include "audio/AlbumWallAutomation.h"

#include <algorithm>
#include <cmath>

namespace bati
{

namespace
{
    /** The riser's band-pass follows its sweep this often. */
    constexpr int subBlock = 32;
    constexpr double pi = juce::MathConstants<double>::pi;

    /** The mixer's filter knob: HP cutoff = filterLowHz * (filterHighHz / filterLowHz)^position
        (ChannelStrip::updateFilterCutoff). */
    constexpr double filterLowHz = 20.0, filterHighHz = 8000.0;

    struct Biquad
    {
        double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
        std::array<std::array<double, 4>, 2> state {}; // x1, x2, y1, y2 per channel

        void set (double nb0, double nb1, double nb2, double a0, double na1, double na2) noexcept
        {
            b0 = nb0 / a0; b1 = nb1 / a0; b2 = nb2 / a0; a1 = na1 / a0; a2 = na2 / a0;
        }

        void bandPass (double hz, double q, double rate) noexcept
        {
            const auto w0 = 2.0 * pi * hz / rate, c = std::cos (w0), alpha = std::sin (w0) / (2.0 * q);
            set (alpha, 0.0, -alpha, 1.0 + alpha, -2.0 * c, 1.0 - alpha);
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

    /** A few scheduled moves of one control, ordered by start; adding one drops every move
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
        juce::int64 nextStart() const noexcept  { return events[0].start; }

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
        bool on = false;
    };

    double gainCurveAt (const Segment& s, double p) noexcept
    {
        const auto f = s.from, g = s.to;
        switch (s.curve)
        {
            case Curve::linear:   return g + (f - g) * (1.0 - p);
            case Curve::fadeOut:  return g + (f - g) * autodj::fadeOutCurve (p);
            case Curve::powerIn:  return f + (1.0 - f) * std::sin (p * pi / 2.0);
            case Curve::powerOut: return f * std::cos (p * pi / 2.0);
        }
        return g;
    }

    double progress (const Segment& s, juce::int64 t) noexcept
    {
        return s.samples <= 1.0 ? 1.0 : juce::jlimit (0.0, 1.0, (double) (t - s.start) / s.samples);
    }

    double dbToGain (double db) noexcept { return std::pow (10.0, db / 20.0); }
    double gainToDb (double g) noexcept  { return 20.0 * std::log10 (std::max (g, 1.0e-6)); }
}

//==============================================================================
/** What AlbumWall does with one deck's channel. */
struct AlbumWallAutomation::Lane
{
    // Gain (the fader)
    Schedule<Segment> gainMoves;
    bool gainRunning = false;
    Segment gainNow;
    std::atomic<double> shownGain { 1.0 };

    // Low knob (the bass swap)
    Schedule<LowCutEvent> lowCuts;
    bool cut = false;
    float savedLow = 0.0f;

    // Filter knob (the build-up)
    Schedule<Segment> sweeps;
    bool sweepRunning = false;
    Segment sweepNow;

    // Gain knob (the levelling)
    bool levelRunning = false;
    double level = 1.0, levelTarget = 1.0, levelStep = 0.0;
    std::atomic<double> shownLevel { 1.0 };

    void clear() noexcept
    {
        gainMoves.clear();
        gainRunning = false;
        lowCuts.clear();
        sweeps.clear();
        sweepRunning = false;
        levelRunning = false;
    }

    double currentHz (const ChannelStrip::Params& strip) const noexcept
    {
        const auto f = strip.filter.load();
        return f > 0.0f ? hzOfFilter (f) : autodj::filterOpenHz;
    }

    void apply (ChannelStrip::Params& strip, juce::int64 clock, int n) noexcept
    {
        const auto end = clock + n;

        // Fader
        {
            while (gainMoves.due (end))
            {
                const auto start = gainMoves.nextStart();
                const auto from = gainRunning ? gainCurveAt (gainNow, progress (gainNow, start))
                                              : gainOfFader (strip.volume.load());
                gainNow = gainMoves.pop();
                gainNow.from = from;
                gainRunning = true;
            }

            if (gainRunning)
            {
                const auto p = progress (gainNow, end);
                strip.volume = faderFor (gainCurveAt (gainNow, p));
                gainRunning = p < 1.0;
            }

            shownGain = gainOfFader (strip.volume.load());
        }

        // Low knob
        while (lowCuts.due (end))
        {
            const auto on = lowCuts.pop().on;
            if (on && ! cut)
            {
                savedLow = strip.lowDb.load();
                strip.lowDb = lowCutDb;
                cut = true;
            }
            else if (! on && cut)
            {
                strip.lowDb = savedLow;
                cut = false;
            }
        }

        // Filter knob: exponential, so that the sweep rises evenly by ear.
        while (sweeps.due (end))
        {
            const auto start = sweeps.nextStart();
            double from = currentHz (strip);
            if (sweepRunning)
            {
                const auto p = progress (sweepNow, start);
                from = sweepNow.from * std::pow (sweepNow.to / sweepNow.from, p);
            }
            sweepNow = sweeps.pop();
            sweepNow.from = std::max (autodj::filterOpenHz, from);
            sweepNow.to = std::max (autodj::filterOpenHz, sweepNow.to);
            sweepRunning = true;
        }

        if (sweepRunning)
        {
            const auto p = progress (sweepNow, end);
            const auto hz = p >= 1.0 ? sweepNow.to : sweepNow.from * std::pow (sweepNow.to / sweepNow.from, p);
            strip.filter = filterFor (hz);
            sweepRunning = p < 1.0;
        }

        // Gain knob
        if (levelRunning)
        {
            level += levelStep * n;
            if ((levelStep >= 0.0 && level >= levelTarget) || (levelStep < 0.0 && level <= levelTarget))
            {
                level = levelTarget;
                levelRunning = false;
            }
            strip.gainDb = (float) juce::jlimit ((double) ChannelStrip::gainMinDb, (double) ChannelStrip::gainMaxDb, gainToDb (level));
        }

        shownLevel = dbToGain (strip.gainDb.load());
    }
};

//==============================================================================
/** Band-passed white noise rising from riserFromHz to riserToHz while it swells. */
struct AlbumWallAutomation::Riser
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
AlbumWallAutomation::AlbumWallAutomation()
{
    for (auto& lane : lanes)
        lane = std::make_unique<Lane>();

    riserVoice = std::make_unique<Riser>();
}

AlbumWallAutomation::~AlbumWallAutomation() = default;

float AlbumWallAutomation::faderFor (double gain) noexcept
{
    return (float) std::sqrt (juce::jlimit (0.0, 1.0, gain));
}

double AlbumWallAutomation::gainOfFader (float position) noexcept
{
    return (double) ChannelStrip::faderToGain (juce::jlimit (0.0f, 1.0f, position));
}

float AlbumWallAutomation::filterFor (double hz) noexcept
{
    if (hz <= filterLowHz)
        return 0.0f;

    return (float) juce::jlimit (0.0, 1.0, std::log (hz / filterLowHz) / std::log (filterHighHz / filterLowHz));
}

double AlbumWallAutomation::hzOfFilter (float position) noexcept
{
    return filterLowHz * std::pow (filterHighHz / filterLowHz, (double) juce::jlimit (0.0f, 1.0f, position));
}

double AlbumWallAutomation::getGain (int deck) const
{
    return lanes[(size_t) juce::jlimit (0, numDecks - 1, deck)]->shownGain.load();
}

double AlbumWallAutomation::getLevel (int deck) const
{
    return lanes[(size_t) juce::jlimit (0, numDecks - 1, deck)]->shownLevel.load();
}

double AlbumWallAutomation::getDynamicsGainDb() const
{
    return dynamics != nullptr ? dynamics->getGainDb() : 0.0;
}

int AlbumWallAutomation::getLatency() const
{
    return dynamics != nullptr ? dynamics->getLatency() : 0;
}

void AlbumWallAutomation::push (const Command& c)
{
    const auto scope = fifo.write (1);
    if (scope.blockSize1 > 0)
        commands[(size_t) scope.startIndex1] = c;
    else
        jassertfalse; // the audio thread is not running or is far behind
}

void AlbumWallAutomation::setGain (int deck, double value)
{
    push ({ Command::Type::gain, deck, value });
}

void AlbumWallAutomation::fade (int deck, bool in, double durationSec)
{
    push ({ Command::Type::fade, deck, in ? 1.0 : 0.0, std::max (0.01, durationSec) });
}

void AlbumWallAutomation::ramp (int deck, double to, double durationSec, double delaySec, autodj::GainCurve curve)
{
    push ({ Command::Type::ramp, deck, to, std::max (0.01, durationSec), std::max (0.0, delaySec), curve });
}

void AlbumWallAutomation::setLowCut (int deck, bool on, double delaySec)
{
    push ({ Command::Type::lowCut, deck, on ? 1.0 : 0.0, 0.0, std::max (0.0, delaySec) });
}

void AlbumWallAutomation::setLevel (int deck, double gain, double rampSec)
{
    push ({ Command::Type::level, deck, gain, std::max (0.0, rampSec) });
}

void AlbumWallAutomation::sweepHighPass (int deck, double hz, double durationSec, double delaySec)
{
    push ({ Command::Type::highPass, deck, hz, std::max (0.0, durationSec), std::max (0.0, delaySec) });
}

void AlbumWallAutomation::riser (double durationSec, double delaySec)
{
    push ({ Command::Type::riser, 0, 0.0, std::max (0.1, durationSec), std::max (0.0, delaySec) });
}

void AlbumWallAutomation::cancelRiser()
{
    push ({ Command::Type::cancelRiser });
}

void AlbumWallAutomation::cancel (int deck)
{
    push ({ Command::Type::cancel, deck });
}

//==============================================================================
void AlbumWallAutomation::prepare (double rate, int)
{
    sampleRate = rate;
    dynamics = std::make_unique<autodj::MasterDynamics> (rate);
}

void AlbumWallAutomation::handle (const Command& c) noexcept
{
    const auto at = clock + (juce::int64) std::llround (c.delaySec * sampleRate);
    const auto samples = std::max (1.0, c.durationSec * sampleRate);
    const auto d = (size_t) juce::jlimit (0, numDecks - 1, c.deck);
    auto& lane = *lanes[d];
    auto* strip = strips[d];

    switch (c.type)
    {
        case Command::Type::gain:
            lane.gainMoves.clear();
            lane.gainRunning = false;
            if (strip != nullptr)
                strip->volume = faderFor (c.value);
            break;

        case Command::Type::fade:
        {
            lane.gainMoves.clear();
            const auto from = lane.gainRunning ? gainCurveAt (lane.gainNow, progress (lane.gainNow, clock))
                                               : strip != nullptr ? gainOfFader (strip->volume.load()) : 1.0;
            lane.gainNow = { clock, samples, c.value, from, c.value > 0.5 ? Curve::powerIn : Curve::powerOut };
            lane.gainRunning = true;
            break;
        }

        case Command::Type::ramp:
            lane.gainMoves.add ({ at, samples, c.value, 0.0, c.curve == autodj::GainCurve::fadeOut ? Curve::fadeOut : Curve::linear });
            break;

        case Command::Type::lowCut:
            lane.lowCuts.add ({ at, c.value > 0.5 });
            break;

        case Command::Type::level:
            if (strip == nullptr)
                break;
            lane.level = dbToGain (strip->gainDb.load());
            lane.levelTarget = c.value;
            if (c.durationSec <= 0.0)
                lane.level = c.value;
            lane.levelStep = (lane.levelTarget - lane.level) / samples;
            lane.levelRunning = true;
            break;

        case Command::Type::highPass:
            lane.sweeps.add ({ at, c.durationSec > 0.0 ? samples : 0.0, c.value, 0.0, Curve::linear });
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

        case Command::Type::cancelRiser:
            if (riserVoice->active)
            {
                riserVoice->releasing = true;
                riserVoice->stopAt = clock + (juce::int64) (0.1 * sampleRate);
            }
            break;

        case Command::Type::cancel:
            // A bass cut in place comes back, so the deck is left as the DJ had it.
            if (lane.cut && strip != nullptr)
                strip->lowDb = lane.savedLow;
            lane.cut = false;
            lane.clear();
            break;
    }
}

void AlbumWallAutomation::apply (int numSamples) noexcept
{
    {
        const auto scope = fifo.read (fifo.getNumReady());
        for (int i = 0; i < scope.blockSize1; ++i) handle (commands[(size_t) (scope.startIndex1 + i)]);
        for (int i = 0; i < scope.blockSize2; ++i) handle (commands[(size_t) (scope.startIndex2 + i)]);
    }

    for (size_t d = 0; d < lanes.size(); ++d)
        if (strips[d] != nullptr)
            lanes[d]->apply (*strips[d], clock, numSamples);
}

void AlbumWallAutomation::processMaster (float* left, float* right, int numSamples) noexcept
{
    riserVoice->render (left, right, numSamples, clock, sampleRate);

    if (dynamics != nullptr)
        dynamics->process (left, right, numSamples, normalize.load() && driving.load());

    clock += numSamples;
}

} // namespace bati
