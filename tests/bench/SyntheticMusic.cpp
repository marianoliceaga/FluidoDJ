#include "SyntheticMusic.h"

#include <array>
#include <cmath>

namespace bati::bench
{

namespace
{
    constexpr double twoPi = juce::MathConstants<double>::twoPi;

    struct Range { double lo, hi; };

    Range tempoRange (Style s)
    {
        switch (s)
        {
            case Style::house:       return { 120, 126 };
            case Style::techno:      return { 128, 134 };
            case Style::trance:      return { 136, 140 };
            case Style::drumAndBass: return { 170, 176 };
            case Style::hipHop:      return { 86, 96 };
            case Style::reggaeton:   return { 90, 98 };
            case Style::dubstep:     return { 140, 142 };
            case Style::disco:       return { 112, 120 };
            case Style::ambient:     return { 70, 100 };
        }
        return { 120, 126 };
    }

    constexpr std::array<int, 7> majorScale { 0, 2, 4, 5, 7, 9, 11 };
    constexpr std::array<int, 7> minorScale { 0, 2, 3, 5, 7, 8, 10 };

    // Chords as scale degrees (0 = tonic), one per bar.
    constexpr int majorProgressions[4][4] { { 0, 4, 5, 3 }, { 0, 3, 4, 3 }, { 5, 3, 0, 4 }, { 0, 5, 3, 4 } };
    constexpr int minorProgressions[4][4] { { 0, 5, 2, 6 }, { 0, 3, 4, 0 }, { 0, 6, 5, 6 }, { 0, 3, 6, 2 } };

    double hz (double midi, double tuning) { return 440.0 * std::pow (2.0, (midi - 69.0) / 12.0) * tuning; }

    struct Mix
    {
        std::vector<float> audio;
        double rate;

        void add (double startSeconds, const std::vector<float>& sound, float gain)
        {
            const auto start = (juce::int64) std::llround (startSeconds * rate);
            for (size_t i = 0; i < sound.size(); ++i)
                if (const auto j = start + (juce::int64) i; j >= 0 && j < (juce::int64) audio.size())
                    audio[(size_t) j] += gain * sound[i];
        }

        /** A note with `harmonics` partials (amplitude 1/k), an attack, a decay and a
            release, `detuneCents` apart for a second voice (0 = one voice). */
        void note (double start, double length, double frequency, float gain, int harmonics,
                   double attack, double decay, double detuneCents = 0.0)
        {
            const auto n = (int) ((length + 0.3) * rate);
            const auto first = (juce::int64) std::llround (start * rate);
            const auto voices = detuneCents != 0.0 ? 2 : 1;

            for (int v = 0; v < voices; ++v)
            {
                const auto f = frequency * (v == 0 ? 1.0 : std::pow (2.0, detuneCents / 1200.0));
                for (int k = 1; k <= harmonics; ++k)
                {
                    if (f * k > rate * 0.45)
                        break;
                    const auto w = twoPi * f * k / rate;
                    const auto amp = gain / (float) k / (float) voices;
                    for (int i = 0; i < n; ++i)
                    {
                        const auto j = first + i;
                        if (j < 0 || j >= (juce::int64) audio.size())
                            continue;
                        const auto t = i / rate;
                        auto env = attack > 0.0 ? juce::jmin (1.0, t / attack) : 1.0;
                        if (decay > 0.0) env *= std::exp (-t / decay);
                        if (t > length) env *= std::exp (-(t - length) / 0.08);
                        audio[(size_t) j] += (float) (amp * env * std::sin (w * i));
                    }
                }
            }
        }
    };

    struct Drums
    {
        std::vector<float> kick, snare, clap, closedHat, openHat;

