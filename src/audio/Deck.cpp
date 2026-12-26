#include "audio/Deck.h"
#include "audio/PlaybackGate.h"

JUCE_BEGIN_IGNORE_WARNINGS_MSVC (4244 4305 4456)
#include <signalsmith-stretch/signalsmith-stretch.h>
JUCE_END_IGNORE_WARNINGS_MSVC

namespace bati
{

namespace
{
    /** Scratch: time constant for the audio to catch up with the mouse. */
    constexpr double scratchFollowSeconds = 0.015;
    /** Scratch: smoothing of speed changes, per sample. */
    constexpr double scratchInertia = 0.02;
    /** Scratch: maximum speed relative to normal playback. */
    constexpr double scratchMaxSpeed = 8.0;
    /** Display extrapolation is limited to this, in case audio stops. */
    constexpr double maxExtrapolationMs = 60.0;

    /** 4-point Hermite interpolation. */
    inline float hermite (float xm1, float x0, float x1, float x2, float t) noexcept
    {
        const auto c1 = 0.5f * (x1 - xm1);
        const auto c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
        const auto c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
        return ((c3 * t + c2) * t + c1) * t + x0;
    }
}

//== LoadedTrack =================================================================
void LoadedTrack::buildWaveform()
{
    const auto numBins = (int) ((length + samplesPerBin - 1) / samplesPerBin);
    peak.assign ((size_t) numBins, 0);
    rms.assign ((size_t) numBins, 0);
    low.assign ((size_t) numBins, 0);
    mid.assign ((size_t) numBins, 0);
    high.assign ((size_t) numBins, 0);

    const auto* left  = audio.getReadPointer (0);
    const auto* right = audio.getReadPointer (1);

    // Two 12 dB/octave crossovers split the mono signal into three bands.
    struct Crossover
    {
        Crossover (double frequency, double rate)
        {
            const auto g = (float) std::tan (juce::MathConstants<double>::pi * juce::jmin (frequency, rate * 0.45) / rate);
            const auto k = 1.41421356f;
            a1 = 1.0f / (1.0f + g * (g + k));
            a2 = g * a1;
            a3 = g * a2;
        }

        /** Returns the low-pass output; the rest (input - low) is the upper band. */
        float lowPass (float input) noexcept
        {
            const auto v3 = input - s2;
            const auto v1 = a1 * s1 + a2 * v3;
            const auto v2 = s2 + a2 * s1 + a3 * v3;
            s1 = 2.0f * v1 - s1;
            s2 = 2.0f * v2 - s2;
            return v2;
        }

        float a1, a2, a3, s1 = 0.0f, s2 = 0.0f;
    };

    Crossover lowSplit (200.0, sampleRate), highSplit (2500.0, sampleRate);

    for (int bin = 0; bin < numBins; ++bin)
    {
        const auto start = (juce::int64) bin * samplesPerBin;
        const auto end   = juce::jmin (start + samplesPerBin, length);

        float maxAbs = 0.0f, maxLow = 0.0f, maxMid = 0.0f, maxHigh = 0.0f;
        double sumSquares = 0.0;

        for (auto i = start; i < end; ++i)
        {
            const auto mono = 0.5f * (left[i] + right[i]);
            maxAbs = juce::jmax (maxAbs, std::abs (left[i]), std::abs (right[i]));
            sumSquares += (double) mono * mono;

            const auto lowBand = lowSplit.lowPass (mono);
            const auto upper = mono - lowBand;
            const auto midBand = highSplit.lowPass (upper);
            maxLow  = juce::jmax (maxLow, std::abs (lowBand));
            maxMid  = juce::jmax (maxMid, std::abs (midBand));
            maxHigh = juce::jmax (maxHigh, std::abs (upper - midBand));
        }

        // Music has much less level in the highs than in the lows: the weights bring
        // the three bands to a similar scale so each one can tint the waveform.
        const auto toByte = [] (float v) { return (juce::uint8) juce::jlimit (0, 255, juce::roundToInt (v * 255.0f)); };
        low[(size_t) bin]  = toByte (maxLow);
        mid[(size_t) bin]  = toByte (maxMid * 1.2f);
        high[(size_t) bin] = toByte (maxHigh * 1.9f);

        const auto count = juce::jmax ((juce::int64) 1, (juce::int64) (end - start));
        // Unscaled RMS stays well below the peak even on heavily mastered tracks, so the
        // bright (loud) part of the waveform keeps showing the track's dynamics.
        const auto loudness = std::sqrt (sumSquares / (double) count);

        peak[(size_t) bin] = (juce::uint8) juce::jlimit (0, 255, juce::roundToInt (maxAbs * 255.0f));
        rms[(size_t) bin]  = (juce::uint8) juce::jlimit (0, 255, juce::roundToInt (loudness * 255.0));
    }
}

//== Message thread ==============================================================
struct Deck::Stretcher
{
    signalsmith::stretch::SignalsmithStretch<float> engine;
};

Deck::Deck() = default;
Deck::~Deck() = default;

void Deck::setTrack (LoadedTrack::Ptr newTrack)
{
    looping = false;
    hotcues.fill (-1.0);

    if (newTrack != nullptr)
    {
        trackRate   = newTrack->sampleRate;
        trackLength = (double) newTrack->length;
        bpm         = newTrack->info.bpm;
        firstBeat   = newTrack->info.firstBeat;
    }

    playing    = false;
    previewing = false;
    scratching = false;
    nudge      = 0.0;
    cuePoint   = 0.0;

    LoadedTrack::Ptr old;
    {
        const juce::ScopedLock sl (trackLock);
        old = std::move (track);
        track = std::move (newTrack);
        position    = 0.0;
        pendingSeek = 0.0;
    }

    loading = false;
    downloadProgress = -1.0f;
    publishGrid();
    old = nullptr; // freed here, on the message thread, never on the audio thread
    sendChangeMessage();
}

void Deck::setLoading (bool isLoading)
{
    loading = isLoading;
    if (! isLoading)
        downloadProgress = -1.0f;
    sendChangeMessage();
}

void Deck::setDownloadProgress (float progress)
{
    downloadProgress = progress;
    sendChangeMessage();
}

void Deck::togglePlay()
{
    // The user's play (button, key, MIDI) is what the trial gate stops; internal
    // players (AlbumWall's, a handover) call setPlaying directly.
    if (! playing.load() && track != nullptr && ! PlaybackGate::request())
        return;

    setPlaying (! playing.load());
}

void Deck::setPlaying (bool shouldPlay)
{
    if (track == nullptr)
        shouldPlay = false;

    previewing = false;
    playing = shouldPlay;
    sendChangeMessage();
}

void Deck::cuePressed()
{
    if (track == nullptr)
        return;

    if (playing && ! previewing)
    {
        playing = false;
        seekToSample (cuePoint);
    }
    else
    {
        if (! PlaybackGate::request())
            return;

        cuePoint   = currentSample();
        previewing = true;
        playing    = true;
    }

    sendChangeMessage();
}

void Deck::cueReleased()
{
    if (! previewing)
        return;

    previewing = false;
    playing    = false;
    seekToSample (cuePoint);
    sendChangeMessage();
}

double Deck::getCuePointSeconds() const
{
    return track != nullptr ? cuePoint.load() / track->sampleRate : 0.0;
}

void Deck::seekToSeconds (double seconds)
{
    if (track != nullptr)
        seekToSample (seconds * track->sampleRate);
}

void Deck::seekToSample (double sample)
{
    const auto length = track != nullptr ? (double) track->length : 0.0;
    pendingSeek = juce::jlimit (0.0, juce::jmax (0.0, length - 1.0), sample);
}

double Deck::currentSample() const
{
    const auto pending = pendingSeek.load();
    return pending >= 0.0 ? pending : position.load();
}

double Deck::getPositionSeconds() const
{
    return track != nullptr ? currentSample() / track->sampleRate : 0.0;
}

double Deck::getLengthSeconds() const
{
    return track != nullptr ? track->getLengthSeconds() : 0.0;
}

double Deck::getDisplayPositionSeconds() const
{
    if (track == nullptr)
        return 0.0;

    if (pendingSeek.load() >= 0.0)
        return pendingSeek.load() / track->sampleRate;

    auto samples = position.load();

    if (playing || scratching)
    {
        const auto elapsedMs = juce::jlimit (0.0, maxExtrapolationMs,
                                             juce::Time::getMillisecondCounterHiRes() - lastRenderTimeMs.load());
        samples += lastSpeed.load() * elapsedMs * 0.001;
    }

    return juce::jlimit (0.0, track->getLengthSeconds(), samples / track->sampleRate);
}

void Deck::setNudge (double amount)
{
    nudge = amount;
}

void Deck::setTempo (double fraction)
{
    const auto range = tempoRange.load();
    tempo = juce::jlimit (-range, range, fraction);
    sendChangeMessage();
}

void Deck::setTempoRange (double range)
{
    tempoRange = range;
    setTempo (tempo.load());
}

void Deck::cycleTempoRange()
{
    const auto current = tempoRange.load();
    auto next = tempoRanges[0];

    for (size_t i = 0; i < std::size (tempoRanges); ++i)
        if (juce::approximatelyEqual (tempoRanges[i], current))
            next = tempoRanges[(i + 1) % std::size (tempoRanges)];

    setTempoRange (next);
}

void Deck::setKeyLock (bool shouldLock)
{
    keyLock = shouldLock;
    sendChangeMessage();
}

void Deck::setKeyShift (int semitones)
{
    keyShift = juce::jlimit (-12, 12, semitones);
    sendChangeMessage();
}

MusicalKey Deck::getEffectiveKey() const
{
    if (track == nullptr || ! track->info.key.isValid())
        return {};

    auto semitones = keyShift.load();

    if (! keyLock)
        semitones += juce::roundToInt (12.0 * std::log2 (1.0 + tempo.load()));

    return track->info.key.transposed (semitones);
}

void Deck::setSync (bool shouldSync)
{
    sync = shouldSync;
    phaseOffset = 0.0; // a fresh sync aligns the beats exactly
    if (! shouldSync)
        syncCorrection = 1.0;
    sendChangeMessage();
}

void Deck::setBeatInfo (double newBpm, double newFirstBeat, const TempoMap& map)
{
    bpm = newBpm;
    firstBeat = newFirstBeat;
    if (track != nullptr)
    {
        track->info.bpm = newBpm;
        track->info.firstBeat = newFirstBeat;
        track->info.tempoMap = map;
    }
    publishGrid();
    sendChangeMessage();
}

void Deck::publishGrid()
{
    auto next = track != nullptr && track->info.tempoMap.isVariable() ? track->info.tempoMap
                                                                      : TempoMap::fixed (bpm.load(), firstBeat.load());
    variable = next.isVariable();
    const juce::SpinLock::ScopedLockType sl (gridLock);
    std::swap (grid, next); // the old one is freed after the lock (reverse order of declaration)
}

double Deck::getBpmAt (double seconds) const noexcept
{
    const juce::SpinLock::ScopedLockType sl (gridLock);
    return grid.isEmpty() ? bpm.load() : grid.bpmAt (seconds);
}

double Deck::getBeatAt (double seconds) const noexcept
{
    const juce::SpinLock::ScopedLockType sl (gridLock);
    return grid.isEmpty() ? seconds * bpm.load() / 60.0 : grid.beatAt (seconds);
}

double Deck::getTimeOfBeat (double beat) const noexcept
{
    const juce::SpinLock::ScopedLockType sl (gridLock);
    return grid.isEmpty() ? beat * (bpm.load() > 0.0 ? 60.0 / bpm.load() : 0.5) : grid.timeOfBeat (beat);
}

double Deck::getTimeAfter (double seconds, double beats) const noexcept
{
    if (! hasVariableTempo())
        return seconds + beats * (bpm.load() > 0.0 ? 60.0 / bpm.load() : 0.5);
    return getTimeOfBeat (getBeatAt (seconds) + beats);
}

TempoMap Deck::getGrid() const
{
    const juce::SpinLock::ScopedLockType sl (gridLock);
    return grid;
}

double Deck::getAudiblePositionSeconds() const
{
    const auto pending = pendingSeek.load();
    return (pending >= 0.0 ? pending : position.load()) / trackRate.load();
}

void Deck::requestSeekSeconds (double seconds)
{
    pendingSeek = juce::jlimit (0.0, juce::jmax (0.0, trackLength.load() - 1.0), seconds * trackRate.load());
}

void Deck::startPlayingFromAudioThread (double seconds) noexcept
{
    requestSeekSeconds (seconds);
    previewing = false;
    playing = true;
}

//== Hotcues, loops, beatjump, grid =============================================
double Deck::nearestBeat (double seconds) const
{
    if (! hasBeatGrid())
        return seconds;

    return getTimeOfBeat (std::round (getBeatAt (seconds)));
}

double Deck::previousBeat (double seconds) const
{
    if (! hasBeatGrid())
        return seconds;

    // A tiny tolerance so a position exactly on a beat counts as that beat.
    return getTimeOfBeat (std::floor (getBeatAt (seconds) + 1.0e-6));
}

void Deck::jumpKeepingPhase (double target, bool quantize)
{
    if (playing && quantize && hasBeatGrid())
    {
        // Land at the same place within the beat as now, so the beats stay in time.
        const auto beat = getBeatAt (target);
        auto offset = getBeatAt (getPositionSeconds()) - beat;
        offset -= std::round (offset);
        target = getTimeOfBeat (beat + offset);
    }

    seekToSeconds (juce::jmax (0.0, target));
}

void Deck::setHotcues (const Hotcues& cues)
{
    hotcues = cues;
    sendChangeMessage();
}

void Deck::triggerHotcue (int slot, bool quantize)
{
    if (track == nullptr || ! juce::isPositiveAndBelow (slot, numHotcues))
        return;

    if (hotcues[(size_t) slot] < 0.0)
    {
        const auto now = getPositionSeconds();
        hotcues[(size_t) slot] = quantize ? nearestBeat (now) : now;

        if (onHotcuesChanged != nullptr)
            onHotcuesChanged();
    }
    else
    {
        const auto target = hotcues[(size_t) slot];

        // Jumping out of an active loop ends it.
        if (looping && (target < getLoopInSeconds() || target >= getLoopOutSeconds()))
            looping = false;

        jumpKeepingPhase (target, quantize);
    }

    sendChangeMessage();
}

void Deck::deleteHotcue (int slot)
{
    if (! juce::isPositiveAndBelow (slot, numHotcues) || hotcues[(size_t) slot] < 0.0)
        return;

    hotcues[(size_t) slot] = -1.0;

    if (onHotcuesChanged != nullptr)
        onHotcuesChanged();

    sendChangeMessage();
}

void Deck::halveLoop()
{
    loopBeats = juce::jmax (1.0 / 32.0, loopBeats.load() / 2.0);
    if (looping)
        loopOut = getTimeAfter (getLoopInSeconds(), loopBeats.load()) * trackRate.load();
    sendChangeMessage();
}

void Deck::doubleLoop()
{
    loopBeats = juce::jmin (32.0, loopBeats.load() * 2.0);
    if (looping)
        loopOut = getTimeAfter (getLoopInSeconds(), loopBeats.load()) * trackRate.load();
    sendChangeMessage();
}

void Deck::toggleAutoLoop (bool quantize)
{
    if (track == nullptr)
        return;

    if (looping)
    {
        looping = false;
    }
    else
    {
        // From the beat just played, so the loop starts in time without a jump.
        const auto now = getPositionSeconds();
        const auto start = quantize ? previousBeat (now) : now;
        loopIn  = start * trackRate.load();
        loopOut = getTimeAfter (start, loopBeats.load()) * trackRate.load();
        looping = true;
    }

    sendChangeMessage();
}

void Deck::setLoopIn (bool quantize)
{
    if (track == nullptr)
        return;

    const auto now = getPositionSeconds();
    loopIn = (quantize ? nearestBeat (now) : now) * trackRate.load();

    if (looping && loopOut.load() <= loopIn.load())
        looping = false;

    sendChangeMessage();
}

void Deck::setLoopOut (bool quantize)
{
    if (track == nullptr)
        return;

    const auto now = getPositionSeconds();
    const auto out = (quantize ? nearestBeat (now) : now) * trackRate.load();

    if (out > loopIn.load() + 0.01 * trackRate.load())
    {
        loopOut = out;
        loopBeats = hasVariableTempo() ? getBeatAt (getLoopOutSeconds()) - getBeatAt (getLoopInSeconds())
                                       : (out - loopIn.load()) / trackRate.load() / beatSeconds();
        looping = true;
    }

    sendChangeMessage();
}

void Deck::beatJump (int direction)
{
    if (track == nullptr)
        return;

    const auto beats = direction * loopBeats.load();
    const auto target = getTimeAfter (getPositionSeconds(), beats);

    if (looping)
    {
        const auto in = getTimeAfter (getLoopInSeconds(), beats), out = getTimeAfter (getLoopOutSeconds(), beats);
        loopIn  = in * trackRate.load();
        loopOut = out * trackRate.load();
    }

    seekToSeconds (juce::jmax (0.0, target));
    sendChangeMessage();
}

void Deck::setBeatHere()
{
    if (track == nullptr || bpm.load() <= 0.0)
        return;

    // With a variable tempo, only the stretch where the track is.
    if (hasVariableTempo())
    {
        applyGrid (getGrid().withBeatAt (getPositionSeconds()));
        return;
    }

    // Moves the grid by less than half a beat, so beat 1 of each bar stays where it was.
    const auto period = beatSeconds();
    const auto position = getPositionSeconds();
    const auto old = firstBeat.load();
    const auto anchor = old >= 0.0 ? position - std::round ((position - old) / period) * period : position;
    setGridAnchor (anchor);
}

void Deck::setBarHere()
{
    if (track == nullptr || bpm.load() <= 0.0)
        return;

    if (hasVariableTempo())
    {
        applyGrid (getGrid().withBeatAt (getPositionSeconds()).withDownbeatAt (getPositionSeconds()));
        return;
    }

    setGridAnchor (getPositionSeconds());
}

void Deck::addGridMarker()
{
    if (track != nullptr && hasBeatGrid())
        applyGrid (getGrid().withMarkerAt (getPositionSeconds()));
}

void Deck::removeGridMarker()
{
    if (track != nullptr && hasVariableTempo())
        applyGrid (getGrid().withoutMarkerNear (getPositionSeconds()));
}

void Deck::setFixedGrid()
{
    if (track == nullptr || ! hasVariableTempo())
        return;

    const auto now = getGrid();
    const auto average = now.averageBpm (getLengthSeconds());
    const auto beat = (juce::int64) std::llround (now.beatAt (getPositionSeconds()));
    // Back from the beat here to beat 1 of its bar, at the new tempo.
    const auto downbeat = now.timeOfBeat ((double) beat) - now.beatInBar (beat) * 60.0 / average;
    const auto bar = 4.0 * 60.0 / average;
    applyGrid (TempoMap::fixed (average, std::fmod (std::fmod (downbeat, bar) + bar, bar)));
}

void Deck::applyGrid (const TempoMap& edited)
{
    if (edited.isEmpty())
        return;

    auto info = track->info;
    info.setGrid (edited, getLengthSeconds());
    setBeatInfo (info.bpm, info.firstBeat, info.tempoMap);

    if (onGridChanged != nullptr)
        onGridChanged();
}

void Deck::setMarks (const PhraseMap& phrases, const VocalMap& vocals)
{
    if (track == nullptr)
        return;

    track->info.takeMarks (phrases, vocals);
    sendChangeMessage();
}

void Deck::editPhrases (const PhraseMap& phrases)
{
    if (track == nullptr || ! phrases.isEdited() || phrases == track->info.phrases)
        return;

    track->info.phrases = phrases;
    if (onPhrasesEdited != nullptr)
        onPhrasesEdited();
    sendChangeMessage();
}

void Deck::setGridAnchor (double downbeat)
{
    // Kept as the first downbeat, within one bar of the start.
    const auto bar = 4.0 * beatSeconds();
    const auto first = std::fmod (std::fmod (downbeat, bar) + bar, bar);
    firstBeat = first;
    track->info.firstBeat = first;
    publishGrid();

    if (onGridChanged != nullptr)
        onGridChanged();

    sendChangeMessage();
}

double Deck::wrapIntoLoop (double samples, double in, double out) const noexcept
{
    const auto length = out - in;
    if (length <= 1.0 || samples < out)
        return samples;
    return in + std::fmod (samples - in, length);
}

void Deck::startScratch()
{
    if (track == nullptr)
        return;

    scratchTarget = currentSample();
    scratching = true;
}

void Deck::setScratchTarget (double seconds)
{
    if (track != nullptr)
        scratchTarget = juce::jlimit (0.0, (double) track->length - 1.0, seconds * track->sampleRate);
}

void Deck::endScratch()
{
    scratching = false;
}

//== Audio thread ================================================================
void Deck::prepare (double deviceSampleRate, int maxBlockSize)
{
    deviceRate = deviceSampleRate;
    velocity = 0.0;
    stretching = false;

    stretcher = std::make_unique<Stretcher>();
    stretcher->engine.presetDefault (2, (float) deviceSampleRate);

    // Room for the start-up pre-roll and for a block at the fastest tempo.
    const auto preRoll = stretcher->engine.outputSeekLength ((float) maxStretchRatio);
    stretchIn.setSize (2, juce::jmax (preRoll, (int) std::ceil (juce::jmax (1024, maxBlockSize) * maxStretchRatio)) + 16);
}

void Deck::readResampled (float* left, float* right, int n, double speed) noexcept
{
    const auto maxIndex = (int) track->length + LoadedTrack::padding - 1;
    const auto* srcL = track->audio.getReadPointer (0);
    const auto* srcR = track->audio.getReadPointer (1);
    const auto at = [maxIndex] (const float* data, int k) { return data[juce::jlimit (0, maxIndex, k)]; };

    for (int i = 0; i < n; ++i)
    {
        if (readPosition >= (double) track->length)
        {
            left[i] = right[i] = 0.0f; // past the end: silence
        }
        else
        {
            const auto index = (int) readPosition;
            const auto frac  = (float) (readPosition - index);
            left[i]  = hermite (at (srcL, index - 1), at (srcL, index), at (srcL, index + 1), at (srcL, index + 2), frac);
            right[i] = hermite (at (srcR, index - 1), at (srcR, index), at (srcR, index + 1), at (srcR, index + 2), frac);
        }

        readPosition += speed;

        if (looping.load() && readPosition >= loopOut.load())
            readPosition = wrapIntoLoop (readPosition, loopIn.load(), loopOut.load());
    }
}

void Deck::renderStretched (float* left, float* right, int numSamples, double normalSpeed, double factor, bool reset) noexcept
{
    auto& engine = stretcher->engine;
    const auto locked = keyLock.load();
    const auto inputSpeed = locked ? normalSpeed : normalSpeed * factor; // track samples per input sample
    const auto ratio = juce::jlimit (1.0 / maxStretchRatio, maxStretchRatio, locked ? factor : 1.0); // input per output sample

    engine.setTransposeSemitones ((float) keyShift.load());

    if (reset || ! stretching)
    {
        // Start aligned: pre-roll from the current position, so the first output
        // sample is the current position.
        readPosition = audiblePosition;
        const auto preRoll = juce::jmin (engine.outputSeekLength ((float) ratio), stretchIn.getNumSamples());
        readResampled (stretchIn.getWritePointer (0), stretchIn.getWritePointer (1), preRoll, inputSpeed);
        engine.outputSeek (stretchIn.getArrayOfReadPointers(), preRoll);

        inputRemainder = 0.0;
        stretching = true;
        stretchLatency = 0.0;
        latencyBlocks = 0;
    }

    // The stretch rate is the ratio between the input and output lengths of each block.
    inputRemainder += numSamples * ratio;
    const auto inputSamples = juce::jmin ((int) inputRemainder, stretchIn.getNumSamples());
    inputRemainder -= inputSamples;

    readResampled (stretchIn.getWritePointer (0), stretchIn.getWritePointer (1), inputSamples, inputSpeed);
    float* outputs[] { left, right };
    engine.process (stretchIn.getArrayOfReadPointers(), inputSamples, outputs, numSamples);

    // What is heard advances smoothly with the playback speed. The stretcher applies
    // speed changes gradually and takes its input in chunks, so that sum slowly drifts
    // from the truth; the truth is the input it consumed minus its (fixed) delay.
    // The delay is averaged over the first blocks after a (re)start; afterwards the
    // smooth position is pulled gently (~1 s) towards the truth: no jumps, no drift.
    audiblePosition += numSamples * normalSpeed * factor;
    auto lead = readPosition - audiblePosition;

    if (looping.load())
    {
        // Input and heard position wrap at different moments: compare them modulo the loop.
        const auto in = loopIn.load(), out = loopOut.load(), length = out - in;
        audiblePosition = wrapIntoLoop (audiblePosition, in, out);
        lead = readPosition - audiblePosition;
        if (length > 1.0)
            while (std::abs (lead - stretchLatency) > length / 2) lead += lead < stretchLatency ? length : -length;
    }

    if (latencyBlocks < latencyAveragingBlocks)
    {
        stretchLatency += (lead - stretchLatency) / (double) (++latencyBlocks);
    }
    else
    {
        audiblePosition += 0.02 * (lead - stretchLatency);
    }
}

void Deck::publishPosition (double samplePosition, double samplesPerSecond) noexcept
{
    position = samplePosition;
    lastSpeed = samplesPerSecond;
    lastRenderTimeMs = juce::Time::getMillisecondCounterHiRes();
}

void Deck::render (float* left, float* right, int numSamples) noexcept
{
    juce::FloatVectorOperations::clear (left, numSamples);
    juce::FloatVectorOperations::clear (right, numSamples);

    const juce::ScopedTryLock sl (trackLock);

    if (! sl.isLocked() || track == nullptr)
        return;

    auto pos = position.load();
    auto seeked = false;

    if (const auto seek = pendingSeek.exchange (-1.0); seek >= 0.0)
    {
        pos = seek;
        seeked = true;
    }

    const auto isScratching = scratching.load();

    if (! playing && ! isScratching)
    {
        velocity = 0.0;
        stretching = false;
        publishPosition (pos, 0.0);
        return;
    }

    const auto rate        = deviceRate.load();
    const auto normalSpeed = track->sampleRate / rate; // track samples per output sample
    const auto factor      = (1.0 + tempo.load()) * (1.0 + nudge.load()) * syncCorrection.load();

    // Key Lock / Key Shift: through the stretcher (not while scratching).
    if (! isScratching && stretcher != nullptr && (keyLock.load() || keyShift.load() != 0))
    {
        if (! stretching || seeked)
            audiblePosition = pos;

        renderStretched (left, right, numSamples, normalSpeed, factor, seeked);

        if (audiblePosition >= (double) track->length - 1.0)
        {
            audiblePosition = (double) track->length - 1.0;
            playing = false;
            previewing = false;
            stretching = false;
            juce::FloatVectorOperations::clear (left, numSamples);
            juce::FloatVectorOperations::clear (right, numSamples);
        }

        publishPosition (audiblePosition, playing ? normalSpeed * factor * rate : 0.0);
        return;
    }

    stretching = false;
    const auto playSpeed   = playing ? normalSpeed * factor : 0.0;
    const auto target      = scratchTarget.load();
    const auto follow      = 1.0 / (scratchFollowSeconds * rate);
    const auto maxSpeed    = normalSpeed * scratchMaxSpeed;

    const auto lastSample = (double) track->length - 1.0;
    const auto maxIndex   = (int) track->length + LoadedTrack::padding - 1;
    const auto* srcL = track->audio.getReadPointer (0);
    const auto* srcR = track->audio.getReadPointer (1);

    auto vel = velocity;
    auto reachedEnd = false;

    for (int i = 0; i < numSamples; ++i)
    {
        if (isScratching)
        {
            const auto wanted = juce::jlimit (-maxSpeed, maxSpeed, (target - pos) * follow);
            vel += (wanted - vel) * scratchInertia;
        }
        else
        {
            vel = playSpeed;
        }

        if (pos >= lastSample && vel > 0.0)
        {
            pos = lastSample;
            reachedEnd = ! isScratching;
            break;
        }

        if (pos < 0.0)
        {
            pos = 0.0;
            vel = juce::jmax (0.0, vel);
        }

        const auto index = (int) pos;
        const auto frac  = (float) (pos - index);
        const auto at = [maxIndex] (const float* data, int k) { return data[juce::jlimit (0, maxIndex, k)]; };

        left[i]  = hermite (at (srcL, index - 1), at (srcL, index), at (srcL, index + 1), at (srcL, index + 2), frac);
        right[i] = hermite (at (srcR, index - 1), at (srcR, index), at (srcR, index + 1), at (srcR, index + 2), frac);

        pos += vel;

        if (! isScratching && vel > 0.0 && looping.load() && pos >= loopOut.load())
            pos = wrapIntoLoop (pos, loopIn.load(), loopOut.load());
    }

    velocity = vel;

    if (reachedEnd)
    {
        playing = false;
        previewing = false;
        velocity = 0.0;
    }

    publishPosition (pos, reachedEnd ? 0.0 : vel * rate);
}

} // namespace bati
