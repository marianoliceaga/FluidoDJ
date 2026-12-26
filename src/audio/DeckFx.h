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

    The transition effects run once from start to end:
    - Echo Out cuts the channel and repeats what it just played, quieter and darker.
    - Wash Out thins the channel from the lows up while it sinks into a long reverb.
    - Brake slows the channel down to a stop, like a turntable switched off.
    - Roll Up repeats 1 beat, then 1/2, 1/4 and 1/8, and holds the last until switched off.
    - Riser adds rising noise over the music and cuts on its last beat.
    Roll Up and Riser start on the beat, the others at once. After the end (hasFinished())
    the first three stay silent until switched off; AudioEngine pauses the channel then.
*/
class DeckFx
{
public:
    enum Type { delay = 0, echo, reverb, beatmasher, gater, echoOut, washOut, brake, rollUp, riser, numTypes };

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

    /** Riser sounds by itself, so only one of the processors that share a unit plays it. */
    void setPlaysRiser (bool shouldPlay) noexcept { playsRiser = shouldPlay; }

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

    static double echoOutBeats (float amount) noexcept;
    static double washOutBeats (float amount) noexcept;
    static double brakeBeats (float amount) noexcept;
    static double rollUpBeats (float amount) noexcept;
    static double riserBeats (float amount) noexcept;

    static constexpr double echoBeats = 0.75;

    /** How long Echo Out's repeats last, in beats. */
    static constexpr double echoOutLength = 8.0;

    /** A press up to this long after a beat (in beats) still counts as on that beat. */
    static constexpr double lateStart = 0.1;

    /** Effects that run once from start to end, started by switching the unit on. */
    static bool isTransition (int type) noexcept { return type >= echoOut && type <= riser; }

    /** Whether the channel is paused when the effect ends. */
    static bool pausesAtEnd (int type) noexcept { return type == echoOut || type == washOut || type == brake; }

    /** Whether Dry/Wet changes the effect. */
    static bool usesDryWet (int type) noexcept { return type != brake; }

    /** A transition effect that is on has come to its end (Roll Up never does). */
    bool hasFinished() const noexcept { return finished.load(); }

private:
    /** Transition effects. */
    enum class Stage { idle, waiting, running, done };

    void recordHistory (const float* left, const float* right, int numSamples) noexcept;
    float readHistory (const std::vector<float>& buffer, double samplesBack) const noexcept;
    void beginTransition (int type, float amount, double samplesPerBeat, double beatsLate) noexcept;
    void processTransition (int type, float* left, float* right, int numSamples,
                            double samplesPerBeat, double beatAtStart, bool on, float mix, float amount) noexcept;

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

    // Transition effects
    bool playsRiser = true;
    std::atomic<bool> finished { false };
    Stage stage = Stage::idle;
    std::vector<float> historyL, historyR; // the last seconds of the input
    int historyWrite = 0;
    juce::SmoothedValue<float> engaged, mixGain; // effect in for dry; Dry/Wet
    double lengthBeats = 0.0, elapsedBeats = 0.0;
    double lastBeat = 0.0, waitedBeats = 0.0;
    int elapsedSamples = 0, sliceSamples = 0;
    int rollStep = 0;
    double brakeLag = 0.0;
    float echoTone = 1.0f, toneL = 0.0f, toneR = 0.0f;
    float washPeak = 0.0f;
    struct Svf { float s1 = 0.0f, s2 = 0.0f; };
    Svf svfL, svfR;
    juce::Random noise;
};

} // namespace bati