        Drums (double rate, juce::Random& random)
        {
            const auto make = [rate] (double seconds) { return std::vector<float> ((size_t) (seconds * rate), 0.0f); };

            kick = make (0.35);
            double phase = 0.0;
            for (size_t i = 0; i < kick.size(); ++i)
            {
                const auto t = i / rate;
                phase += twoPi * (45.0 + 75.0 * std::exp (-t / 0.03)) / rate;
                kick[i] = (float) (std::exp (-t / 0.25) * std::sin (phase) + (t < 0.002 ? 0.3 * random.nextFloat() : 0.0));
            }

            snare = make (0.25);
            for (size_t i = 0; i < snare.size(); ++i)
            {
                const auto t = i / rate;
                snare[i] = (float) (0.6 * (random.nextFloat() * 2 - 1) * std::exp (-t / 0.08)
                                    + 0.4 * std::sin (twoPi * 180.0 * t) * std::exp (-t / 0.05));
            }

            clap = make (0.35);
            for (size_t i = 0; i < clap.size(); ++i)
            {
                const auto t = i / rate;
                const auto burst = t < 0.03 ? (std::fmod (t, 0.01) < 0.004 ? 1.0 : 0.3) : std::exp (-(t - 0.03) / 0.1);
                clap[i] = (float) (0.7 * burst * (random.nextFloat() * 2 - 1));
            }

            const auto hat = [&] (double seconds, double decay)
            {
                auto h = make (seconds);
                float previous = 0.0f;
                for (size_t i = 0; i < h.size(); ++i)
                {
                    const auto x = random.nextFloat() * 2 - 1;
                    h[i] = (float) ((x - previous) * 0.5 * std::exp (-(i / rate) / decay));
                    previous = x;
                }
                return h;
            };
            closedHat = hat (0.08, 0.02);
            openHat = hat (0.3, 0.12);
        }
    };

    /** Drum hits of one bar in 16th steps (0..15). */
    struct Pattern { std::vector<int> kick, snare, clap, closedHat, openHat; double swing = 0.5; };

    Pattern patternFor (Style s)
    {
        const std::vector<int> fourOnFloor { 0, 4, 8, 12 }, offbeats { 2, 6, 10, 14 }, eighths { 0, 2, 4, 6, 8, 10, 12, 14 };
        std::vector<int> sixteenths;
        for (int i = 0; i < 16; ++i) sixteenths.push_back (i);

        switch (s)
        {
            case Style::house:       return { fourOnFloor, {}, { 4, 12 }, sixteenths, offbeats };
            case Style::techno:      return { fourOnFloor, {}, { 12 }, sixteenths, offbeats };
            case Style::trance:      return { fourOnFloor, {}, { 4, 12 }, eighths, offbeats };
            case Style::drumAndBass: return { { 0, 10 }, { 4, 12 }, {}, eighths, {} };
            case Style::hipHop:      return { { 0, 7, 10 }, { 4, 12 }, {}, eighths, {}, 0.58 };
            case Style::reggaeton:   return { fourOnFloor, { 3, 6, 11, 14 }, {}, eighths, {} };
            case Style::dubstep:     return { { 0, 10 }, { 8 }, {}, eighths, {} };
            case Style::disco:       return { fourOnFloor, { 4, 12 }, {}, sixteenths, offbeats };
            case Style::ambient:     return {};
        }
        return {};
    }

    /** Bass notes of one bar: (16th step, length in 16ths, octave up). */
    struct BassNote { int step, length; bool up; };

