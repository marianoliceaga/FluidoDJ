#include "audio/Sampler.h"

#include "audio/ChannelStrip.h"

#include <cmath>

namespace bati
{

namespace
{
    constexpr double builtInRate = 44100.0;
    constexpr double twoPi = juce::MathConstants<double>::twoPi;

    /** Small deterministic noise source (the same sound on every run). */
    struct Noise
    {
        juce::uint32 state = 22222u;
        float next() { state = state * 1664525u + 1013904223u; return (float) ((state >> 8) & 0xffff) / 32768.0f - 1.0f; }
    };

    /** One-pole low-pass, for softening noise and saw waves. */
    struct OnePole
    {
        float a = 0.0f, z = 0.0f;
        void setCutoff (double hz) { a = (float) std::exp (-twoPi * hz / builtInRate); }
        float process (float x) { z = x + a * (z - x); return z; }
    };

    juce::AudioBuffer<float> makeBuffer (double seconds)
    {
        juce::AudioBuffer<float> b (2, (int) (seconds * builtInRate));
        b.clear();
        return b;
    }

    /** Short fades at both ends and a peak level of about -3 dB. */
    void finish (juce::AudioBuffer<float>& b)
    {
        const auto n = b.getNumSamples();
        const auto fade = juce::jmin (n / 4, 220);
        auto* l = b.getWritePointer (0);

        for (int i = 0; i < fade; ++i)
        {
            const auto g = (float) i / (float) fade;
            l[i] *= g;
            l[n - 1 - i] *= g;
        }

        const auto peak = b.getMagnitude (0, 0, n);
        if (peak > 0.0f)
            b.applyGain (0, 0, n, 0.7f / peak);

        b.copyFrom (1, 0, b, 0, 0, n);
    }

    float saw (double phase) { return (float) (2.0 * (phase - std::floor (phase + 0.5))); }

    juce::AudioBuffer<float> airHorn()
    {
        // Three blasts of a detuned saw chord, the last one long.
        auto b = makeBuffer (1.25);
        auto* out = b.getWritePointer (0);
        OnePole tone;
        tone.setCutoff (2400.0);
        const double freqs[] { 415.0, 418.0, 523.0, 622.0 };
        double phases[4] {};
        const double blasts[][2] { { 0.0, 0.16 }, { 0.22, 0.38 }, { 0.44, 1.25 } };

        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            const auto t = i / builtInRate;
            float env = 0.0f;
            for (const auto& blast : blasts)
                if (t >= blast[0] && t < blast[1])
                    env = (float) juce::jmin (1.0, (t - blast[0]) * 80.0, (blast[1] - t) * 30.0);

            float x = 0.0f;
            for (int k = 0; k < 4; ++k)
            {
                phases[k] += freqs[k] / builtInRate;
                x += saw (phases[k]);
            }

            out[i] = std::tanh (tone.process (x * 0.6f) * 2.5f) * env;
        }

        return b;
    }

    juce::AudioBuffer<float> siren()
    {
        auto b = makeBuffer (2.0);
        auto* out = b.getWritePointer (0);
        double phase = 0.0;

        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            const auto t = i / builtInRate;
            const auto freq = 900.0 + 350.0 * std::sin (twoPi * 2.0 * t);
            phase += freq / builtInRate;
            const auto tri = 4.0 * std::abs (phase - std::floor (phase + 0.5)) - 1.0;
            out[i] = (float) (tri * juce::jmin (1.0, (2.0 - t) * 4.0));
        }

