#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_events/juce_events.h>

#include "library/TrackInfo.h"


#include <array>
#include <atomic>
#include <functional>
#include <vector>

namespace bati
{

/** A fully decoded track held in memory (always stereo), plus its waveform summary. */
struct LoadedTrack : public juce::ReferenceCountedObject
{
    using Ptr = juce::ReferenceCountedObjectPtr<LoadedTrack>;

    /** Zero samples appended after the audio so interpolation can read slightly ahead. */
    static constexpr int padding = 64;

    /** Audio samples summarised by each waveform bin. */
    static constexpr int samplesPerBin = 64;

    juce::File file;
    TrackInfo info;                 // tags: artist, title, BPM, key
    juce::AudioBuffer<float> audio; // length + padding samples
    juce::int64 length = 0;         // valid samples
    double sampleRate = 44100.0;

    // Waveform summary, one value per bin, scaled 0..255.
    std::vector<juce::uint8> peak; // maximum absolute sample
    std::vector<juce::uint8> rms;  // loudness

    // Peak level of each frequency band per bin (0..255), for the coloured waveform:
    // below 200 Hz, 200 Hz - 2.5 kHz, above 2.5 kHz (the mixer's EQ bands).
    std::vector<juce::uint8> low, mid, high;

    double getLengthSeconds() const { return (double) length / sampleRate; }
    double getBinsPerSecond() const { return sampleRate / samplesPerBin; }
    int getNumBins() const          { return (int) peak.size(); }

    /** Computes peak, rms and the band levels from the audio. */
    void buildWaveform();
};

/** One playback deck: transport (play, cue, seek), scratch, nudge, tempo, Key Lock
    and Key Shift over an in-memory track.

    Key Lock and Key Shift use a Signalsmith Stretch time-stretcher: with Key Lock the
    tempo changes the speed only; Key Shift transposes by semitones. Without either,
    playback is plain resampling (tempo changes the pitch, like a turntable).

    Threading: transport methods are called from the message thread; render() runs on
    the audio thread. The track pointer is swapped under a lock that the audio thread
    only try-locks, so loading never blocks audio.
*/
class Deck : public juce::ChangeBroadcaster
{
public:
    Deck();
    ~Deck() override;

    //== Message thread ==========================================================
    void setTrack (LoadedTrack::Ptr newTrack);
    LoadedTrack::Ptr getTrack() const { return track; }
    bool hasTrack() const { return track != nullptr; }

    void setLoading (bool isLoading);
    bool isLoading() const { return loading; }

    /** Download progress (0..1) while a streamed track is fetched before decoding;
        -1 when nothing is being downloaded. */
    void setDownloadProgress (float progress);
    float getDownloadProgress() const { return downloadProgress; }

    void togglePlay();
    void setPlaying (bool shouldPlay);
    bool isPlaying() const { return playing.load(); }

    /** CDJ-style cue: when paused, sets the cue point (if moved) and previews while held;
        when playing, jumps back to the cue point and stops. */
    void cuePressed();
    void cueReleased();
    double getCuePointSeconds() const;

    void seekToSeconds (double seconds);
    double getPositionSeconds() const;
    double getLengthSeconds() const;

    /** Position extrapolated from the last audio block, for smooth animation. */
    double getDisplayPositionSeconds() const;

    /** Temporary speed change while playing (e.g. +0.04 = 4 % faster). */
    void setNudge (double amount);

    /** Tempo change as a fraction (+0.025 = 2.5 % faster), limited to the tempo range. */
    void setTempo (double fraction);
    double getTempo() const { return tempo.load(); }

    /** Tempo fader range: 0.08, 0.16 or 0.50. Narrowing it clamps the tempo. */
    static constexpr double tempoRanges[] { 0.08, 0.16, 0.50 };
    void setTempoRange (double range);
    double getTempoRange() const { return tempoRange.load(); }
    void cycleTempoRange();

    /** Key Lock: tempo changes do not change the pitch. On by default. */
    void setKeyLock (bool);
    bool isKeyLocked() const { return keyLock.load(); }

    /** Key Shift in semitones (-12 .. +12). */
    void setKeyShift (int semitones);
    int getKeyShift() const { return keyShift.load(); }

    /** The key heard right now: the track's key moved by Key Shift and, without
        Key Lock, by the tempo. */
    MusicalKey getEffectiveKey() const;

    /** Sync on/off (the engine matches tempo and beat phase to the master deck). */
    void setSync (bool);
    bool isSynced() const { return sync.load(); }

