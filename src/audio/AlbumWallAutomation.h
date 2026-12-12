#pragma once

#include "audio/ChannelStrip.h"
#include "autodj/Dynamics.h"
#include "autodj/Transitions.h"

#include <array>
#include <memory>

namespace bati
{

/** How AlbumWall mixes on decks A and B: it moves their real mixer controls, the way a
    DJ would, so the screen shows what it does and a Take Over finds each deck exactly as
    it sounds.

    - gain (fades and switches) moves the channel fader (gain = fader², as the mixer),
    - the low cut (bass swap) turns the Low EQ knob all the way down and back,
    - the build-up's high-pass turns the Filter knob towards HP,
    - the track's levelling sets the Gain knob.

    Its noise riser and Normalizar's compressor and limiter work on the master: the riser
    always, the dynamics only while AlbumWall drives the decks (and Normalizar is on).

    Changes are sent from the message thread and land on the audio clock, `delaySec` after
    the next block starts. A ramp cancels whatever was scheduled from its own start on,
    like Web Audio's cancelScheduledValues. A control is only written while AlbumWall
    moves it, so whatever the DJ sets in between stays, and the next move starts from
    there. */
class AlbumWallAutomation
{
public:
    static constexpr int numDecks = 2;
    /** Where the Low knob goes for the bass swap: all the way down. */
    static constexpr float lowCutDb = ChannelStrip::eqMinDb;
    static constexpr double riserFromHz = 300.0, riserToHz = 7000.0, riserGain = 0.35;
    /** The audio thread moves controls in steps of at most this many samples while
        AlbumWall drives, so its moves land within about 3 ms. */
    static constexpr int stepSamples = 128;

    AlbumWallAutomation();
    ~AlbumWallAutomation();

    /** The mixer channels of decks A and B (set once, before audio starts). */
    void attach (ChannelStrip::Params& a, ChannelStrip::Params& b) { strips = { &a, &b }; }

    //== Message thread =============================================================
    void setGain (int deck, double value);
    /** Equal-power fade from the current gain to 1 (in) or 0 (out). */
    void fade (int deck, bool in, double durationSec);
    void ramp (int deck, double to, double durationSec, double delaySec, autodj::GainCurve);
    void setLowCut (int deck, bool on, double delaySec);
    void setLevel (int deck, double gain, double rampSec);
    void sweepHighPass (int deck, double hz, double durationSec, double delaySec);
    void riser (double durationSec, double delaySec);
    void cancelRiser();

    /** Drops every move still to come on a deck; its controls stay where they are. */
    void cancel (int deck);

    /** Normalizar's compressor and limiter on or off (the levelling is the player's). */
    void setNormalize (bool on) { normalize = on; }
    bool isNormalizing() const  { return normalize.load(); }

    /** True while AlbumWall plays on the decks (not after a Take Over): Normalizar's
        dynamics work only then. */
    void setDriving (bool on) { driving = on; }
    bool isDriving() const    { return driving.load(); }

    /** Gain AlbumWall last gave a deck (the fader's gain), as the audio thread saw it. */
    double getGain (int deck) const;
    /** A deck's levelling gain (the Gain knob), as the audio thread saw it. */
    double getLevel (int deck) const;
    /** Gain Normalizar's compressor and limiter apply right now, in dB (0 when off). */
    double getDynamicsGainDb() const;

    //== Conversions ================================================================
    static float faderFor (double gain) noexcept;
    static double gainOfFader (float position) noexcept;
    /** Filter knob position (0..1, HP side) for a high-pass cutoff, and back. */
    static float filterFor (double hz) noexcept;
    static double hzOfFilter (float position) noexcept;

    //== Audio thread ===============================================================
    void prepare (double sampleRate, int maxBlockSize);

    /** Moves the decks' controls for the next numSamples (before the mixer runs). */
    void apply (int numSamples) noexcept;

    /** Adds the riser to the master and runs Normalizar on it, in place; then advances
        the clock by numSamples. */
    void processMaster (float* left, float* right, int numSamples) noexcept;

    /** Samples of delay added to the master (the limiter's lookahead). */
    int getLatency() const;

private:
    struct Command
    {
        enum class Type { gain, fade, ramp, lowCut, level, highPass, riser, cancelRiser, cancel };
        Type type = Type::gain;
        int deck = 0;
        double value = 0.0, durationSec = 0.0, delaySec = 0.0;
        autodj::GainCurve curve = autodj::GainCurve::linear;
    };

    struct Lane;
    struct Riser;

    void push (const Command&);
    void handle (const Command&) noexcept;

    juce::AbstractFifo fifo { 256 };
    std::array<Command, 256> commands;

    std::array<ChannelStrip::Params*, numDecks> strips {};
    std::array<std::unique_ptr<Lane>, numDecks> lanes;
    std::unique_ptr<Riser> riserVoice;
    std::unique_ptr<autodj::MasterDynamics> dynamics;
    std::atomic<bool> normalize { true }, driving { false };

    double sampleRate = 44100.0;
    juce::int64 clock = 0; // samples rendered

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AlbumWallAutomation)
};

} // namespace bati
