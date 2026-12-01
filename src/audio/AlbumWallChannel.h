#pragma once

#include "audio/Deck.h"
#include "autodj/Dynamics.h"
#include "autodj/Transitions.h"

#include <array>
#include <memory>

namespace bati
{

/** The audio of AlbumWall's mixer channel: two players (FluidoDJ Decks with Key Lock, so a
    beatmix changes the tempo, not the pitch), each through a high-pass filter (the drop's
    build-up), a low shelf at 200 Hz (the bass swap), a trim (the track's levelling) and a
    gain (fades), plus a noise riser, all summed through the Normalizar master (compressor
    and limiter). Mirrors AlbumWall-DJ apps/web/src/player/webaudio.ts.

    Changes are sent from the message thread and land on the audio clock, `delaySec` after
    the next block starts. A ramp cancels whatever was scheduled from its own start on,
    like Web Audio's cancelScheduledValues. */
class AlbumWallChannel
{
public:
    static constexpr int numVoices = 2;
    /** The low EQ "kill": a shelf under the bassline and kick, all the way down. */
    static constexpr double lowCutHz = 200.0, lowCutDb = -30.0;
    /** Time constant of a twist of the low EQ knob: quick, without clicks. */
    static constexpr double knobSec = 0.015;
    /** Resonance of the build-up's high-pass: a little peak at the cutoff, like a DJ filter. */
    static constexpr double highPassQ = 1.4;
    static constexpr double riserFromHz = 300.0, riserToHz = 7000.0, riserGain = 0.35;

    AlbumWallChannel();
    ~AlbumWallChannel();

    Deck& getDeck (int voice);

    //== Message thread =============================================================
    void setGain (int voice, double value);
    /** Equal-power fade from the current gain to 1 (in) or 0 (out). */
    void fade (int voice, bool in, double durationSec);
    void ramp (int voice, double to, double durationSec, double delaySec, autodj::GainCurve);
    void setLowCut (int voice, bool on, double delaySec);
    void setLevel (int voice, double gain, double rampSec);
    void sweepHighPass (int voice, double hz, double durationSec, double delaySec);
    void riser (double durationSec, double delaySec);
    void cancelRiser();

    /** Normalizar's compressor and limiter on or off (the levelling is the player's). */
    void setNormalize (bool on) { normalize = on; }
    bool isNormalizing() const  { return normalize.load(); }

    /** Gain a voice is at, as last seen by the audio thread (for the panel and tests). */
    double getGain (int voice) const;
    /** A voice's levelling gain (setLevel), as last seen by the audio thread. */
    double getLevel (int voice) const;
    /** Gain Normalizar's compressor and limiter apply right now, in dB (0 when off). */
    double getDynamicsGainDb() const;

    /** Handover (Take Over / Back to AlbumWall): a multiplier on a voice, apart from its
        fades, set at once from the message thread... */
    void setHandoverGain (int voice, double value);
    /** ...or ramped linearly over `samples` from the audio thread, from the start of the
        next render (after the message thread's changes). */
    void handoverRamp (int voice, double to, int samples, bool curved) noexcept;

    /** The handover's crossfade shape at progress p (0..1), rising (in) or falling. Two
        copies of a track played at its own speed are the same audio: linear. Time-
        stretched, their phases differ, and a curve between linear and equal power keeps
        the level within about 1.5 dB however alike they are. */
    static double handoverShape (double p, bool in, bool curved) noexcept;

    //== Audio thread ===============================================================
    void prepare (double sampleRate, int maxBlockSize);

    /** Writes numSamples of stereo audio (overwrites the buffers). */
    void render (float* left, float* right, int numSamples) noexcept;

    /** Samples of delay added by the master (the limiter's lookahead). */
    int getLatency() const;

private:
    struct Command
    {
        enum class Type { gain, fade, ramp, lowCut, level, highPass, riser, cancelRiser, handover };
        Type type = Type::gain;
        int voice = 0;
        double value = 0.0, durationSec = 0.0, delaySec = 0.0;
        autodj::GainCurve curve = autodj::GainCurve::linear;
        bool flag = false;
    };

    struct Voice;
    struct Riser;

    void push (const Command&);
    void handle (const Command&) noexcept;

    juce::AbstractFifo fifo { 256 };
    std::array<Command, 256> commands;

    std::array<std::unique_ptr<Voice>, numVoices> voices;
    std::unique_ptr<Riser> riserVoice;
    std::unique_ptr<autodj::MasterDynamics> dynamics;
    std::atomic<bool> normalize { true };

    struct PendingRamp { bool set = false; double to = 1.0; int samples = 1; bool curved = false; };
    std::array<PendingRamp, numVoices> pendingRamps {};

    double sampleRate = 44100.0;
    juce::int64 clock = 0; // samples rendered
    juce::AudioBuffer<float> scratch;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AlbumWallChannel)
};

} // namespace bati
