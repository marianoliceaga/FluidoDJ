#pragma once

#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_formats/juce_audio_formats.h>

#include "audio/AlbumWallChannel.h"
#include "audio/ChannelStrip.h"
#include "audio/Deck.h"
#include "audio/DeckFx.h"
#include "audio/Recorder.h"
#include "audio/Sampler.h"

#include <array>
#include <optional>

namespace bati
{

class Settings;

/** Master section parameters, written by the UI and read by the audio thread. */
struct MasterParams
{
    std::atomic<float> crossfader   { 0.0f }; // -1 = deck A only, +1 = deck B only
    std::atomic<float> masterVolume { 0.8f }; // 0..1
    std::atomic<float> cueMix       { 0.0f }; // headphones: 0 = cue only, 1 = master only
    std::atomic<float> phonesVolume { 0.8f }; // 0..1
};

/** Owns the audio device, the two decks and the mixer, and routes the master and
    headphone (cue) buses to stereo pairs of the device's active outputs. */
class AudioEngine : public juce::AudioIODeviceCallback,
                    private juce::ChangeListener
{
public:
    static constexpr int numDecks = 2;
    static constexpr int noOutput = -1;

    enum Meter { meterDeckA = 0, meterDeckB, meterMaster, meterAlbumWall, numMeters };

    /** Where AlbumWall's channel goes: straight to the master, or through a crossfader side. */
    enum class Assign { none = 0, a, b };

    explicit AudioEngine (Settings&);
    ~AudioEngine() override;

    /** Opens the saved audio device (or a default one, preferring ASIO). */
    void start();

    juce::AudioDeviceManager& getDeviceManager() { return deviceManager; }
    Deck& getDeck (int index)                        { return decks[(size_t) index]; }
    ChannelStrip::Params& getChannel (int index)     { return strips[(size_t) index].params; }
    MasterParams& getMaster()                        { return master; }

    //== FX units ==================================================================
    /** Two shared FX units on the mixer. Any channel (deck A, deck B, AlbumWall) can be
        assigned to either or both, after its fader; a channel in both goes through FX 1,
        then FX 2. Delay and beat effects follow the sync master's tempo, or else the
        assigned channel that plays (the louder one when several do). */
    static constexpr int numFxUnits = 2;
    enum FxChannel { fxDeckA = 0, fxDeckB, fxAlbumWall, numFxChannels };

    DeckFx::Params& getFxUnit (int unit)             { return fxUnits[(size_t) juce::jlimit (0, numFxUnits - 1, unit)]; }
    std::atomic<bool>& getFxAssign (int channel, int unit)
    {
        return fxAssign[(size_t) juce::jlimit (0, numFxChannels - 1, channel)][(size_t) juce::jlimit (0, numFxUnits - 1, unit)];
    }
    bool isFxAssigned (int channel, int unit)        { return getFxAssign (channel, unit).load(); }
    void setFxAssigned (int channel, int unit, bool on) { getFxAssign (channel, unit) = on; }

    /** Chooses a unit's effect. A transition effect switches the unit off: it starts, and
        can pause the track, only when the unit is switched on with it chosen. */
    void setFxType (int unit, int type);

    /** Message thread, called regularly. When a transition effect has ended, pauses the
        channels in its unit (Echo Out, Wash Out and Brake) and switches the unit off. */
    void finishFx();

    /** Pauses AlbumWall if it plays; set by the owner of its controller. */
    std::function<void()> onPauseAlbumWall;

    /** The channel a unit takes its tempo from right now (-1: none), for the panel. */
    int getFxTempoChannel (int unit) const           { return fxTempoChannel[(size_t) juce::jlimit (0, numFxUnits - 1, unit)].load(); }

    //== AlbumWall's channel ========================================================
    AlbumWallChannel& getAlbumWall()                 { return albumWall; }
    ChannelStrip::Params& getAlbumWallStrip()        { return albumWallStrip.params; }
    Assign getAlbumWallAssign() const                { return (Assign) albumWallAssign.load(); }
    void setAlbumWallAssign (Assign a)               { albumWallAssign = (int) a; }
    juce::AudioFormatManager& getFormatManager()     { return formatManager; }

    //== Handover (Take Over / Back to AlbumWall) ===================================
    enum class Handover { toDeck = 0, toAlbumWall = 1 };

    /** Crossfade between the two copies of the track. They are aligned to the sample, so
        it only hides the small differences in level. */
    static constexpr double handoverFadeSec = 0.05;

    /** Message thread. Moves the sound of a track from one side to the same track loaded
        on the other, at the same tempo: at the start of the next block the receiving side
        is put at the giving side's position (allowing for Normalizar's lookahead), then
        the two crossfade. toDeck: the deck starts playing then (set its handover gain to 0
        before); toAlbumWall: the voice already plays, silenced with setHandoverGain (0). */
    void startHandover (Handover, int deckIndex, int voice);

    /** True from startHandover() until the crossfade is over. */
    bool isHandingOver() const { return handoverState.load() != 0; }

    /** A multiplier on a deck's sound: 0 after handing its track to AlbumWall, until set back. */
    void setDeckHandoverGain (int deckIndex, float gain) { deckHandover[(size_t) deckIndex] = gain; }
    float getDeckHandoverGain (int deckIndex) const      { return deckHandover[(size_t) deckIndex].load(); }

    /** Whether anything plays right now: a deck (cue preview too), AlbumWall or a
        sampler pad. Counts the trial's playback time. */
    bool isAnythingPlaying();

    //== Recording (message thread) =================================================
    Recorder& getRecorder() { return recorder; }

    /** The SAMPLER pads' sounds, played over the master. */
    Sampler& getSampler() { return sampler; }

    /** Puts the saved sampler sounds (or the built-in ones) and level in place. */
    void loadSamplerSettings();

    /** Starts recording the master to a new file in the folder; returns false on failure. */
    bool startRecording (const juce::File& folder, Recorder::Format);
    void stopRecording() { recorder.stop(); }

    //== Loading ===================================================================
    static juce::String getSupportedWildcard();
    bool canLoad (const juce::File&) const;

    /** A deck that is playing never takes a new track (load button, drag and drop,
        keys, MIDI, streaming, "Open with"); only a paused or empty deck does.
        AlbumWall's own deck and the Take Over handover put tracks on silent decks
        directly and are not affected. */
    bool canLoadOnto (int deckIndex) const;

    /** canLoadOnto, and when it is false, onLoadRefused is called. */
    bool acceptsLoad (int deckIndex);

    /** Called on the message thread when a load is refused because the deck is playing. */
    std::function<void (int deckIndex)> onLoadRefused;

    /** Called on the message thread when a file can't be loaded: it is missing, its
        type isn't supported, or it can't be decoded (damaged or unusual encoding). */
    std::function<void (int deckIndex, const juce::File&)> onLoadFailed;

    /** A local file that can't be decoded is repaired in the background (see
        TrackRepair): the original stays as it is and the next load of it uses the
        repaired copy. Each file is tried once per run. */
    bool isRepairing (const juce::File&) const;

    /** Repair was tried in this run and nothing could be rescued. */
    bool couldNotRepair (const juce::File&) const;

    /** Called on the message thread when a repair ends. */
    std::function<void (const juce::File&, bool repaired)> onRepairFinished;

    /** Decodes the file on a background thread, then puts it on the deck.
        Returns false (and loads nothing) when the deck is playing. If the deck
        starts playing while the file is decoded, the decoded track is dropped. */
    bool loadTrack (int deckIndex, const juce::File&);

    /** Same, with the track's details given instead of read from the file's tags
        (streamed tracks: artist, title, BPM and key come from the service). */
    bool loadTrack (int deckIndex, const juce::File&, const TrackInfo& info);

    /** Called on the message thread when a load starts (before decoding). */
    std::function<void (int deckIndex)> onLoadStarted;

    /** Updates BPM/key shown for a file that is loaded on a deck (after analysis). */
    void updateTrackInfo (const juce::File&, double bpm, const MusicalKey&, double firstBeat = -1.0,
                          const TempoMap& = {});
    /** The same for its phrases and vocals. */
    void updateTrackMarks (const juce::File&, const PhraseMap&, const VocalMap&);

    /** Called on the message thread after a track is put on a deck. */
    std::function<void (int deckIndex)> onTrackLoaded;

    //== Output routing (message thread) ===========================================
    /** Names of the active output channels grouped in stereo pairs. */
    juce::StringArray getOutputPairNames() const;
    int getMasterPair() const { return masterPair.load(); }
    int getCuePair() const    { return cuePair.load(); }
    void setRouting (int newMasterPair, int newCuePair);

    /** True if the deck's channel fader, the crossfader and the master volume let it
        be heard on the master output. */
    bool isAudibleOnMaster (int deckIndex) const;

    /** Decodes a whole file into memory (any thread); null when it cannot be read. */
    static LoadedTrack::Ptr decode (juce::AudioFormatManager&, const juce::File&, const TrackInfo* info);

    /** Constant-power crossfader: gains for deck A and B. */
    static std::pair<float, float> crossfaderGains (float position) noexcept;

    /** Peak level since the last call (0..1+). */
    float takePeak (Meter meter) { return peaks[(size_t) meter].exchange (0.0f); }

    /** The same peak, kept apart for the controllers' level meters (their own reader). */
    float takeControllerPeak (Meter meter) { return controllerPeaks[(size_t) meter].exchange (0.0f); }

    //== Sync =======================================================================
    /** The tempo reference: -1 = none. Becomes automatic when a deck is played alone or
        the master stops while the other deck plays; setMaster() forces it. */
    int getMasterDeck() const { return masterDeck.load(); }
    void setMasterDeck (int deckIndex);

    /** Sync on/off for a deck. Turning it on aligns tempo and beats with the master
        right away; while on, small drifts are corrected continuously. */
    void setSync (int deckIndex, bool shouldSync);

    /** Quantize (Q): hotcues and loops snap to beats and jumps keep the beat phase. */
    bool isQuantizeOn() const { return quantize.load(); }
    void setQuantize (bool on) { quantize = on; for (auto& d : decks) d.sendChangeMessage(); }

    /** Transposes the deck by the smallest number of semitones that makes its key
        compatible with the other deck's key. */
    void keySync (int deckIndex);

    //== AudioIODeviceCallback =====================================================
    void audioDeviceIOCallbackWithContext (const float* const* inputChannelData, int numInputChannels,
                                           float* const* outputChannelData, int numOutputChannels,
                                           int numSamples,
                                           const juce::AudioIODeviceCallbackContext&) override;
    void audioDeviceAboutToStart (juce::AudioIODevice*) override;
    void audioDeviceStopped() override;

private:
    static constexpr int blockSize = 512;

    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    bool openPreferredAsioDevice (int outputsWanted);
    void processBlock (float* const* outputs, int numOutputs, int numSamples) noexcept;
    void updateSync() noexcept;
    bool startLoad (int deckIndex, const juce::File&, std::optional<TrackInfo> info);
    void updatePeak (Meter, const float* left, const float* right, int numSamples) noexcept;
    void beginHandover() noexcept;
    float handoverGainAt (int sample) const noexcept;

    Settings& settings;
    juce::AudioDeviceManager deviceManager;
    juce::AudioFormatManager formatManager;
    juce::ThreadPool loaderPool { juce::ThreadPoolOptions{}.withThreadName ("Track loader")
                                                          .withNumberOfThreads (2) };
    juce::ThreadPool repairPool { juce::ThreadPoolOptions{}.withThreadName ("Track repair")
                                                          .withNumberOfThreads (1) };
    std::atomic<bool> stopRepairs { false };
    juce::StringArray repairing, unrepairable;
    void startRepair (const juce::File&);

    std::array<Deck, numDecks> decks;
    std::array<ChannelStrip, numDecks> strips;
    std::array<DeckFx::Params, numFxUnits> fxUnits;
    std::array<std::array<std::atomic<bool>, numFxUnits>, numFxChannels> fxAssign {};
    std::array<std::atomic<int>, numFxUnits> fxTempoChannel {};
    // Signal paths: channels in FX 1 only, FX 2 only, or both (FX 1 then FX 2).
    enum FxPath { fxPathOne = 0, fxPathTwo, fxPathBoth, numFxPaths };
    DeckFx fxOne, fxTwo, fxBothOne, fxBothTwo;
    std::atomic<juce::uint32> fxBlocks { 0 };                       // blocks processed
    std::array<std::optional<juce::uint32>, numFxUnits> fxPausedAt; // block count when finishFx() paused
    juce::AudioBuffer<float> fxBuses[numFxPaths];
    void routeToFx (int channel, const float* left, const float* right, int numSamples) noexcept;
    void processFx (int numSamples) noexcept;
    std::array<float, numFxChannels> fxLevel {};
    std::array<bool, numFxChannels> fxPlaying {};
    struct BeatClock { double secondsPerBeat = 0.5, beat = 0.0; bool known = false; };
    static BeatClock beatClockOf (const Deck&) noexcept;
    BeatClock fxClock (int unit, const float* channelLevels) noexcept;
    std::array<BeatClock, numFxUnits> lastFxClock {};
    AlbumWallChannel albumWall;
    ChannelStrip albumWallStrip;
    std::atomic<int> albumWallAssign { 0 };
    Recorder recorder;
    Sampler sampler;
    std::atomic<double> currentSampleRate { 44100.0 };
    MasterParams master;

    std::atomic<int> masterPair { 0 };
    std::atomic<int> cuePair { 1 };
    std::atomic<int> masterDeck { -1 };
    std::atomic<bool> quantize { true };
    std::array<std::atomic<bool>, numDecks> snapRequested {};
    std::array<bool, numDecks> wasPlaying {};
    std::array<std::atomic<float>, numMeters> peaks {};
    std::array<std::atomic<float>, numMeters> controllerPeaks {};

    std::atomic<int> handoverState { 0 }; // 0 idle, 1 asked for, 2 crossfading
    std::atomic<int> handoverDirection { 0 }, handoverDeck { 0 }, handoverVoice { 0 };
    std::array<std::atomic<float>, numDecks> deckHandover {};
    // Audio thread: samples since the handover began, Normalizar's delay, the fade's length.
    juce::int64 handoverElapsed = 0;
    int handoverLatency = 0, handoverFade = 1;
    bool handoverCurved = false;

    // Audio thread state
    juce::AudioBuffer<float> deckBuffers[numDecks], albumWallBuffer, masterBus, cueBus;
    juce::SmoothedValue<float> deckOutGain[numDecks], albumWallOutGain, masterGain, cueMixValue, phonesGain;

    JUCE_DECLARE_WEAK_REFERENCEABLE (AudioEngine)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AudioEngine)
};

} // namespace bati