        return b;
    }

    juce::AudioBuffer<float> laser()
    {
        // Three falling zaps.
        auto b = makeBuffer (0.75);
        auto* out = b.getWritePointer (0);
        double phase = 0.0;

        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            const auto t = std::fmod (i / builtInRate, 0.25);
            const auto freq = 3200.0 * std::pow (0.04, t / 0.25);
            phase += freq / builtInRate;
            out[i] = (float) (std::sin (twoPi * phase) * (1.0 - t / 0.25));
        }

        return b;
    }

    juce::AudioBuffer<float> riser()
    {
        // Noise and a tone sweeping up over two seconds.
        auto b = makeBuffer (2.0);
        auto* out = b.getWritePointer (0);
        Noise noise;
        OnePole lp;
        double phase = 0.0;

        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            const auto t = i / builtInRate;
            const auto amount = t / 2.0;
            lp.setCutoff (300.0 + 8000.0 * amount * amount);
            phase += (150.0 * std::pow (12.0, amount)) / builtInRate;
            const auto x = lp.process (noise.next()) * 0.8f + (float) std::sin (twoPi * phase) * 0.3f;
            out[i] = x * (float) (amount * amount);
        }

        return b;
    }

    juce::AudioBuffer<float> impact()
    {
        // A deep falling boom with a noise hit on top.
        auto b = makeBuffer (1.6);
        auto* out = b.getWritePointer (0);
        Noise noise;
        OnePole lp;
        lp.setCutoff (1500.0);
        double phase = 0.0;

        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            const auto t = i / builtInRate;
            phase += (38.0 + 50.0 * std::exp (-t * 6.0)) / builtInRate;
            const auto boom = std::sin (twoPi * phase) * std::exp (-t * 2.2);
            const auto hit = lp.process (noise.next()) * std::exp (-t * 14.0);
            out[i] = (float) std::tanh ((boom + hit * 0.8) * 1.5);
        }

        return b;
    }

    juce::AudioBuffer<float> clap()
    {
        auto b = makeBuffer (0.45);
        auto* out = b.getWritePointer (0);
        Noise noise;
        OnePole lp, hp;
        lp.setCutoff (5000.0);
        hp.setCutoff (800.0);

        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            const auto t = i / builtInRate;
            // Three quick bursts, then the tail.
            double env = std::exp (-(t - 0.03) * 18.0) * (t >= 0.03 ? 1.0 : 0.0);
            for (const auto start : { 0.0, 0.011, 0.022 })
                if (t >= start && t < start + 0.01)
                    env = juce::jmax (env, 1.0 - (t - start) / 0.01);

            const auto x = lp.process (noise.next());
            const auto filtered = x - hp.process (x);
            out[i] = (float) (filtered * env);
        }

        return b;
    }

    juce::AudioBuffer<float> kick()
    {
        auto b = makeBuffer (0.5);
        auto* out = b.getWritePointer (0);
        double phase = 0.0;

        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            const auto t = i / builtInRate;
            phase += (48.0 + 110.0 * std::exp (-t * 30.0)) / builtInRate;
            out[i] = (float) std::tanh (std::sin (twoPi * phase) * std::exp (-t * 7.0) * 1.8);
        }

        return b;
    }

    juce::AudioBuffer<float> snareRoll()
    {
        // Snare hits getting closer together: 8ths, 16ths, then 32nds at 128 BPM.
        auto b = makeBuffer (1.875 + 0.2);
        auto* out = b.getWritePointer (0);
        Noise noise;
        OnePole lp;
        lp.setCutoff (6000.0);
        const auto beat = 60.0 / 128.0;
        juce::Array<double> hits;

        for (double t = 0.0; t < beat * 2.0 - 1e-6; t += beat / 2.0) hits.add (t);
        for (double t = beat * 2.0; t < beat * 3.0 - 1e-6; t += beat / 4.0) hits.add (t);
        for (double t = beat * 3.0; t < beat * 4.0 - 1e-6; t += beat / 8.0) hits.add (t);

        double tonePhase = 0.0;
        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            const auto t = i / builtInRate;
            double env = 0.0, last = -1.0;
            for (const auto h : hits)
                if (h <= t)
                    last = h;
            if (last >= 0.0)
                env = std::exp (-(t - last) * 28.0) * (0.45 + 0.55 * t / (beat * 4.0));

            tonePhase += 190.0 / builtInRate;
            const auto x = lp.process (noise.next()) * 0.8 + std::sin (twoPi * tonePhase) * 0.3;
            out[i] = (float) (x * env);
        }

        return b;
    }
}

//==============================================================================
Sampler::Sampler()
{
    for (int i = 0; i < numSlots; ++i)
        sounds[(size_t) i] = makeBuiltIn (i);
}

void Sampler::prepare (double sampleRate)
{
    outputRate = sampleRate > 0.0 ? sampleRate : 44100.0;
}

void Sampler::setSound (int slot, Sound::Ptr sound)
{
    if (! juce::isPositiveAndBelow (slot, numSlots))
        return;

    Sound::Ptr old;
    {
        const juce::SpinLock::ScopedLockType sl (soundLock);
        old = std::move (sounds[(size_t) slot]);
        sounds[(size_t) slot] = std::move (sound);
        voices[(size_t) slot].stopRequested = true;
    }
    // `old` is released here, on the message thread.
}