    /** Beat grid used for sync: BPM and the time of one beat (seconds). */
    void setBeatInfo (double bpm, double firstBeat, const TempoMap& map = {});
    /** The track's BPM; the average when its tempo varies. */
    double getBpm() const       { return bpm.load(); }
    double getFirstBeat() const { return firstBeat.load(); }
    bool hasBeatGrid() const    { return bpm.load() > 0.0 && firstBeat.load() >= 0.0; }
    bool hasVariableTempo() const { return variable.load(); }

    /** The tempo of the track at a place in it (getBpm() without a grid). Any thread. */
    double getBpmAt (double seconds) const noexcept;
    /** The tempo where the track is now. */
    double getCurrentBpm() const noexcept { return getBpmAt (getAudiblePositionSeconds()); }
    /** Beats since the grid's anchor, with the fraction. Any thread. */
    double getBeatAt (double seconds) const noexcept;
    double getTimeOfBeat (double beat) const noexcept;
    /** `beats` after a time, following the grid. */
    double getTimeAfter (double seconds, double beats) const noexcept;
    /** The whole grid (fixed or variable), to draw it. */
    TempoMap getGrid() const;

    //== Hotcues, loops, beatjump, grid (message thread) ==========================
    static constexpr int numHotcues = 8;
    using Hotcues = std::array<double, numHotcues>; // seconds, -1 = empty

    Hotcues getHotcues() const { return hotcues; }
    /** Sets the hotcues of the loaded track (no onHotcuesChanged). */
    void setHotcues (const Hotcues&);
    /** Empty slot: stores the current position (on the nearest beat with quantize).
        Set slot: jumps there; when playing with quantize, the beat phase is kept. */
    void triggerHotcue (int slot, bool quantize);
    void deleteHotcue (int slot);
    std::function<void()> onHotcuesChanged;

    double getLoopBeats() const { return loopBeats.load(); }
    void halveLoop();
    void doubleLoop();
    /** Loop of the current size from the current beat (or position), or exit the loop. */
    void toggleAutoLoop (bool quantize);
    void setLoopIn (bool quantize);
    void setLoopOut (bool quantize);
    bool isLooping() const          { return looping.load(); }
    double getLoopInSeconds() const  { return loopIn.load() / trackRate.load(); }
    double getLoopOutSeconds() const { return loopOut.load() / trackRate.load(); }

    /** Jumps by the loop size (direction -1 / +1); an active loop moves along. */
    void beatJump (int direction);

    /** GRID mode in the UI: the beat grid is drawn on the waveform for editing. */
    void setGridEditing (bool on) { gridEditing = on; sendChangeMessage(); }
    bool isGridEditing() const    { return gridEditing; }

    /** Beat grid: makes the current position a beat (keeps the BPM and which beat
        starts each bar). */
    void setBeatHere();
    /** Beat grid: makes the current position beat 1 of a bar (keeps the BPM). */
    void setBarHere();
    /** Beat grid: a marker on the beat nearest to the current position, moved to be exactly
        here. The tempo before it changes so that the beats meet it. */
    void addGridMarker();
    /** Beat grid: takes out the marker nearest to the current position. */
    void removeGridMarker();
    /** Beat grid: one tempo again (the average), with the beats right where the track is. */
    void setFixedGrid();
    std::function<void()> onGridChanged;

    /** Phrases and vocals of the track, as the waveforms draw them (message thread). */
    PhraseMap getPhrases() const { return track != nullptr ? track->info.phrases : PhraseMap {}; }
    VocalMap getVocals() const   { return track != nullptr ? track->info.vocals : VocalMap {}; }
    /** Takes an analysis' result or what the library has (TrackInfo::takeMarks). */
    void setMarks (const PhraseMap&, const VocalMap&);
    /** Takes phrases corrected by hand and tells the app. */
    void editPhrases (const PhraseMap&);
    std::function<void()> onPhrasesEdited;

    /** Length of one beat in seconds where the track is (120 BPM if it has no BPM). */
    double beatSeconds() const { return bpm.load() > 0.0 ? 60.0 / getBpmAt (getPositionSeconds()) : 0.5; }
    /** The beat closest to a time (the time itself without a grid). */
    double nearestBeat (double seconds) const;

    /** Scratching: the audio follows a target position, forwards or backwards. */
    void startScratch();
    void setScratchTarget (double seconds);
    void endScratch();
    bool isScratching() const { return scratching.load(); }

    //== Called by the engine's sync (audio thread) =============================
    /** Position of what is being heard, in seconds. */
    double getAudiblePositionSeconds() const;
    /** Sets the tempo without the range limit or a change message. */
    void setSyncTempo (double fraction) { tempo = fraction; }
    /** Small speed correction that keeps the beats aligned (1 = none). */
    void setSyncCorrection (double factor) { syncCorrection = factor; }
    /** Jumps to a position (safe from the audio thread). */
    void requestSeekSeconds (double seconds);
    /** Starts playing from a position, from the audio thread (no change message: the
        message thread sends one later). Used to hand a track over without a gap. */
    void startPlayingFromAudioThread (double seconds) noexcept;

