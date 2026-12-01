#pragma once

#include <juce_dsp/juce_dsp.h>

#include <atomic>

namespace bati
{

/** Pre-fader processing of one mixer channel: gain trim, 3-band EQ with kills, and
    a single-knob LP/HP filter.

    The EQ splits the signal with Linkwitz-Riley crossovers, so each band can be cut
    completely (kill) and the bands sum flat at 0 dB.
*/
class ChannelStrip
{
public:
    static constexpr float gainMinDb = -12.0f, gainMaxDb = 12.0f;
    static constexpr float eqMinDb   = -26.0f, eqMaxDb   = 12.0f;
    static constexpr float lowMidCrossoverHz  = 200.0f;
    static constexpr float midHighCrossoverHz = 2500.0f;

    /** Parameters written by the UI, read by the audio thread. */
    struct Params
    {
        std::atomic<float> gainDb { 0.0f };
        std::atomic<float> highDb { 0.0f }, midDb { 0.0f }, lowDb { 0.0f };
        std::atomic<bool>  killHigh { false }, killMid { false }, killLow { false };
        std::atomic<float> filter { 0.0f };  // -1 = low-pass .. 0 = off .. +1 = high-pass
        std::atomic<float> volume { 1.0f };  // channel fader, 0..1
        std::atomic<bool>  cue { false };    // send to headphones
    };

    Params params;

    void prepare (double sampleRate, int maxBlockSize);
    void process (float* left, float* right, int numSamples) noexcept;

    /** Fader position (0..1) to linear gain. */
    static float faderToGain (float position) noexcept { return position * position; }

private:
    void updateFilterCutoff (float position) noexcept;

    double sampleRate = 44100.0;

    juce::dsp::LinkwitzRileyFilter<float> lowSplit, highSplit, lowAllpass;
    juce::dsp::StateVariableTPTFilter<float> lowPass, highPass;

    juce::SmoothedValue<float> gain, low, mid, high, filterPosition;
};

} // namespace bati