Sampler::Sound::Ptr Sampler::getSound (int slot) const
{
    if (! juce::isPositiveAndBelow (slot, numSlots))
        return nullptr;

    const juce::SpinLock::ScopedLockType sl (soundLock);
    return sounds[(size_t) slot];
}

void Sampler::trigger (int slot)
{
    if (juce::isPositiveAndBelow (slot, numSlots))
    {
        voices[(size_t) slot].stopRequested = false;
        ++voices[(size_t) slot].requests;
    }
}

void Sampler::stop (int slot)
{
    if (juce::isPositiveAndBelow (slot, numSlots))
        voices[(size_t) slot].stopRequested = true;
}

bool Sampler::isPlaying (int slot) const
{
    return juce::isPositiveAndBelow (slot, numSlots) && voices[(size_t) slot].playing.load();
}

void Sampler::render (float* left, float* right, int numSamples) noexcept
{
    const juce::SpinLock::ScopedTryLockType sl (soundLock);
    if (! sl.isLocked())
        return;

    const auto gain = ChannelStrip::faderToGain (volume.load());

    for (int s = 0; s < numSlots; ++s)
    {
        auto& v = voices[(size_t) s];
        const auto requests = v.requests.load();

        if (v.stopRequested.exchange (false))
        {
            v.playing = false;
            v.seen = requests;
        }

        if (requests != v.seen)
        {
            v.seen = requests;
            v.position = 0.0;
            v.playing = true;
        }

        const auto* sound = sounds[(size_t) s].get();
        if (! v.playing.load() || sound == nullptr)
        {
            v.playing = false;
            continue;
        }

        const auto length = sound->audio.getNumSamples();
        const auto* inL = sound->audio.getReadPointer (0);
        const auto* inR = sound->audio.getReadPointer (sound->audio.getNumChannels() > 1 ? 1 : 0);
        const auto step = sound->sampleRate / outputRate;

        for (int i = 0; i < numSamples; ++i)
        {
            const auto index = (int) v.position;
            if (index + 1 >= length)
            {
                v.playing = false;
                break;
            }

            const auto frac = (float) (v.position - index);
            left[i]  += (inL[index] + (inL[index + 1] - inL[index]) * frac) * gain;
            right[i] += (inR[index] + (inR[index + 1] - inR[index]) * frac) * gain;
            v.position += step;
        }
    }
}

//==============================================================================
juce::String Sampler::getBuiltInName (int slot)
{
    static const char* names[numSlots] { "Air horn", "Siren", "Laser", "Riser", "Impact", "Clap", "Kick", "Snare roll" };
    return juce::isPositiveAndBelow (slot, numSlots) ? juce::String (names[slot]) : juce::String();
}

Sampler::Sound::Ptr Sampler::makeBuiltIn (int slot)
{
    if (! juce::isPositiveAndBelow (slot, numSlots))
        return nullptr;

    Sound::Ptr sound (new Sound());
    sound->sampleRate = builtInRate;
    sound->name = getBuiltInName (slot);

    switch (slot)
    {
        case 0:  sound->audio = airHorn(); break;
        case 1:  sound->audio = siren(); break;
        case 2:  sound->audio = laser(); break;
        case 3:  sound->audio = riser(); break;
        case 4:  sound->audio = impact(); break;
        case 5:  sound->audio = clap(); break;
        case 6:  sound->audio = kick(); break;
        default: sound->audio = snareRoll(); break;
    }

    finish (sound->audio);
    return sound;
}

Sampler::Sound::Ptr Sampler::load (juce::AudioFormatManager& formats, const juce::File& file)
{
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    if (reader == nullptr || reader->sampleRate <= 0.0 || reader->lengthInSamples <= 0)
        return nullptr;

    const auto length = (int) juce::jmin (reader->lengthInSamples, (juce::int64) (maxSeconds * reader->sampleRate));

    Sound::Ptr sound (new Sound());
    sound->sampleRate = reader->sampleRate;
    sound->name = file.getFileNameWithoutExtension();
    sound->file = file;
    sound->audio.setSize (2, length);

    if (! reader->read (&sound->audio, 0, length, 0, true, reader->numChannels > 1))
        return nullptr;

    if (reader->numChannels < 2)
        sound->audio.copyFrom (1, 0, sound->audio, 0, 0, length);

    return sound;
}

} // namespace bati
