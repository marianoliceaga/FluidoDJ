#include "audio/AudioEngine.h"

#include "app/Settings.h"
#include "audio/Sync.h"
#include "audio/TrackRepair.h"
#include "library/TagReader.h"

namespace bati
{

namespace
{
    const juce::StringArray supportedExtensions { ".mp3", ".wav", ".aif", ".aiff", ".flac" };

}

std::pair<float, float> AudioEngine::crossfaderGains (float position) noexcept
{
    // Constant-power curve.
    const auto t = (juce::jlimit (-1.0f, 1.0f, position) + 1.0f) * 0.5f;
    const auto angle = t * juce::MathConstants<float>::halfPi;
    return { std::cos (angle), std::sin (angle) };
}

bool AudioEngine::isAudibleOnMaster (int deckIndex) const
{
    constexpr float threshold = 0.01f; // -40 dB

    const auto [a, b] = crossfaderGains (master.crossfader);
    const auto gain = ChannelStrip::faderToGain (strips[(size_t) deckIndex].params.volume)
                    * (deckIndex == 0 ? a : b)
                    * ChannelStrip::faderToGain (master.masterVolume);
    return gain > threshold;
}

AudioEngine::AudioEngine (Settings& s)
    : settings (s)
{
    formatManager.registerBasicFormats();

    for (auto& g : deckHandover)
        g = 1.0f;

    // FX units: deck A starts in FX 1 and deck B in FX 2, like the old per-deck FX.
    fxOne.setSource (fxUnits[0]);
    fxTwo.setSource (fxUnits[1]);
    fxBothOne.setSource (fxUnits[0]);
    fxBothTwo.setSource (fxUnits[1]);
    fxBothOne.setPlaysRiser (false);
    fxBothTwo.setPlaysRiser (false);
    fxAssign[fxDeckA][0] = true;
    fxAssign[fxDeckB][1] = true;
    for (auto& c : fxTempoChannel)
        c = -1;

    masterPair = settings.getMasterOutputPair();
    cuePair    = settings.getCueOutputPair();
}

AudioEngine::~AudioEngine()
{
    deviceManager.removeChangeListener (this);
    deviceManager.removeAudioCallback (this);
    deviceManager.closeAudioDevice();
    loaderPool.removeAllJobs (true, 5000);
    stopRepairs = true;
    repairPool.removeAllJobs (true, 10000);
}

void AudioEngine::loadSamplerSettings()
{
    sampler.volume = settings.getSamplerVolume();

    for (int slot = 0; slot < Sampler::numSlots; ++slot)
    {
        const auto file = settings.getSamplerFile (slot);
        auto sound = file.existsAsFile() ? Sampler::load (formatManager, file) : nullptr;
        const auto current = sampler.getSound (slot);

        if (sound != nullptr)
            sampler.setSound (slot, sound);
        else if (current == nullptr || current->file != juce::File())
            sampler.setSound (slot, Sampler::makeBuiltIn (slot));
    }
}

void AudioEngine::start()
{
    loadSamplerSettings();

    constexpr int outputsWanted = 4;

    const auto savedState = settings.getAudioDeviceState();
    const auto error = deviceManager.initialise (0, outputsWanted, savedState.get(), true);

    if (savedState == nullptr || error.isNotEmpty() || deviceManager.getCurrentAudioDevice() == nullptr)
        openPreferredAsioDevice (outputsWanted);

    deviceManager.addAudioCallback (this);
    deviceManager.addChangeListener (this);
    changeListenerCallback (&deviceManager); // remember the device chosen on first run
}

bool AudioEngine::openPreferredAsioDevice (int outputsWanted)
{
    juce::AudioIODeviceType* asio = nullptr;

    for (auto* type : deviceManager.getAvailableDeviceTypes())
        if (type->getTypeName() == "ASIO")
            asio = type;

    if (asio == nullptr)
        return false;

    asio->scanForDevices();
    const auto names = asio->getDeviceNames();

    if (names.isEmpty())
        return false;

    const auto previousType  = deviceManager.getCurrentAudioDeviceType();
    const auto previousSetup = deviceManager.getAudioDeviceSetup();

    deviceManager.setCurrentAudioDeviceType ("ASIO", false);

    const auto tryOpen = [this, outputsWanted] (const juce::String& name)
    {
        juce::AudioDeviceManager::AudioDeviceSetup setup;
        setup.outputDeviceName = name;
        setup.useDefaultInputChannels  = false;
        setup.useDefaultOutputChannels = false;
        setup.outputChannels.setRange (0, outputsWanted, true);

        if (deviceManager.setAudioDeviceSetup (setup, true).isNotEmpty())
            return 0;

        auto* device = deviceManager.getCurrentAudioDevice();
        return device != nullptr ? device->getActiveOutputChannels().countNumberOfSetBits() : 0;
    };

    // Several ASIO drivers may be installed for hardware that is not connected:
    // take the first that opens with enough outputs for master + headphones.
    juce::String fallback;

    for (const auto& name : names)
    {
        const auto outputs = tryOpen (name);

        if (outputs >= outputsWanted)
            return true;

        if (outputs > 0 && fallback.isEmpty())
            fallback = name;
    }

    if (fallback.isNotEmpty() && tryOpen (fallback) > 0)
        return true;

    deviceManager.setCurrentAudioDeviceType (previousType, false);
    deviceManager.setAudioDeviceSetup (previousSetup, true);
    return false;
}

void AudioEngine::changeListenerCallback (juce::ChangeBroadcaster*)
{
    if (auto state = deviceManager.createStateXml())
        settings.setAudioDeviceState (*state);
}

//== Loading =====================================================================
juce::String AudioEngine::getSupportedWildcard()
{
    juce::StringArray patterns;
    for (const auto& extension : supportedExtensions)
        patterns.add ("*" + extension);
    return patterns.joinIntoString (";");
}

bool AudioEngine::canLoad (const juce::File& file) const
{
    return file.existsAsFile() && supportedExtensions.contains (file.getFileExtension(), true);
}

LoadedTrack::Ptr AudioEngine::decode (juce::AudioFormatManager& formats, const juce::File& file, const TrackInfo* info)
{
    // A repaired copy (see TrackRepair) stands in for a damaged original.
    auto reader = TrackRepair::openReader (formats, file);

    if (reader == nullptr || reader->lengthInSamples <= 0 || reader->sampleRate <= 0)
        return nullptr;

    if (reader->lengthInSamples > std::numeric_limits<int>::max() - LoadedTrack::padding)
        return nullptr;

    LoadedTrack::Ptr track = new LoadedTrack();
    track->file       = file;
    track->sampleRate = reader->sampleRate;
    track->length     = reader->lengthInSamples;

    const auto length = (int) track->length;
    track->audio.setSize (2, length + LoadedTrack::padding);
    track->audio.clear();

    // Mono files are copied to both channels by the reader.
    if (! reader->read (&track->audio, 0, length, 0, true, true))
        return nullptr;

    track->buildWaveform();

    track->info = info != nullptr ? *info : TagReader::read (file);
    track->info.file = file;
    track->info.duration = track->getLengthSeconds();

    return track;
}

bool AudioEngine::canLoadOnto (int deckIndex) const
{
    return juce::isPositiveAndBelow (deckIndex, numDecks) && ! decks[(size_t) deckIndex].isPlaying();
}

bool AudioEngine::acceptsLoad (int deckIndex)
{
    if (canLoadOnto (deckIndex))
        return true;

    if (juce::isPositiveAndBelow (deckIndex, numDecks) && onLoadRefused != nullptr)
        onLoadRefused (deckIndex);

    return false;
}

bool AudioEngine::loadTrack (int deckIndex, const juce::File& file)
{
    return startLoad (deckIndex, file, std::nullopt);
}

bool AudioEngine::loadTrack (int deckIndex, const juce::File& file, const TrackInfo& info)
{
    return startLoad (deckIndex, file, info);
}

bool AudioEngine::startLoad (int deckIndex, const juce::File& file, std::optional<TrackInfo> info)
{
    if (! juce::isPositiveAndBelow (deckIndex, numDecks))
        return false;

    if (! canLoad (file))
    {
        if (onLoadFailed != nullptr)
            onLoadFailed (deckIndex, file);
        return false;
    }

    if (! acceptsLoad (deckIndex))
        return false;

    if (onLoadStarted != nullptr)
        onLoadStarted (deckIndex);

    auto& deck = getDeck (deckIndex);
    deck.setPlaying (false);
    deck.setLoading (true);

    juce::WeakReference<AudioEngine> weakThis (this);

    loaderPool.addJob ([weakThis, deckIndex, file, info = std::move (info), &formats = formatManager]
    {
        auto track = decode (formats, file, info ? &*info : nullptr);

        juce::MessageManager::callAsync ([weakThis, deckIndex, track, file, streamed = info.has_value()]
        {
            if (auto* engine = weakThis.get())
            {
                auto& target = engine->getDeck (deckIndex);

                if (track != nullptr && target.isPlaying())
                {
                    // Play was pressed on the old track while this one decoded:
                    // the playing deck keeps what it plays.
                    target.setLoading (false);
                    if (engine->onLoadRefused != nullptr)
                        engine->onLoadRefused (deckIndex);
                }
                else if (track != nullptr)
                {
                    target.setTrack (track);
                    if (engine->onTrackLoaded != nullptr)
                        engine->onTrackLoaded (deckIndex);
                }
                else
                {
                    target.setLoading (false);

                    // Streamed downloads are temporary: only local files get a repaired copy.
                    if (! streamed)
                        engine->startRepair (file);

                    if (engine->onLoadFailed != nullptr)
                        engine->onLoadFailed (deckIndex, file);
                }
            }
        });
    });

    return true;
}

bool AudioEngine::isRepairing (const juce::File& file) const
{
    return repairing.contains (file.getFullPathName());
}

bool AudioEngine::couldNotRepair (const juce::File& file) const
{
    return unrepairable.contains (file.getFullPathName());
}

void AudioEngine::startRepair (const juce::File& file)
{
    const auto path = file.getFullPathName();

    if (! canLoad (file) || repairing.contains (path) || unrepairable.contains (path))
        return;

    repairing.add (path);
    juce::WeakReference<AudioEngine> weakThis (this);

    repairPool.addJob ([weakThis, file, &formats = formatManager, &stop = stopRepairs]
    {
        const auto result = TrackRepair::repair (formats, file, &stop);

        if (result.ok)
            DBG ("Repaired " + file.getFullPathName() + " (" + result.method + ")");

        juce::MessageManager::callAsync ([weakThis, file, ok = result.ok]
        {
            if (auto* engine = weakThis.get())
            {
                engine->repairing.removeString (file.getFullPathName());
                if (! ok)
                    engine->unrepairable.addIfNotAlreadyThere (file.getFullPathName());

                if (engine->onRepairFinished != nullptr)
                    engine->onRepairFinished (file, ok);
            }
        });
    });
}

void AudioEngine::updateTrackInfo (const juce::File& file, double bpm, const MusicalKey& key, double firstBeat,
                                   const TempoMap& map)
{
    for (auto& deck : decks)
    {
        if (auto track = deck.getTrack(); track != nullptr && track->file == file)
        {
            if (bpm > 0.0)        track->info.bpm = bpm;
            if (key.isValid())    track->info.key = key;
            // The map belongs to the grid it came with.
            const auto grid = firstBeat >= 0.0;
            deck.setBeatInfo (track->info.bpm, grid ? firstBeat : track->info.firstBeat, TempoMap (grid ? map : track->info.tempoMap));
        }
    }
}

void AudioEngine::updateTrackMarks (const juce::File& file, const PhraseMap& phrases, const VocalMap& vocals)
{
    for (auto& deck : decks)
        if (auto track = deck.getTrack(); track != nullptr && track->file == file)
            deck.setMarks (phrases, vocals);
}

//== Routing =====================================================================
juce::StringArray AudioEngine::getOutputPairNames() const
{
    juce::StringArray pairs;

    if (auto* device = deviceManager.getCurrentAudioDevice())
    {
        const auto names  = device->getOutputChannelNames();
        const auto active = device->getActiveOutputChannels();

        juce::StringArray activeNames;
        for (int i = 0; i < names.size(); ++i)
            if (active[i])
                activeNames.add (names[i]);

        for (int i = 0; i < activeNames.size(); i += 2)
            pairs.add (i + 1 < activeNames.size() ? activeNames[i] + " + " + activeNames[i + 1]
                                                  : activeNames[i]);
    }

    return pairs;
}

void AudioEngine::setRouting (int newMasterPair, int newCuePair)
{
    masterPair = newMasterPair;
    cuePair    = newCuePair;
    settings.setOutputPairs (newMasterPair, newCuePair);
}

//== FX units (audio thread) ======================================================
AudioEngine::BeatClock AudioEngine::beatClockOf (const Deck& deck) noexcept
{
    BeatClock clock;
    const auto position = deck.getPositionSeconds();
    const auto bpm = deck.getBpmAt (position);

    if (bpm > 0.0)
    {
        const auto speed = juce::jmax (0.05, 1.0 + deck.getTempo());
        clock.secondsPerBeat = 60.0 / (bpm * speed);
        clock.beat = deck.getBeatAt (position);
        clock.known = true;
    }

    return clock;
}

void AudioEngine::routeToFx (int channel, const float* left, const float* right, int numSamples) noexcept
{
    auto level = 0.0f;
    for (int i = 0; i < numSamples; ++i)
        level += left[i] * left[i] + right[i] * right[i];
    fxLevel[(size_t) channel] = level;

    if (channel == fxAlbumWall)
    {
        fxPlaying[(size_t) channel] = false;
        for (int v = 0; v < AlbumWallChannel::numVoices; ++v)
            if (albumWall.getDeck (v).isPlaying() && albumWall.getGain (v) > 0.0)
                fxPlaying[(size_t) channel] = true;
    }
    else
    {
        fxPlaying[(size_t) channel] = decks[(size_t) channel].isPlaying();
    }

    const auto one = fxAssign[(size_t) channel][0].load();
    const auto two = fxAssign[(size_t) channel][1].load();
    auto& bus = one && two ? fxBuses[fxPathBoth]
              : one        ? fxBuses[fxPathOne]
              : two        ? fxBuses[fxPathTwo]
                           : masterBus;

    bus.addFrom (0, 0, left, numSamples);
    bus.addFrom (1, 0, right, numSamples);
}

AudioEngine::BeatClock AudioEngine::fxClock (int unit, const float* levels) noexcept
{
    auto& last = lastFxClock[(size_t) unit];

    auto clockOf = [this] (int channel) -> BeatClock
    {
        if (channel != fxAlbumWall)
            return beatClockOf (decks[(size_t) channel]);

        // AlbumWall: the louder of its two players that plays.
        int best = -1;
        for (int v = 0; v < AlbumWallChannel::numVoices; ++v)
            if (albumWall.getDeck (v).isPlaying() && (best < 0 || albumWall.getGain (v) > albumWall.getGain (best)))
                best = v;
        return best >= 0 ? beatClockOf (albumWall.getDeck (best)) : BeatClock {};
    };

    // The sync master leads...
    if (const auto m = masterDeck.load(); m >= 0 && m < numDecks)
    {
        if (const auto clock = clockOf (m); clock.known)
        {
            fxTempoChannel[(size_t) unit] = m;
            return last = clock;
        }
    }

    // ...or else the louder assigned channel that plays.
    int best = -1;
    BeatClock bestClock;
    for (int c = 0; c < numFxChannels; ++c)
    {
        if (! fxAssign[(size_t) c][(size_t) unit].load() || ! fxPlaying[(size_t) c])
            continue;

        if (const auto clock = clockOf (c); clock.known && (best < 0 || levels[c] > levels[best]))
        {
            best = c;
            bestClock = clock;
        }
    }

    fxTempoChannel[(size_t) unit] = best;
    if (best >= 0)
        last = bestClock;
    return last;
}

void AudioEngine::processFx (int numSamples) noexcept
{
    const auto clockOne = fxClock (0, fxLevel.data());
    const auto clockTwo = fxClock (1, fxLevel.data());

    auto run = [numSamples] (DeckFx& f, juce::AudioBuffer<float>& bus, const BeatClock& clock)
    {
        f.process (bus.getWritePointer (0), bus.getWritePointer (1), numSamples, clock.secondsPerBeat, clock.beat);
    };

    // Processed even with nothing assigned, so that echo and reverb tails ring out.
    run (fxOne, fxBuses[fxPathOne], clockOne);
    run (fxTwo, fxBuses[fxPathTwo], clockTwo);
    run (fxBothOne, fxBuses[fxPathBoth], clockOne);
    run (fxBothTwo, fxBuses[fxPathBoth], clockTwo);
    ++fxBlocks;

    for (auto& bus : fxBuses)
    {
        masterBus.addFrom (0, 0, bus, 0, 0, numSamples);
        masterBus.addFrom (1, 0, bus, 1, 0, numSamples);
    }
}

void AudioEngine::setFxType (int unit, int type)
{
    auto& params = getFxUnit (unit);

    if (DeckFx::isTransition (type) && params.type.load() != type)
        params.on = false;

    params.type = type;
}

void AudioEngine::finishFx()
{
    // A channel is silent in the effect until it is really paused, a few blocks after asking.
    constexpr juce::uint32 blocksToPause = 8;

    for (int u = 0; u < numFxUnits; ++u)
    {
        auto& pausedAt = fxPausedAt[(size_t) u];
        auto& params = fxUnits[(size_t) u];

        if (! params.on.load() || ! (u == 0 ? fxOne : fxTwo).hasFinished())
        {
            pausedAt.reset();
            continue;
        }

        if (! pausedAt.has_value())
        {
            if (DeckFx::pausesAtEnd (params.type.load()))
            {
                for (int d = 0; d < numDecks; ++d)
                    if (isFxAssigned (d, u) && decks[(size_t) d].isPlaying())
                        decks[(size_t) d].setPlaying (false);

                if (isFxAssigned (fxAlbumWall, u) && onPauseAlbumWall != nullptr)
                    onPauseAlbumWall();
            }

            pausedAt = fxBlocks.load();
        }
        else if (fxBlocks.load() - *pausedAt >= blocksToPause)
        {
            params.on = false;
            pausedAt.reset();
        }
    }
}

//== Audio thread ================================================================
void AudioEngine::audioDeviceAboutToStart (juce::AudioIODevice* device)
{
    const auto sampleRate = device->getCurrentSampleRate();
    currentSampleRate = sampleRate;

    for (int i = 0; i < numDecks; ++i)
    {
        decks[(size_t) i].prepare (sampleRate, blockSize);
        strips[(size_t) i].prepare (sampleRate, blockSize);
        deckBuffers[i].setSize (2, blockSize);
        deckOutGain[i].reset (sampleRate, 0.02);
    }

    for (auto* f : { &fxOne, &fxTwo, &fxBothOne, &fxBothTwo })
        f->prepare (sampleRate, blockSize);
    for (auto& bus : fxBuses)
        bus.setSize (2, blockSize);

    albumWall.prepare (sampleRate, blockSize);
    sampler.prepare (sampleRate);
    albumWallStrip.prepare (sampleRate, blockSize);
    albumWallBuffer.setSize (2, blockSize);
    albumWallOutGain.reset (sampleRate, 0.02);

    masterBus.setSize (2, blockSize);
    cueBus.setSize (2, blockSize);

    for (auto* smoothed : { &masterGain, &cueMixValue, &phonesGain })
        smoothed->reset (sampleRate, 0.02);
}

void AudioEngine::audioDeviceStopped()
{
}

void AudioEngine::audioDeviceIOCallbackWithContext (const float* const*, int,
                                                    float* const* outputChannelData, int numOutputChannels,
                                                    int numSamples,
                                                    const juce::AudioIODeviceCallbackContext&)
{
    juce::ScopedNoDenormals noDenormals;

    // Process in chunks so scratch buffers never need to grow on the audio thread.
    float* chunk[64] {};
    const auto numOutputs = juce::jmin (numOutputChannels, (int) std::size (chunk));

    for (int offset = 0; offset < numSamples; offset += blockSize)
    {
        const auto n = juce::jmin (blockSize, numSamples - offset);

        for (int ch = 0; ch < numOutputs; ++ch)
            chunk[ch] = outputChannelData[ch] != nullptr ? outputChannelData[ch] + offset : nullptr;

        processBlock (chunk, numOutputs, n);
    }
}

void AudioEngine::processBlock (float* const* outputs, int numOutputs, int numSamples) noexcept
{
    for (int ch = 0; ch < numOutputs; ++ch)
        if (outputs[ch] != nullptr)
            juce::FloatVectorOperations::clear (outputs[ch], numSamples);

    masterBus.clear (0, numSamples);
    cueBus.clear (0, numSamples);

    for (auto& bus : fxBuses)
        bus.clear (0, numSamples);

    updateSync();

    if (handoverState.load() == 1)
        beginHandover();

    const auto handing = handoverState.load() == 2 ? handoverDeck.load() : -1;

    const auto [xfA, xfB] = crossfaderGains (master.crossfader);
    const float crossfade[] { xfA, xfB };

    for (int d = 0; d < numDecks; ++d)
    {
        auto& buffer = deckBuffers[d];
        auto* left  = buffer.getWritePointer (0);
        auto* right = buffer.getWritePointer (1);

        decks[(size_t) d].render (left, right, numSamples);

        auto& strip = strips[(size_t) d];
        strip.process (left, right, numSamples);

        // Headphone cue is pre-fader.
        if (strip.params.cue)
        {
            cueBus.addFrom (0, 0, left, numSamples);
            cueBus.addFrom (1, 0, right, numSamples);
        }

        auto& outGain = deckOutGain[d];
        outGain.setTargetValue (ChannelStrip::faderToGain (strip.params.volume) * crossfade[d]);
        const auto hand = deckHandover[(size_t) d].load();

        for (int i = 0; i < numSamples; ++i)
        {
            const auto g = outGain.getNextValue() * (d == handing ? handoverGainAt (i) : hand);
            left[i]  *= g;
            right[i] *= g;
        }

        updatePeak ((Meter) d, left, right, numSamples);
        routeToFx (d, left, right, numSamples);
    }

    // AlbumWall's channel: its own strip and fader; through the crossfader only when assigned.
    {
        auto* left  = albumWallBuffer.getWritePointer (0);
        auto* right = albumWallBuffer.getWritePointer (1);
        albumWall.render (left, right, numSamples);
        albumWallStrip.process (left, right, numSamples);

        if (albumWallStrip.params.cue)
        {
            cueBus.addFrom (0, 0, left, numSamples);
            cueBus.addFrom (1, 0, right, numSamples);
        }

        const auto assign = (Assign) albumWallAssign.load();
        const auto side = assign == Assign::a ? xfA : assign == Assign::b ? xfB : 1.0f;
        albumWallOutGain.setTargetValue (ChannelStrip::faderToGain (albumWallStrip.params.volume) * side);

        for (int i = 0; i < numSamples; ++i)
        {
            const auto g = albumWallOutGain.getNextValue();
            left[i]  *= g;
            right[i] *= g;
        }

        updatePeak (meterAlbumWall, left, right, numSamples);
        routeToFx (fxAlbumWall, left, right, numSamples);
    }

    // The FX units, after the faders.
    processFx (numSamples);

    // Sampler pads, straight to the master.
    sampler.render (masterBus.getWritePointer (0), masterBus.getWritePointer (1), numSamples);

    if (handing >= 0)
    {
        handoverElapsed += numSamples;
        if (handoverElapsed >= handoverLatency + handoverFade)
        {
            deckHandover[(size_t) handing] = handoverDirection.load() == (int) Handover::toDeck ? 1.0f : 0.0f;
            handoverState = 0;
        }
    }

    masterGain.setTargetValue (ChannelStrip::faderToGain (master.masterVolume));
    cueMixValue.setTargetValue (master.cueMix);
    phonesGain.setTargetValue (ChannelStrip::faderToGain (master.phonesVolume));

    auto* masterL = masterBus.getWritePointer (0);
    auto* masterR = masterBus.getWritePointer (1);
    auto* cueL    = cueBus.getWritePointer (0);
    auto* cueR    = cueBus.getWritePointer (1);

    for (int i = 0; i < numSamples; ++i)
    {
        const auto g = masterGain.getNextValue();
        masterL[i] *= g;
        masterR[i] *= g;

        const auto mix    = cueMixValue.getNextValue();
        const auto phones = phonesGain.getNextValue();
        cueL[i] = (cueL[i] * (1.0f - mix) + masterL[i] * mix) * phones;
        cueR[i] = (cueR[i] * (1.0f - mix) + masterR[i] * mix) * phones;
    }

    updatePeak (meterMaster, masterL, masterR, numSamples);
    recorder.push (masterL, masterR, numSamples);

    const auto writePair = [&] (int pair, const float* left, const float* right)
    {
        if (pair < 0)
            return;

        const auto first = pair * 2;

        if (first < numOutputs && outputs[first] != nullptr)
            juce::FloatVectorOperations::copy (outputs[first], left, numSamples);

        if (first + 1 < numOutputs && outputs[first + 1] != nullptr)
            juce::FloatVectorOperations::copy (outputs[first + 1], right, numSamples);
    };

    const auto masterOut = masterPair.load();
    const auto cueOut    = cuePair.load();

    writePair (masterOut, masterL, masterR);

    if (cueOut != masterOut)
        writePair (cueOut, cueL, cueR);
}

//== Handover ====================================================================
void AudioEngine::startHandover (Handover direction, int deckIndex, int voice)
{
    handoverDirection = (int) direction;
    handoverDeck = juce::jlimit (0, numDecks - 1, deckIndex);
    handoverVoice = juce::jlimit (0, AlbumWallChannel::numVoices - 1, voice);
    handoverState = 1;
}

void AudioEngine::beginHandover() noexcept
{
    const auto toDeck = handoverDirection.load() == (int) Handover::toDeck;
    auto& deck = decks[(size_t) handoverDeck.load()];
    auto& voice = albumWall.getDeck (handoverVoice.load());
    const auto rate = currentSampleRate.load();

    handoverLatency = albumWall.getLatency();
    handoverFade = juce::jmax (1, (int) std::lround (handoverFadeSec * rate));
    handoverElapsed = 0;
    // Played at their own speed both sides give the very same audio; time-stretched, not.
    handoverCurved = ! juce::exactlyEqual (deck.getTempo(), 0.0) || ! juce::exactlyEqual (voice.getTempo(), 0.0)
                  || deck.getKeyShift() != 0;

    // AlbumWall's channel is heard `latency` samples late (Normalizar's lookahead): the deck
    // plays that much behind it, and its side of the crossfade starts that much later.
    if (toDeck)
    {
        const auto lead = handoverLatency / rate * (1.0 + voice.getTempo());
        deck.startPlayingFromAudioThread (juce::jmax (0.0, voice.getAudiblePositionSeconds() - lead));
    }
    else
    {
        const auto lead = handoverLatency / rate * (1.0 + deck.getTempo());
        voice.requestSeekSeconds (deck.getAudiblePositionSeconds() + lead);
    }

    albumWall.handoverRamp (handoverVoice.load(), toDeck ? 0.0 : 1.0, handoverFade, handoverCurved);
    handoverState = 2;
}

float AudioEngine::handoverGainAt (int sample) const noexcept
{
    const auto p = (double) (handoverElapsed + sample - handoverLatency) / handoverFade;
    return (float) AlbumWallChannel::handoverShape (p, handoverDirection.load() == (int) Handover::toDeck, handoverCurved);
}

//== Sync ========================================================================
void AudioEngine::setMasterDeck (int deckIndex)
{
    masterDeck = deckIndex;

    // The master deck does not follow anyone.
    if (juce::isPositiveAndBelow (deckIndex, numDecks))
        decks[(size_t) deckIndex].setSync (false);

    for (auto& deck : decks)
        deck.sendChangeMessage();
}

void AudioEngine::setSync (int deckIndex, bool shouldSync)
{
    auto& deck = decks[(size_t) deckIndex];
    deck.setSync (shouldSync);

    if (! shouldSync)
        return;

    // Pressing SYNC means "follow the other deck": it becomes the master (and stops
    // following anyone itself), whether it is playing or not.
    const auto other = 1 - deckIndex;
    if (decks[(size_t) other].hasTrack())
    {
        masterDeck = other;
        decks[(size_t) other].setSync (false);
    }

    snapRequested[(size_t) deckIndex] = true;

    for (auto& d : decks)
        d.sendChangeMessage();
}

void AudioEngine::keySync (int deckIndex)
{
    auto& deck = decks[(size_t) deckIndex];
    const auto own = deck.getTrack();
    const auto target = decks[(size_t) (1 - deckIndex)].getEffectiveKey();

    if (own == nullptr || ! own->info.key.isValid() || ! target.isValid())
        return;

    // Pitch already moved by the tempo when Key Lock is off.
    const auto tempoSemitones = deck.isKeyLocked() ? 0 : juce::roundToInt (12.0 * std::log2 (1.0 + deck.getTempo()));

    for (int distance = 0; distance <= 6; ++distance)
        for (auto shift : { distance, -distance })
            if (own->info.key.transposed (shift + tempoSemitones).isCompatibleWith (target))
            {
                deck.setKeyShift (shift);
                return;
            }
}

void AudioEngine::updateSync() noexcept
{
    // Automatic master: a deck playing alone, or the playing one when the master stops.
    const auto current = masterDeck.load();
    const auto playingA = decks[0].isPlaying(), playingB = decks[1].isPlaying();

    // A synced deck never becomes master on its own: it keeps following the other.
    if (current < 0 || ! decks[(size_t) current].isPlaying())
    {
        if (playingA != playingB)
        {
            const auto candidate = playingA ? 0 : 1;
            if (! decks[(size_t) candidate].isSynced())
                masterDeck = candidate;
        }
    }

    const auto m = masterDeck.load();

    for (int d = 0; d < numDecks; ++d)
    {
        auto& follower = decks[(size_t) d];
        const auto startedPlaying = follower.isPlaying() && ! wasPlaying[(size_t) d];
        wasPlaying[(size_t) d] = follower.isPlaying();

        // Phase meter: how far this deck's beats are from the master's (also without sync).
        const auto other = m >= 0 && m != d ? m : 1 - d;
        auto& reference = decks[(size_t) other];
        const auto canCompare = follower.isPlaying() && reference.isPlaying()
                             && follower.hasBeatGrid() && reference.hasBeatGrid() && d != m;

        const auto rawError = canCompare
            ? Sync::phaseError (reference.getBeatAt (reference.getAudiblePositionSeconds()),
                                follower.getBeatAt (follower.getAudiblePositionSeconds()))
            : std::numeric_limits<double>::quiet_NaN();

        follower.setPhaseDifference (rawError);

        if (! follower.isSynced() || d == m || m < 0)
        {
            follower.setSyncCorrection (1.0);
            continue;
        }

        auto& lead = decks[(size_t) m];

        if (lead.getBpm() <= 0.0 || follower.getBpm() <= 0.0)
        {
            follower.setSyncCorrection (1.0);
            continue;
        }

        // The tempo each track has right now: when either varies, the follower's speed keeps
        // changing to stay with the master.
        const auto followerBpm = follower.getCurrentBpm();
        follower.setSyncTempo (Sync::matchingTempo (lead.getCurrentBpm(), lead.getTempo(), followerBpm));

        if (! lead.isPlaying() || ! follower.isPlaying() || ! lead.hasBeatGrid() || ! follower.hasBeatGrid())
        {
            follower.setSyncCorrection (1.0);
            continue;
        }

        // Nudging or scratching while synced moves the beats on purpose: don't fight it,
        // and keep the new offset when the user lets go (like Traktor).
        if (follower.isBeingMovedByHand())
        {
            follower.setPhaseOffset (rawError);
            follower.setSyncCorrection (1.0);
            continue;
        }

        auto error = rawError - follower.getPhaseOffset();
        error -= std::floor (error + 0.5);

        const auto snap = snapRequested[(size_t) d].exchange (false) || startedPlaying;

        if (snap || std::abs (error) > Sync::snapThresholdBeats)
        {
            follower.requestSeekSeconds (follower.getAudiblePositionSeconds() + error * 60.0 / followerBpm);
            follower.setSyncCorrection (1.0);
        }
        else
        {
            follower.setSyncCorrection (Sync::correctionFactor (error, followerBpm));
        }
    }
}

void AudioEngine::updatePeak (Meter meter, const float* left, const float* right, int numSamples) noexcept
{
    const auto rangeL = juce::FloatVectorOperations::findMinAndMax (left, numSamples);
    const auto rangeR = juce::FloatVectorOperations::findMinAndMax (right, numSamples);
    const auto peak = juce::jmax (std::abs (rangeL.getStart()), std::abs (rangeL.getEnd()),
                                  std::abs (rangeR.getStart()), std::abs (rangeR.getEnd()));

    for (auto* store : { &peaks, &controllerPeaks })
    {
        auto& stored = (*store)[(size_t) meter];
        auto previous = stored.load();
        while (peak > previous && ! stored.compare_exchange_weak (previous, peak)) {}
    }
}

bool AudioEngine::startRecording (const juce::File& folder, Recorder::Format format)
{
    const auto name = "FluidoDJ " + juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H-%M-%S");
    const auto target = folder.getNonexistentChildFile (name, Recorder::getExtension (format), false);
    return recorder.start (target, format, currentSampleRate.load());
}

bool AudioEngine::isAnythingPlaying()
{
    for (auto& deck : decks)
        if (deck.isPlaying())
            return true;

    for (int voice = 0; voice < AlbumWallChannel::numVoices; ++voice)
        if (albumWall.getDeck (voice).isPlaying())
            return true;

    for (int slot = 0; slot < Sampler::numSlots; ++slot)
        if (sampler.isPlaying (slot))
            return true;

    return false;
}

} // namespace bati