    std::vector<BassNote> bassFor (Style s)
    {
        switch (s)
        {
            case Style::house:       return { { 2, 2, false }, { 6, 2, false }, { 10, 2, false }, { 14, 2, false } };
            case Style::techno:      return { { 1, 1, false }, { 2, 1, false }, { 3, 1, false }, { 5, 1, false }, { 6, 1, false }, { 7, 1, false },
                                              { 9, 1, false }, { 10, 1, false }, { 11, 1, false }, { 13, 1, false }, { 14, 1, false }, { 15, 1, false } };
            case Style::trance:      return { { 1, 1, false }, { 2, 1, true }, { 3, 1, false }, { 5, 1, false }, { 6, 1, true }, { 7, 1, false },
                                              { 9, 1, false }, { 10, 1, true }, { 11, 1, false }, { 13, 1, false }, { 14, 1, true }, { 15, 1, false } };
            case Style::drumAndBass: return { { 0, 6, false }, { 10, 6, false } };
            case Style::hipHop:      return { { 0, 4, false }, { 7, 3, false }, { 10, 6, false } };
            case Style::reggaeton:   return { { 0, 3, false }, { 3, 3, false }, { 8, 3, false }, { 11, 3, false } };
            case Style::dubstep:     return { { 0, 8, false }, { 10, 6, false } };
            case Style::disco:       return { { 0, 2, false }, { 2, 2, true }, { 4, 2, false }, { 6, 2, true }, { 8, 2, false }, { 10, 2, true }, { 12, 2, false }, { 14, 2, true } };
            case Style::ambient:     return { { 0, 16, false } };
        }
        return {};
    }
}

juce::String styleName (Style s)
{
    switch (s)
    {
        case Style::house:       return "house";
        case Style::techno:      return "techno";
        case Style::trance:      return "trance";
        case Style::drumAndBass: return "dnb";
        case Style::hipHop:      return "hiphop";
        case Style::reggaeton:   return "reggaeton";
        case Style::dubstep:     return "dubstep";
        case Style::disco:       return "disco";
        case Style::ambient:     return "ambient";
    }
    return {};
}

std::vector<float> render (const TrackSpec& spec, double rate)
{
    juce::Random random (spec.seed);
    const auto beat = 60.0 / spec.bpm, step = beat / 4.0, bar = beat * 4.0;
    const auto tuning = std::pow (2.0, spec.tuningCents / 1200.0);
    const auto ambient = spec.style == Style::ambient;
    const auto bars = ambient ? 24 : 40;

    // Steady times to the track's own, when its tempo varies.
    const auto at = [&] (double t) { return spec.timeOfBeat ? spec.timeOfBeat (t / beat) : t; };

    Mix mix { std::vector<float> ((size_t) ((at (bars * bar) + 1.0) * rate), 0.0f), rate };
    const Drums drums (rate, random);
    const auto pattern = patternFor (spec.style);
    const auto bass = bassFor (spec.style);
    const auto& scale = spec.major ? majorScale : minorScale;
    const auto* progression = spec.major ? majorProgressions[spec.progression % 4] : minorProgressions[spec.progression % 4];

    // Swing delays every second 8th note.
    const auto stepTime = [&] (int barIndex, int s)
    {
        auto t = barIndex * bar + s * step;
        if (pattern.swing != 0.5 && s % 4 == 2)
            t += (pattern.swing - 0.5) * 2.0 * step;
        return at (t);
    };

    for (int b = 0; b < bars; ++b)
    {
        // Sections: 8 bars of drums (bass from bar 4), 16 full, 8 breakdown, 8 full.
        const auto hasDrums = ! ambient && (b < 24 || b >= 32);
        const auto hasBass = ! ambient && b >= 4 && (b < 24 || b >= 32);
        const auto hasHarmony = ambient || b >= 8;
        const auto hasLead = ambient || (b >= 8 && b % 8 >= 4) || (b >= 24 && b < 32);

        const auto degree = progression[b % 4];
        // Harmonic minor: the V chord of i-iv-V-i is major (raised 7th).
        auto chordNote = [&] (int third)
        {
            const auto d = degree + 2 * third;
            auto pc = scale[(size_t) (d % 7)] + 12 * (d / 7);
            if (! spec.major && spec.progression % 4 == 1 && degree == 4 && third == 1)
                pc += 1;
            return pc;
        };

        if (hasDrums)
        {
            // (Steady tracks draw no random numbers for this, so they stay as they were.)
            const auto late = [&] { return spec.jitterSeconds > 0.0 ? spec.jitterSeconds * (random.nextDouble() * 2.0 - 1.0) : 0.0; };
            const auto hit = [&] (const std::vector<int>& steps, const std::vector<float>& sound, float gain)
            {
                for (auto s : steps)
                    mix.add (juce::jmax (0.0, stepTime (b, s) + late()), sound, gain * (0.85f + 0.15f * random.nextFloat()));
            };
            hit (pattern.kick, drums.kick, 0.9f);
            hit (pattern.snare, drums.snare, 0.5f);
            hit (pattern.clap, drums.clap, 0.45f);
            hit (pattern.closedHat, drums.closedHat, 0.25f);
            hit (pattern.openHat, drums.openHat, 0.2f);
        }

        if (hasBass)
            for (const auto& n : bass)
                mix.note (stepTime (b, n.step), n.length * step * 0.9, hz (36 + spec.tonic + chordNote (0) + (n.up ? 12 : 0), tuning),
                          0.35f, 5, 0.005, 0.25);

        if (hasHarmony)
        {
            // Pad: the triad around middle C and the root an octave lower.
            for (int third = 0; third < 3; ++third)
                mix.note (at (b * bar), bar, hz (60 + spec.tonic + chordNote (third), tuning), 0.09f, 6, 0.15, 0.0, 6.0);
            mix.note (at (b * bar), bar, hz (48 + spec.tonic + chordNote (0), tuning), 0.07f, 6, 0.15, 0.0);
        }

        if (hasLead)
        {
            // Arpeggio over the chord in 16ths (8ths at hip-hop tempos), up and down.
            const auto stride = spec.bpm < 100.0 && ! ambient ? 2 : 1;
            constexpr int shape[8] { 0, 1, 2, 3, 2, 1, 0, 1 };
            for (int s = 0; s < 16; s += stride)
            {
                const auto t = shape[(s / stride) % 8];
                const auto pc = t == 3 ? chordNote (0) + 12 : chordNote (t);
                mix.note (stepTime (b, s), step * stride * 0.8, hz (72 + spec.tonic + pc, tuning), 0.06f, 4, 0.003, 0.12);
            }
        }
    }

    // Background noise at about -46 dB, then normalise.
    for (auto& x : mix.audio)
        x += 0.005f * (random.nextFloat() * 2 - 1);

    float peak = 0.0f;
    for (auto x : mix.audio) peak = juce::jmax (peak, std::abs (x));
    if (peak > 0.0f)
        for (auto& x : mix.audio) x *= 0.89f / peak;

    return mix.audio;
}

std::vector<TrackSpec> makeCorpus (int count)
{
    std::vector<TrackSpec> corpus;
    juce::Random random (2026);

    for (int i = 0; i < count; ++i)
    {
        TrackSpec spec;
        spec.style = (Style) (i % 9);
        const auto key = (i * 7) % 24;
        spec.tonic = key % 12;
        spec.major = key >= 12;
        spec.progression = (i / 9) % 4;
        const auto range = tempoRange (spec.style);
        spec.bpm = range.lo + random.nextDouble() * (range.hi - range.lo);
        spec.bpm = i % 3 == 0 ? std::round (spec.bpm * 100.0) / 100.0 : std::round (spec.bpm);
        spec.tuningCents = i % 4 == 1 ? (random.nextDouble() * 24.0 - 12.0) : 0.0;
        spec.seed = i + 1;
        corpus.push_back (spec);
    }

    return corpus;
}

double keyScore (int trueTonic, bool trueMajor, int tonic, bool major)
{
    const auto diff = ((tonic - trueTonic) % 12 + 12) % 12;

    if (major == trueMajor)
    {
        if (diff == 0) return 1.0;
        if (diff == 7 || diff == 5) return 0.5;
        return 0.0;
    }

    if (diff == 0) return 0.2;                       // parallel
    if (trueMajor && diff == 9) return 0.3;          // relative minor (A minor for C)
    if (! trueMajor && diff == 3) return 0.3;        // relative major (C for A minor)
    return 0.0;
}

} // namespace bati::bench
