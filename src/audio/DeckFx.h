#pragma once

#include <juce_dsp/juce_dsp.h>

#include <atomic>
#include <vector>

namespace bati
{

/** An effect processor: one effect at a time. The mixer's FX units each run a few of
    these on the channels assigned to them (see AudioEngine), all reading the unit's
    parameters through setSource().

    Delay, Echo and Reverb let their tails ring out when switched off; Beatmasher and
    Gater go back to the dry signal at once. Time-based effects follow the deck's tempo
    and beat grid.
*/
class DeckFx
{
public:
    enum Type { delay = 0, echo, reverb, beatmasher, gater, numTypes };

    /** Parameters written by the UI, read by the audio thread. */
    struct Params
    {
        std::atomic<bool>  on { false };
        std::atomic<int>   type { delay };
        std::atomic<float> dryWet { 0.5f }; // 0..1
        std::atomic<float> amount { 0.5f }; // 0..1, meaning depends on the effect
    };

    Params params;

    /** Reads its settings from another processor's (shared) parameters instead of its own. */
    void setSource (const Params& shared) noexcept { source = &shared; }

    void prepare (double sampleRate, int maxBlockSize);

    /** @param secondsPerBeat  beat length in output time (tempo included)
        @param beatAtStart     position in beats from the grid's first beat at the first sample
    */
    void process (float* left, float* right, int numSamples, double secondsPerBeat, double beatAtStart) noexcept;

    static juce::String getTypeName (int type);

    /** What the parameter knob means right now, e.g. "1/4" or "Feedback 60%". */
    static juce::String describeAmount (int type, float amount);

    /** Beat divisions selected by the knob (in beats). */
    static double delayBeats (float amount) noexcept;
    static double masherBeats (float amount) noexcept;
    static double gaterBeats (float amount) noexcept;

    static constexpr double echoBeats = 0.75;

private:
    static bool hasTail (int type) noexcept { return type == delay || type == echo || type == reverb; }
    void reset() noexcept;

    const Params* source = &params;
    double sampleRate = 44100.0;
    int currentType = -1;
    bool wasOn = false;

    // Delay / Echo
    std::vector<float> delayL, delayR;
    int writeIndex = 0;
    juce::SmoothedValue<float> delaySamples;
    float echoToneL = 0.0f, echoToneR = 0.0f;

    // Reverb
    juce::Reverb reverbUnit;
    std::vector<float> reverbL, reverbR;

    // Beatmasher
    std::vector<float> sliceL, sliceR;
    int slicePos = 0, sliceFilled = 0;

    // Gater
    float gate = 1.0f;

    juce::SmoothedValue<float> wetGain;
};

} // namespace bati
