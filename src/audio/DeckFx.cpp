#include "audio/DeckFx.h"

namespace bati
{

namespace
{
    constexpr double maxDelaySeconds = 8.0;
    constexpr double maxSliceSeconds = 4.0;

    double pick (float amount, std::initializer_list<double> values) noexcept
    {
        const auto count = (int) values.size();
        const auto index = juce::jlimit (0, count - 1, juce::roundToInt (amount * (float) (count - 1)));
        return *(values.begin() + index);
    }

    juce::String fraction (double beats)
    {
        if (beats >= 1.0)
            return juce::String (juce::roundToInt (beats));
        if (std::abs (beats - 0.75) < 1e-9)
            return "3/4";
        return "1/" + juce::String (juce::roundToInt (1.0 / beats));
    }
}

double DeckFx::delayBeats (float a) noexcept  { return pick (a, { 0.125, 0.25, 0.5, 0.75, 1.0, 2.0 }); }
double DeckFx::masherBeats (float a) noexcept { return pick (a, { 0.125, 0.25, 0.5, 1.0 }); }
double DeckFx::gaterBeats (float a) noexcept  { return pick (a, { 0.0625, 0.125, 0.25, 0.5 }); }

juce::String DeckFx::getTypeName (int type)
{
    switch (type)
    {
        case delay:      return TRANS ("Delay");
        case echo:       return TRANS ("Echo");
        case reverb:     return TRANS ("Reverb");
        case beatmasher: return TRANS ("Beatmasher");
        case gater:      return TRANS ("Gater");
        default:         return {};
    }
}

juce::String DeckFx::describeAmount (int type, float amount)
{
    const auto percent = juce::String (juce::roundToInt (amount * 100.0f)) + "%";

    switch (type)
    {
        case delay:      return fraction (delayBeats (amount)) + " " + TRANS ("beat");
        case echo:       return TRANS ("Feedback") + " " + percent;
        case reverb:     return TRANS ("Size") + " " + percent;
        case beatmasher: return fraction (masherBeats (amount)) + " " + TRANS ("beat");
        case gater:      return fraction (gaterBeats (amount)) + " " + TRANS ("beat");
        default:         return {};
    }
}

void DeckFx::prepare (double newSampleRate, int maxBlockSize)
{
    sampleRate = newSampleRate;

    const auto delayLength = (size_t) (maxDelaySeconds * sampleRate) + 2;
    delayL.assign (delayLength, 0.0f);
    delayR.assign (delayLength, 0.0f);

    const auto sliceLength = (size_t) (maxSliceSeconds * sampleRate) + 1;
    sliceL.assign (sliceLength, 0.0f);
    sliceR.assign (sliceLength, 0.0f);

    reverbL.assign ((size_t) maxBlockSize, 0.0f);
    reverbR.assign ((size_t) maxBlockSize, 0.0f);
    reverbUnit.setSampleRate (sampleRate);

    delaySamples.reset (sampleRate, 0.25);
    wetGain.reset (sampleRate, 0.01);
    wetGain.setCurrentAndTargetValue (0.0f);
    currentType = -1;
    reset();
}

void DeckFx::reset() noexcept
{
    std::fill (delayL.begin(), delayL.end(), 0.0f);
    std::fill (delayR.begin(), delayR.end(), 0.0f);
    writeIndex = 0;
    echoToneL = echoToneR = 0.0f;
    reverbUnit.reset();
    slicePos = sliceFilled = 0;
    gate = 1.0f;
}

void DeckFx::process (float* left, float* right, int numSamples, double secondsPerBeat, double beatAtStart) noexcept
{
    if (delayL.empty())
        return;

    if (! (secondsPerBeat > 0.0) || ! std::isfinite (secondsPerBeat))
        secondsPerBeat = 0.5;

    const auto& p     = *source;
    const auto type   = juce::jlimit (0, numTypes - 1, p.type.load());
    const auto on     = p.on.load();
    const auto mix    = juce::jlimit (0.0f, 1.0f, p.dryWet.load());
    const auto amount = juce::jlimit (0.0f, 1.0f, p.amount.load());

    if (type != currentType)
    {
        reset();
        currentType = type;
        const auto beats = type == echo ? echoBeats : delayBeats (amount);
        delaySamples.setCurrentAndTargetValue ((float) (beats * secondsPerBeat * sampleRate));
        wetGain.setCurrentAndTargetValue (on ? mix : 0.0f);
    }

    if (on && ! wasOn)
        slicePos = sliceFilled = 0; // Beatmasher captures a fresh slice

    wasOn = on;

    // Effects with tails keep sounding after OFF; the rest return to dry.
    wetGain.setTargetValue (hasTail (type) || on ? mix : 0.0f);

    if (! on && ! hasTail (type) && ! wetGain.isSmoothing() && wetGain.getCurrentValue() == 0.0f)
        return;

    const auto samplesPerBeat = secondsPerBeat * sampleRate;

    switch (type)
    {
        case delay:
        case echo:
        {
            const auto beats = type == echo ? echoBeats : delayBeats (amount);
            const auto maxDelay = (float) delayL.size() - 2.0f;
            delaySamples.setTargetValue (juce::jlimit (1.0f, maxDelay, (float) (beats * samplesPerBeat)));

            const auto feedback = type == echo ? amount * 0.9f : 0.45f;
            const auto tone = (float) (1.0 - std::exp (-juce::MathConstants<double>::twoPi * 2500.0 / sampleRate));
            const auto size = (int) delayL.size();

            for (int i = 0; i < numSamples; ++i)
            {
                const auto d = delaySamples.getNextValue();
                auto readPos = (float) writeIndex - d;
                if (readPos < 0.0f)
                    readPos += (float) size;

                const auto i0 = (int) readPos;
                const auto i1 = (i0 + 1) % size;
                const auto frac = readPos - (float) i0;
                auto wetL = delayL[(size_t) i0] + frac * (delayL[(size_t) i1] - delayL[(size_t) i0]);
                auto wetR = delayR[(size_t) i0] + frac * (delayR[(size_t) i1] - delayR[(size_t) i0]);

                if (type == echo) // repeats get darker
                {
                    echoToneL += tone * (wetL - echoToneL);
                    echoToneR += tone * (wetR - echoToneR);
                    wetL = echoToneL;
                    wetR = echoToneR;
                }

                const auto inL = on ? left[i] : 0.0f;
                const auto inR = on ? right[i] : 0.0f;
                delayL[(size_t) writeIndex] = inL + wetL * feedback;
                delayR[(size_t) writeIndex] = inR + wetR * feedback;
                writeIndex = (writeIndex + 1) % size;

                const auto g = wetGain.getNextValue();
                left[i]  += wetL * g;
                right[i] += wetR * g;
            }
            break;
        }

        case reverb:
        {
            juce::Reverb::Parameters p;
            p.roomSize = 0.3f + 0.68f * amount;
            p.damping  = 0.45f;
            p.wetLevel = 1.0f;
            p.dryLevel = 0.0f;
            p.width    = 1.0f;
            reverbUnit.setParameters (p);

            const auto n = juce::jmin (numSamples, (int) reverbL.size());
            for (int i = 0; i < n; ++i)
            {
                reverbL[(size_t) i] = on ? left[i] : 0.0f;
                reverbR[(size_t) i] = on ? right[i] : 0.0f;
            }

            reverbUnit.processStereo (reverbL.data(), reverbR.data(), n);

            for (int i = 0; i < n; ++i)
            {
                const auto g = wetGain.getNextValue();
                left[i]  = left[i] * (1.0f - 0.5f * g) + reverbL[(size_t) i] * g;
                right[i] = right[i] * (1.0f - 0.5f * g) + reverbR[(size_t) i] * g;
            }
            break;
        }

        case beatmasher:
        {
            const auto sliceLength = juce::jlimit (64, (int) sliceL.size(), (int) (masherBeats (amount) * samplesPerBeat));
            constexpr int fade = 96;

            for (int i = 0; i < numSamples; ++i)
            {
                if (slicePos >= sliceLength)
                    slicePos = 0;

                float fxL, fxR;

                if (slicePos >= sliceFilled) // first pass: record while playing through
                {
                    sliceL[(size_t) slicePos] = fxL = left[i];
                    sliceR[(size_t) slicePos] = fxR = right[i];
                    sliceFilled = slicePos + 1;
                }
                else
                {
                    const auto env = juce::jmin (1.0f, (float) slicePos / fade, (float) (sliceLength - slicePos) / fade);
                    fxL = sliceL[(size_t) slicePos] * env;
                    fxR = sliceR[(size_t) slicePos] * env;
                }

                ++slicePos;

                const auto g = wetGain.getNextValue();
                left[i]  = left[i] * (1.0f - g) + fxL * g;
                right[i] = right[i] * (1.0f - g) + fxR * g;
            }
            break;
        }

        case gater:
        {
            const auto division = gaterBeats (amount);
            const auto smoothing = (float) (1.0 - std::exp (-1.0 / (0.002 * sampleRate)));

            for (int i = 0; i < numSamples; ++i)
            {
                const auto beat = beatAtStart + i / samplesPerBeat;
                const auto phase = beat / division - std::floor (beat / division);
                gate += smoothing * ((phase < 0.5 ? 1.0f : 0.0f) - gate);

                const auto g = wetGain.getNextValue();
                const auto level = 1.0f - g + g * gate;
                left[i]  *= level;
                right[i] *= level;
            }
            break;
        }

        default:
            break;
    }
}

} // namespace bati