    /** True while the user moves the deck by hand (nudge or scratch): sync must not
        fight it. */
    bool isBeingMovedByHand() const { return nudge.load() != 0.0 || scratching.load(); }

    /** Beat offset kept by sync after a nudge (beats, -0.5 .. 0.5). */
    double getPhaseOffset() const          { return phaseOffset.load(); }
    void setPhaseOffset (double beats)     { phaseOffset = beats; }

    /** Phase difference to the master for the phase meter (beats; NaN = none). */
    double getPhaseDifference() const      { return phaseDifference.load(); }
    void setPhaseDifference (double beats) { phaseDifference = beats; }

    //== Audio thread ============================================================
    void prepare (double deviceSampleRate, int maxBlockSize = 512);

    /** Writes numSamples of stereo audio (overwrites the buffers). */
    void render (float* left, float* right, int numSamples) noexcept;

private:
    void seekToSample (double sample);
    /** Seeks; when playing with quantize and a grid, keeps the current beat phase. */
    void jumpKeepingPhase (double targetSeconds, bool quantize);
    double previousBeat (double seconds) const;
    /** Wraps a position (track samples) into the loop if it went past its end. */
    double wrapIntoLoop (double samples, double in, double out) const noexcept;
    double currentSample() const;
    void publishPosition (double samplePosition, double samplesPerSecond) noexcept;
    void renderStretched (float* left, float* right, int numSamples, double normalSpeed, double factor, bool reset) noexcept;
    /** Reads n samples at `speed` from readPosition with Hermite interpolation. */
    void readResampled (float* left, float* right, int n, double speed) noexcept;

    juce::CriticalSection trackLock;
    LoadedTrack::Ptr track;
    bool loading = false;
    float downloadProgress = -1.0f;

    std::atomic<bool>   playing { false };
    std::atomic<bool>   previewing { false };
    std::atomic<bool>   scratching { false };
    std::atomic<double> position { 0.0 };      // in track samples
    std::atomic<double> pendingSeek { -1.0 };
    std::atomic<double> cuePoint { 0.0 };
    std::atomic<double> scratchTarget { 0.0 };
    std::atomic<double> nudge { 0.0 };
    std::atomic<double> tempo { 0.0 };
    std::atomic<double> tempoRange { 0.08 };
    std::atomic<double> deviceRate { 44100.0 };
    std::atomic<bool>   keyLock { true };
    std::atomic<int>    keyShift { 0 };
    std::atomic<bool>   sync { false };
    std::atomic<double> syncCorrection { 1.0 };
    std::atomic<double> phaseOffset { 0.0 };
    std::atomic<double> phaseDifference { std::numeric_limits<double>::quiet_NaN() };
    std::atomic<double> bpm { 0.0 }, firstBeat { -1.0 };
    std::atomic<double> trackRate { 44100.0 }, trackLength { 0.0 };

    Hotcues hotcues { -1, -1, -1, -1, -1, -1, -1, -1 };
    bool gridEditing = false;
    void setGridAnchor (double downbeatSeconds);
    /** Takes an edited grid and tells the app. */
    void applyGrid (const TempoMap&);
    // The grid as every thread reads it. The lock is only held to look a value up or to
    // swap the grid, never while memory is freed.
    void publishGrid();
    mutable juce::SpinLock gridLock;
    TempoMap grid;
    std::atomic<bool> variable { false };
    std::atomic<bool>   looping { false };
    std::atomic<double> loopIn { 0.0 }, loopOut { 0.0 }; // track samples
    std::atomic<double> loopBeats { 4.0 };

    // For getDisplayPositionSeconds()
    std::atomic<double> lastRenderTimeMs { 0.0 };
    std::atomic<double> lastSpeed { 0.0 }; // track samples per second

    double velocity = 0.0; // audio thread only: track samples per output sample

    // Stretcher state (audio thread only)
    struct Stretcher;
    std::unique_ptr<Stretcher> stretcher;
    static constexpr double maxStretchRatio = 4.0; // fastest input:output speed through the stretcher
    juce::AudioBuffer<float> stretchIn;
    double inputRemainder = 0.0; // fraction of an input sample carried to the next block
    bool stretching = false;
    double readPosition = 0.0;  // where the stretcher input is read from
    double audiblePosition = 0.0;
    double stretchLatency = 0.0;   // track samples between the stretcher input and what is heard
    int latencyBlocks = 0;
    static constexpr int latencyAveragingBlocks = 64;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Deck)
};

} // namespace bati
