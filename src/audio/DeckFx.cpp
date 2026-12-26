#include "audio/DeckFx.h"

namespace bati
{

namespace
{
    constexpr double maxDelaySeconds = 8.0;
    constexpr double maxSliceSeconds = 4.0;
    constexpr double historySeconds = 8.0;
    constexpr double maxWashTailSeconds = 8.0;
    constexpr int edgeFade = 96; // samples, at the ends of a repeated slice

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

    juce::String beatCount (double beats)
    {
        return fraction (beats) + " " + (beats > 1.0 ? TRANS ("beats") : TRANS ("beat"));
    }
}

double DeckFx::delayBeats (float a) noexcept  { return pick (a, { 0.125, 0.25, 0.5, 0.75, 1.0, 2.0 }); }
double DeckFx::masherBeats (float a) noexcept { return pick (a, { 0.125, 0.25, 0.5, 1.0 }); }
double DeckFx::gaterBeats (float a) noexcept  { return pick (a, { 0.0625, 0.125, 0.25, 0.5 }); }

double DeckFx::echoOutBeats (float a) noexcept { return pick (a, { 0.25, 0.5, 1.0, 2.0 }); }
double DeckFx::washOutBeats (float a) noexcept { return pick (a, { 4.0, 8.0, 16.0, 32.0 }); }
double DeckFx::brakeBeats (float a) noexcept   { return pick (a, { 0.5, 1.0, 2.0, 4.0 }); }
double DeckFx::rollUpBeats (float a) noexcept  { return pick (a, { 2.0, 4.0, 8.0, 16.0 }); }
double DeckFx::riserBeats (float a) noexcept   { return pick (a, { 4.0, 8.0, 16.0, 32.0 }); }

juce::String DeckFx::getTypeName (int type)
{
    switch (type)
    {
        case delay:      return TRANS ("Delay");
        case echo:       return TRANS ("Echo");
        case reverb:     return TRANS ("Reverb");
        case beatmasher: return TRANS ("Beatmasher");
        case gater:      return TRANS ("Gater");
        case echoOut:    return TRANS ("Echo Out");
        case washOut:    return TRANS ("Wash Out");
        case brake:      return TRANS ("Brake");
        case rollUp:     return TRANS ("Roll Up");
        case riser:      return "Riser"; // same in Spanish; the translation "Subida" is the sampler sound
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
        case echoOut:    return beatCount (echoOutBeats (amount));
        case washOut:    return beatCount (washOutBeats (amount));
        case brake:      return beatCount (brakeBeats (amount));
        case rollUp:     return beatCount (rollUpBeats (amount));
        case riser:      return beatCount (riserBeats (amount));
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

    const auto historyLength = (size_t) (historySeconds * sampleRate) + 4;
    historyL.assign (historyLength, 0.0f);
    historyR.assign (historyLength, 0.0f);
    historyWrite = 0;
    engaged.reset (sampleRate, 0.01);
    engaged.setCurrentAndTargetValue (0.0f);
    mixGain.reset (sampleRate, 0.02);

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
    stage = Stage::idle;
    finished = false;
    engaged.setCurrentAndTargetValue (0.0f);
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

    if (isTransition (type))
    {
        processTransition (type, left, right, numSamples, secondsPerBeat * sampleRate, beatAtStart, on, mix, amount);
        wasOn = on;
        return;
    }

    recordHistory (left, right, numSamples);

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

//== Transition effects ==========================================================
void DeckFx::recordHistory (const float* left, const float* right, int numSamples) noexcept
{
    const auto size = (int) historyL.size();

    for (int i = 0; i < numSamples; ++i)
    {
        historyL[(size_t) historyWrite] = left[i];
        historyR[(size_t) historyWrite] = right[i];
        historyWrite = (historyWrite + 1) % size;
    }
}

/** The input `samplesBack` before the next one to be written (1 = the latest). */
float DeckFx::readHistory (const std::vector<float>& buffer, double samplesBack) const noexcept
{
    const auto size = (int) buffer.size();
    const auto back = juce::jlimit (1.0, (double) size - 2.0, samplesBack);
    const auto whole = (int) back;
    const auto frac = (float) (back - whole);
    const auto newer = (historyWrite - whole + size) % size;
    const auto older = (newer - 1 + size) % size;
    return buffer[(size_t) newer] + frac * (buffer[(size_t) older] - buffer[(size_t) newer]);
}

void DeckFx::beginTransition (int type, float amount, double samplesPerBeat, double beatsLate) noexcept
{
    stage = Stage::running;
    elapsedSamples = 0;
    elapsedBeats = beatsLate;
    toneL = toneR = 0.0f;
    svfL = svfR = {};

    // The settings are read once: turning the knob halfway does not move the end.
    switch (type)
    {
        case echoOut:
            lengthBeats = echoOutLength;
            sliceSamples = juce::jlimit (edgeFade * 2, (int) historyL.size() - 2,
                                         juce::roundToInt (echoOutBeats (amount) * samplesPerBeat));
            break;

        case washOut:
            lengthBeats = washOutBeats (amount);
            washPeak = 0.0f;
            reverbUnit.reset();
            break;

        case brake:
            // The lag behind the input grows to half the length: keep it inside the history.
            lengthBeats = juce::jmin (brakeBeats (amount), 2.0 * (historySeconds - 0.1) * sampleRate / samplesPerBeat);
            brakeLag = 0.0;
            break;

        case rollUp:
        {
            lengthBeats = rollUpBeats (amount);
            rollStep = 0;
            // Started a little late: the beat's first moments are in the history.
            slicePos = juce::jlimit (0, (int) sliceL.size() - 1, (int) (beatsLate * samplesPerBeat));
            for (int i = 0; i < slicePos; ++i)
            {
                sliceL[(size_t) i] = readHistory (historyL, slicePos - i);
                sliceR[(size_t) i] = readHistory (historyR, slicePos - i);
            }
            sliceFilled = slicePos;
            break;
        }

        case riser:
            lengthBeats = riserBeats (amount);
            break;

        default:
            break;
    }
}

void DeckFx::processTransition (int type, float* left, float* right, int numSamples,
                                double samplesPerBeat, double beatAtStart, bool on, float mix, float amount) noexcept
{
    const auto onTheBeat = type == rollUp || type == riser;

    if (on && ! wasOn)
    {
        finished = false;
        stage = Stage::waiting;
        waitedBeats = 0.0;
        lastBeat = beatAtStart;
        mixGain.setCurrentAndTargetValue (mix);

        const auto late = beatAtStart - std::floor (beatAtStart);
        if (! onTheBeat)
            beginTransition (type, amount, samplesPerBeat, 0.0);
        else if (late < lateStart)
            beginTransition (type, amount, samplesPerBeat, late);
    }

    if (! on)
        finished = false;

    mixGain.setTargetValue (mix);
    engaged.setTargetValue (on && stage != Stage::waiting ? 1.0f : 0.0f);

    if (! on && ! engaged.isSmoothing() && engaged.getCurrentValue() <= 0.0f)
    {
        stage = Stage::idle;
        recordHistory (left, right, numSamples);
        return;
    }

    if (type == washOut)
    {
        juce::Reverb::Parameters p;
        p.roomSize = 0.92f;
        p.damping  = 0.35f;
        p.wetLevel = 0.4f; // so long a room builds up: this keeps it near the track's own level
        p.dryLevel = 0.0f;
        p.width    = 1.0f;
        reverbUnit.setParameters (p);
    }

    const auto beatsPerSample = 1.0 / samplesPerBeat;
    const auto size = (int) historyL.size();
    float svfG = 0.0f;

    // Two-pole state variable filter (zero-delay feedback): band and high outputs.
    const auto setCutoff = [&] (double hz)
    {
        svfG = (float) std::tan (juce::MathConstants<double>::pi * juce::jmin (hz, sampleRate * 0.45) / sampleRate);
    };
    const auto filter = [&svfG] (Svf& f, float in, float damping, bool high)
    {
        const auto hp = (in - (damping + svfG) * f.s1 - f.s2) / (1.0f + svfG * (damping + svfG));
        const auto bp = svfG * hp + f.s1;
        f.s1 = svfG * hp + bp;
        const auto lp = svfG * bp + f.s2;
        f.s2 = svfG * bp + lp;
        return high ? hp : bp * damping;
    };

    for (int i = 0; i < numSamples; ++i)
    {
        const auto inL = left[i], inR = right[i];

        if (stage == Stage::waiting)
        {
            const auto beat = beatAtStart + i * beatsPerSample;
            waitedBeats += beatsPerSample;

            // The next beat; or a beat's time later when the clock stands still (nothing plays).
            if (std::floor (beat) > std::floor (lastBeat) || waitedBeats >= 1.0)
            {
                beginTransition (type, amount, samplesPerBeat, 0.0);
                engaged.setTargetValue (on ? 1.0f : 0.0f);
            }
            lastBeat = beat;
        }

        // Echo Out repeats the history from the moment it starts: nothing is added to it.
        if (type != echoOut || stage != Stage::running)
        {
            historyL[(size_t) historyWrite] = inL;
            historyR[(size_t) historyWrite] = inR;
            historyWrite = (historyWrite + 1) % size;
        }

        const auto wet = mixGain.getNextValue();
        auto fxL = type == riser ? inL : 0.0f;
        auto fxR = type == riser ? inR : 0.0f;

        if (stage == Stage::running)
        {
            const auto progress = juce::jlimit (0.0, 1.0, elapsedBeats / lengthBeats);

            switch (type)
            {
                case echoOut:
                {
                    const auto repeat = elapsedSamples / sliceSamples;
                    const auto pos = elapsedSamples % sliceSamples;
                    const auto beats = elapsedSamples * beatsPerSample;

                    if (beats >= lengthBeats)
                    {
                        stage = Stage::done;
                        break;
                    }

                    if ((elapsedSamples & 31) == 0)
                    {
                        const auto hz = juce::jmax (900.0, 14000.0 * std::pow (2.0, -beats * 0.6));
                        echoTone = (float) (1.0 - std::exp (-juce::MathConstants<double>::twoPi * hz / sampleRate));
                    }

                    // -40 dB over the whole length, a step down on every repeat.
                    const auto decay = std::pow (10.0f, (float) (-2.0 * repeat * sliceSamples * beatsPerSample / lengthBeats));
                    const auto env = juce::jmin (1.0f, (float) pos / edgeFade, (float) (sliceSamples - pos) / edgeFade);
                    toneL += echoTone * (readHistory (historyL, sliceSamples - pos) * env * decay - toneL);
                    toneR += echoTone * (readHistory (historyR, sliceSamples - pos) * env * decay - toneR);
                    fxL = toneL * wet;
                    fxR = toneR * wet;
                    break;
                }

                case washOut:
                {
                    // Lows go first; the direct sound has gone by the end, then the tail rings out.
                    if (svfG <= 0.0f || (elapsedSamples & 31) == 0)
                        setCutoff (30.0 * std::pow (60.0, progress));

                    const auto thinL = filter (svfL, inL, 1.414f, true);
                    const auto thinR = filter (svfR, inR, 1.414f, true);
                    const auto direct = (float) std::cos (progress * juce::MathConstants<double>::halfPi);
                    const auto send = progress < 1.0 ? (float) std::sin (progress * juce::MathConstants<double>::halfPi) : 0.0f;

                    auto revL = thinL * send, revR = thinR * send;
                    reverbUnit.processStereo (&revL, &revR, 1);
                    fxL = thinL * direct + revL * wet;
                    fxR = thinR * direct + revR * wet;

                    if (progress >= 1.0)
                    {
                        washPeak = juce::jmax (washPeak * 0.9999f, std::abs (revL), std::abs (revR));
                        const auto tail = (elapsedBeats - lengthBeats) * samplesPerBeat / sampleRate;

                        // Fades the last second, so the longest tails end too.
                        const auto fade = (float) juce::jlimit (0.0, 1.0, maxWashTailSeconds - tail);
                        fxL *= fade;
                        fxR *= fade;

                        if (tail >= maxWashTailSeconds || (tail > 0.5 && washPeak < 0.001f))
                            stage = Stage::done;
                    }
                    break;
                }

                case brake:
                {
                    const auto speed = 1.0 - progress;
                    const auto level = (float) juce::jmin (1.0, speed * 6.0); // no rumble at the very end
                    fxL = readHistory (historyL, 1.0 + brakeLag) * level;
                    fxR = readHistory (historyR, 1.0 + brakeLag) * level;
                    brakeLag += 1.0 - speed;

                    if (progress >= 1.0)
                        stage = Stage::done;
                    break;
                }

                case rollUp:
                {
                    // Half of the time 1 beat, a quarter 1/2, an eighth 1/4, then 1/8.
                    const auto division = progress < 0.5 ? 1.0 : progress < 0.75 ? 0.5 : progress < 0.875 ? 0.25 : 0.125;
                    const auto step = (int) std::floor (elapsedBeats * 8.0 + 1e-6);

                    if (step != rollStep)
                    {
                        if (step % juce::roundToInt (division * 8.0) == 0)
                            slicePos = 0;
                        rollStep = step;
                    }

                    const auto sliceLength = juce::jlimit (edgeFade * 2, (int) sliceL.size(), (int) (division * samplesPerBeat));

                    if (sliceFilled < (int) sliceL.size() && elapsedBeats < 1.0) // first beat: record while it plays
                    {
                        const auto env = (float) juce::jmin (1.0, (1.0 - elapsedBeats) * samplesPerBeat / edgeFade);
                        sliceL[(size_t) sliceFilled] = inL;
                        sliceR[(size_t) sliceFilled] = inR;
                        fxL = inL * env;
                        fxR = inR * env;
                        slicePos = ++sliceFilled;
                    }
                    else if (slicePos < sliceFilled)
                    {
                        const auto env = juce::jlimit (0.0f, 1.0f, juce::jmin ((float) slicePos / edgeFade,
                                                                              (float) (juce::jmin (sliceLength, sliceFilled) - slicePos) / edgeFade));
                        fxL = sliceL[(size_t) slicePos] * env;
                        fxR = sliceR[(size_t) slicePos] * env;
                        ++slicePos;
                    }

                    fxL = inL * (1.0f - wet) + fxL * wet;
                    fxR = inR * (1.0f - wet) + fxR * wet;
                    break;
                }

                case riser:
                {
                    if (progress >= 1.0)
                    {
                        stage = Stage::done;
                        break;
                    }

                    if (! playsRiser)
                        break;

                    if (svfG <= 0.0f || (elapsedSamples & 31) == 0)
                        setCutoff (250.0 * std::pow (36.0, progress)); // up to 9 kHz

                    // Rises to the end and stops there, over a few milliseconds.
                    const auto remaining = (lengthBeats - elapsedBeats) * samplesPerBeat;
                    const auto level = wet * (float) (std::pow (10.0, (progress - 1.0) * 1.5)
                                                      * juce::jmin (1.0, remaining / 200.0, elapsedSamples / 2000.0));
                    fxL += filter (svfL, noise.nextFloat() * 2.0f - 1.0f, 0.8f, false) * level;
                    fxR += filter (svfR, noise.nextFloat() * 2.0f - 1.0f, 0.8f, false) * level;
                    break;
                }

                default:
                    break;
            }

            ++elapsedSamples;
            elapsedBeats += beatsPerSample;
        }

        const auto e = engaged.getNextValue();
        left[i]  = inL + (fxL - inL) * e;
        right[i] = inR + (fxR - inR) * e;
    }

    if (on && stage == Stage::done)
        finished = true;
}

} // namespace bati
