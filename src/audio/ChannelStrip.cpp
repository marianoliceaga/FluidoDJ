#include "audio/ChannelStrip.h"

namespace bati
{

namespace
{
    constexpr float filterResonance   = 0.9f;
    constexpr float lowPassMinHz      = 60.0f;
    constexpr float highPassMaxHz     = 8000.0f;
    constexpr float openLowPassHz     = 20000.0f;
    constexpr float openHighPassHz    = 20.0f;
    constexpr int   filterUpdateEvery = 16; // samples between cutoff updates

    float bandGain (float db, bool killed) noexcept
    {
        return killed ? 0.0f : juce::Decibels::decibelsToGain (db);
    }
}

void ChannelStrip::prepare (double newSampleRate, int maxBlockSize)
{
    sampleRate = newSampleRate;

    const juce::dsp::ProcessSpec spec { sampleRate, (juce::uint32) maxBlockSize, 2 };

    lowSplit.prepare (spec);
    lowSplit.setCutoffFrequency (lowMidCrossoverHz);

    highSplit.prepare (spec);
    highSplit.setCutoffFrequency (midHighCrossoverHz);

    // The low band skips the second crossover; an all-pass at the same frequency keeps
    // its phase aligned with the other bands so the sum stays flat.
    lowAllpass.prepare (spec);
    lowAllpass.setType (juce::dsp::LinkwitzRileyFilterType::allpass);
    lowAllpass.setCutoffFrequency (midHighCrossoverHz);

    for (auto* filter : { &lowPass, &highPass })
    {
        filter->prepare (spec);
        filter->setResonance (filterResonance);
    }
    lowPass.setType (juce::dsp::StateVariableTPTFilterType::lowpass);
    highPass.setType (juce::dsp::StateVariableTPTFilterType::highpass);

    for (auto* smoothed : { &gain, &low, &mid, &high })
        smoothed->reset (sampleRate, 0.02);
    filterPosition.reset (sampleRate, 0.03);

    gain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (params.gainDb.load()));
    low.setCurrentAndTargetValue (bandGain (params.lowDb, params.killLow));
    mid.setCurrentAndTargetValue (bandGain (params.midDb, params.killMid));
    high.setCurrentAndTargetValue (bandGain (params.highDb, params.killHigh));
    filterPosition.setCurrentAndTargetValue (params.filter);
    updateFilterCutoff (params.filter);
}

void ChannelStrip::updateFilterCutoff (float position) noexcept
{
    const auto nyquistLimit = (float) sampleRate * 0.45f;

    // Exponential sweeps feel even across the knob's travel.
    const auto lowPassHz = position < 0.0f
                             ? openLowPassHz * std::pow (lowPassMinHz / openLowPassHz, -position)
                             : openLowPassHz;
    const auto highPassHz = position > 0.0f
                              ? openHighPassHz * std::pow (highPassMaxHz / openHighPassHz, position)
                              : openHighPassHz;

    lowPass.setCutoffFrequency (juce::jmin (lowPassHz, nyquistLimit));
    highPass.setCutoffFrequency (highPassHz);
}

void ChannelStrip::process (float* left, float* right, int numSamples) noexcept
{
    gain.setTargetValue (juce::Decibels::decibelsToGain (params.gainDb.load()));
    low.setTargetValue (bandGain (params.lowDb, params.killLow));
    mid.setTargetValue (bandGain (params.midDb, params.killMid));
    high.setTargetValue (bandGain (params.highDb, params.killHigh));
    filterPosition.setTargetValue (params.filter);

    float* channels[] { left, right };

    for (int i = 0; i < numSamples; ++i)
    {
        if (i % filterUpdateEvery == 0)
            updateFilterCutoff (filterPosition.getCurrentValue());

        const auto g  = gain.getNextValue();
        const auto gl = low.getNextValue();
        const auto gm = mid.getNextValue();
        const auto gh = high.getNextValue();
        filterPosition.getNextValue();

        for (int ch = 0; ch < 2; ++ch)
        {
            const auto input = channels[ch][i] * g;

            float lowBand, rest, midBand, highBand;
            lowSplit.processSample (ch, input, lowBand, rest);
            highSplit.processSample (ch, rest, midBand, highBand);
            lowBand = lowAllpass.processSample (ch, lowBand);

            auto output = lowBand * gl + midBand * gm + highBand * gh;
            output = lowPass.processSample (ch, output);
            output = highPass.processSample (ch, output);

            channels[ch][i] = output;
        }
    }
}

} // namespace bati
