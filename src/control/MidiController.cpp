#include "control/MidiController.h"

#include <algorithm>

namespace bati
{

namespace
{
    constexpr double learnWindowMs = 400.0; // collect CC values to tell knobs from encoders
    constexpr float takeoverWindow = 0.06f;
    constexpr float relativeStep = 1.0f / 200.0f;
    constexpr double jogNudgePerStep = 0.012;  // speed change per jog step in a message
    constexpr double jogMaxNudge = 0.3;
    constexpr double jogReleaseMs = 60.0;      // no jog message for this long = wheel stopped
    constexpr int defaultTicksPerTurn = 720;   // jog steps per revolution when the preset gives none
    constexpr double secondsPerTurn = 1.8;     // a 33 1/3 rpm record: one turn of the wheel = 1.8 s of audio
    constexpr int timerHz = 60;

    juce::String controlKey (const juce::String& device, int channel, bool isNote, int number)
    {
        return device + "|" + juce::String (channel) + (isNote ? "n" : "c") + juce::String (number);
    }

    juce::String controlKey (const MidiMapping& m)
    {
        return m.isPitchBend ? m.device + "|" + juce::String (m.channel) + "p" : controlKey (m.device, m.channel, m.isNote, m.number);
    }

    /** 0..1 <-> a range whose middle is a fixed value (0 dB, filter off). */
    float fromCentred (float v, float min, float mid, float max) { return v < 0.5f ? min + (mid - min) * v * 2.0f : mid + (max - mid) * (v - 0.5f) * 2.0f; }
    float toCentred (float x, float min, float mid, float max)   { return x < mid ? 0.5f * (x - min) / (mid - min) : 0.5f + 0.5f * (x - mid) / (max - mid); }
}

MidiController::MidiController (AudioEngine& e, KeyboardController& k)
    : engine (e), keyboard (k)
{
    openNewDevices();

    // HID controllers come in as MIDI messages from a device named "HID: <model>".
    hid.onConnected = [this] (const juce::String& name)
    {
        juce::MessageManager::callAsync ([this, name, alive = juce::WeakReference<MidiController> (this)]
        {
            if (alive != nullptr)
                addDevice (name);
        });
    };
    hid.onMessage = [this] (const juce::String& name, const juce::MidiMessage& message)
    {
        {
            const juce::ScopedLock sl (queueLock);
            queue.emplace_back (name, message);
        }
        triggerAsyncUpdate();
    };

    startTimerHz (timerHz);
}

MidiController::~MidiController()
{
    hid.stop();
    stopTimer();
    for (auto& input : inputs)
        input->stop();
    inputs.clear();
    cancelPendingUpdate();
}

void MidiController::setFile (const juce::File& f)
{
    file = f;
    if (auto xml = juce::XmlDocument::parse (file))
        map.fromXml (*xml);
}

void MidiController::save()
{
    if (file != juce::File())
        map.toXml()->writeTo (file);
}

juce::StringArray MidiController::getInputNames() const
{
    juce::StringArray names;
    for (auto& input : inputs)
        names.add (input->getName());
    return names;
}

//==============================================================================
void MidiController::openNewDevices()
{
    for (const auto& device : juce::MidiInput::getAvailableDevices())
    {
        bool open = false;
        for (auto& input : inputs)
            open = open || input->getIdentifier() == device.identifier;

        if (open)
            continue;

        if (auto input = juce::MidiInput::openDevice (device.identifier, this))
        {
            input->start();
            inputs.push_back (std::move (input));
            addDevice (device.name);
        }
    }
}

//==============================================================================
void MidiController::addDevice (const juce::String& name)
{
    if (controllers.count (name) > 0)
        return;

    controllers.emplace (name, ControllerState (ControllerPresets::findFor (name)));
    sendInit (name);

    if (onControllersChanged != nullptr)
        onControllersChanged();
}

ControllerState* MidiController::stateFor (const juce::String& device)
{
    const auto it = controllers.find (device);
    if (it == controllers.end() || it->second.preset == nullptr || presetsOff.contains (device))
        return nullptr;
    return &it->second;
}

std::vector<MidiController::Connected> MidiController::getControllers() const
{
    std::vector<Connected> list;

    for (const auto& [device, state] : controllers)
    {
        Connected c;
        c.device = device;
        c.preset = state.preset;
        c.enabled = ! presetsOff.contains (device);
        for (const auto& m : map.getMappings())
            c.userMappings += m.device == device ? 1 : 0;
        list.push_back (c);
    }

    return list;
}

void MidiController::setPresetsOff (const juce::StringArray& devices)
{
    presetsOff = devices;
    ledsSent.clear();
}

void MidiController::setPresetEnabled (const juce::String& device, bool enabled)
{
    if (enabled)
        presetsOff.removeString (device);
    else
        presetsOff.addIfNotAlreadyThere (device);

    ledsSent.clear();

    if (onControllersChanged != nullptr)
        onControllersChanged();
}

void MidiController::resetUserMappings (const juce::String& device)
{
    std::vector<MidiTarget> targets;
    for (const auto& m : map.getMappings())
        if (m.device == device)
            targets.push_back (m.target);

    MidiMap kept;
    for (const auto& m : map.getMappings())
        if (m.device != device)
            kept.set (m);
    map = kept;

    ledsSent.clear();
    takeover.clear();
    save();

    if (onLearnChanged != nullptr)
        onLearnChanged();
    if (onControllersChanged != nullptr)
        onControllersChanged();
}

juce::MidiOutput* MidiController::getOutput (const juce::String& name)
{
    if (const auto it = outputs.find (name); it != outputs.end())
        return it->second.get();

    if (failedOutputs.contains (name))
        return nullptr;

    for (const auto& device : juce::MidiOutput::getAvailableDevices())
    {
        if (device.name == name)
        {
            if (auto output = juce::MidiOutput::openDevice (device.identifier))
            {
                auto* raw = output.get();
                outputs[name] = std::move (output);
                return raw;
            }
        }
    }

    failedOutputs.add (name);
    return nullptr;
}

void MidiController::handleIncomingMidiMessage (juce::MidiInput* source, const juce::MidiMessage& message)
{
    if (! (message.isNoteOnOrOff() || message.isController() || message.isPitchWheel()))
        return;

    {
        const juce::ScopedLock sl (queueLock);
        queue.emplace_back (source != nullptr ? source->getName() : juce::String(), message);
    }

    triggerAsyncUpdate();
}

void MidiController::handleAsyncUpdate()
{
    std::vector<std::pair<juce::String, juce::MidiMessage>> messages;
    {
        const juce::ScopedLock sl (queueLock);
        messages.swap (queue);
    }

    for (const auto& [device, message] : messages)
        handleMessage (device, message);
}

bool MidiController::hasMidiTwin (const juce::String& hidDevice) const
{
    const auto* preset = ControllerPresets::findFor (hidDevice);
    if (preset == nullptr || preset->twin.isEmpty())
        return false;

    for (const auto& input : inputs)
        if (const auto* other = ControllerPresets::findFor (input->getName()); other != nullptr && other->id == preset->twin)
            return true;

    return false;
}

void MidiController::handleMessage (const juce::String& device, const juce::MidiMessage& message)
{
    // The same controller through its MIDI driver wins: it would act twice otherwise.
    if (device.startsWith ("HID: ") && hasMidiTwin (device))
        return;

    if (learning && learnTarget.isValid())
    {
        learnFrom (device, message);
        return;
    }

    for (const auto* m : ControllerPresets::resolve (map, stateFor (device), device, message))
        apply (device, *m, message);
}

//==============================================================================
void MidiController::setLearning (bool shouldLearn)
{
    learning = shouldLearn;
    learnTarget = {};
    pending.reset();

    if (onLearnChanged != nullptr)
        onLearnChanged();
}

void MidiController::selectLearnTarget (const MidiTarget& target)
{
    learnTarget = target;
    pending.reset();

    if (onLearnChanged != nullptr)
        onLearnChanged();
}

void MidiController::clearTarget (const MidiTarget& target)
{
    map.removeTarget (target);

    // Built-in controls for the target do nothing from now on (until the user resets the device).
    for (auto& [device, state] : controllers)
    {
        if (stateFor (device) == nullptr)
            continue;

        for (auto m : state.preset->mappings)
        {
            if (m.target == target)
            {
                m.device = device;
                m.when = {};
                m.target = { MidiSpecial::none, -1 };
                m.mode = MidiMapping::Mode::button;
                map.set (m);
            }
        }
    }

    save();

    if (onLearnChanged != nullptr)
        onLearnChanged();
}

juce::String MidiController::describeMapping (const MidiTarget& target) const
{
    if (const auto* m = map.findForTarget (target))
        return m->describeControl() + (m->mode == MidiMapping::Mode::relative ? " (encoder)" : "");

    // Built-in: the first control of a connected controller that is not silenced.
    for (const auto& [device, state] : controllers)
    {
        if (state.preset == nullptr || presetsOff.contains (device))
            continue;

        for (const auto& m : state.preset->mappings)
        {
            auto copy = m;
            copy.device = device;
            const auto overridden = std::any_of (map.getMappings().begin(), map.getMappings().end(),
                                                 [&] (const MidiMapping& u) { return u.sameControl (copy); });
            if (m.target == target && ! overridden)
                return state.preset->name + ": " + m.describeControl();
        }
    }

    return {};
}

void MidiController::learnFrom (const juce::String& device, const juce::MidiMessage& message)
{
    const auto isNote = message.isNoteOnOrOff();
    const auto isPitch = message.isPitchWheel();
    const auto number = isNote ? message.getNoteNumber() : isPitch ? 0 : message.getControllerNumber();

    // Note off of a note just learned: nothing more to learn.
    if (isNote && ! message.isNoteOn())
        return;

    if (pending.has_value()
        && (pending->device != device || pending->channel != message.getChannel() || pending->isNote != isNote
            || pending->isPitchBend != isPitch || pending->number != number))
        finishLearning(); // another control moved: keep the first one

    if (! pending.has_value())
    {
        MidiMapping m;
        m.device = device;
        m.channel = message.getChannel();
        m.isNote = isNote;
        m.isPitchBend = isPitch;
        m.number = number;
        m.target = learnTarget;
        pending = m;
        pendingValues.clear();
        pendingSinceMs = juce::Time::getMillisecondCounterHiRes();
    }

    if (isPitch)
        pendingValues.push_back (message.getPitchWheelValue() >> 7);
    else if (! isNote)
        pendingValues.push_back (message.getControllerValue());

    // Notes and buttons are learned at once; knobs need a few values (or the timeout).
    if (isNote || ! MidiParams::isParameter (learnTarget.id) || pendingValues.size() >= 4)
        finishLearning();
}

void MidiController::finishLearning()
{
    if (! pending.has_value())
        return;

    auto m = *pending;
    pending.reset();

    if (m.isPitchBend)
        m.mode = MidiParams::isParameter (m.target.id) ? MidiMapping::Mode::absolute : MidiMapping::Mode::button;
    else if (MidiParams::isParameter (m.target.id))
        m.mode = m.isNote ? MidiMapping::Mode::button : MidiMapping::detectContinuousMode (pendingValues);
    else
        m.mode = MidiMapping::Mode::button;

    // A note can't drive a knob.
    if (m.mode == MidiMapping::Mode::button && MidiParams::isParameter (m.target.id))
        return;

    map.set (m);
    learnTarget = {}; // the next control is chosen on screen
    takeover.clear();
    ledsSent.erase (controlKey (m));
    save();

    if (onLearnChanged != nullptr)
        onLearnChanged();
}

//==============================================================================
void MidiController::apply (const juce::String& device, const MidiMapping& m, const juce::MidiMessage& message)
{
    const auto key = controlKey (device, m.channel, m.isNote, m.number) + "|" + m.target.toString();
    const auto down = message.isNoteOn() || (message.isController() && message.getControllerValue() > 63);

    if (m.target.id == MidiSpecial::none)
        return;

    if (MidiSpecial::isSpecial (m.target.id))
    {
        applySpecial (device, m, message, down);
        return;
    }

    if (MidiParams::isParameter (m.target.id))
    {
        if (m.isNote)
            return;

        const auto value = message.isController() ? message.getControllerValue() : 0;
        const auto absolute = m.isRelative() ? std::optional<float>() : valueOf (device, m, message);

        if (! m.isRelative() && ! absolute.has_value())
            return;

        for (const auto d : decksFor (m.target))
        {
            const MidiTarget target { m.target.id, d };
            const auto current = getParameter (target).value_or (0.0f);

            if (m.isRelative())
            {
                setParameter (target, juce::jlimit (0.0f, 1.0f, current + (float) m.stepsFor (value) * relativeStep));
                continue;
            }

            // Absolute with soft takeover: the knob only takes over once it reaches the
            // current value, so nothing jumps.
            auto v = *absolute;
            if (m.invert)
                v = 1.0f - v;

            auto& t = takeover[key + juce::String (d)];
            const auto crossed = t.last >= 0.0f && (t.last - current) * (v - current) <= 0.0f;

            if (t.caught || crossed || std::abs (v - current) < takeoverWindow)
            {
                setParameter (target, v);
                t.caught = true;
            }

            t.last = v;
        }
        return;
    }

    const auto* info = findActionById (m.target.id);
    if (info == nullptr || m.isRelative())
        return;

    auto& isDown = pressed[key];
    if (down == isDown)
        return;

    isDown = down;

    for (const auto d : decksFor (m.target))
        keyboard.midiButton (info->action, d, down);
}

bool MidiController::applySpecial (const juce::String& device, const MidiMapping& m, const juce::MidiMessage& message, bool down)
{
    const auto& id = m.target.id;
    const auto value = message.isController() ? message.getControllerValue() : 0;

    if (id == MidiSpecial::jog)
    {
        if (message.isController() && m.isRelative())
            jog (m.target.deck, m.stepsFor (value), m.ticksPerTurn > 0 ? m.ticksPerTurn : defaultTicksPerTurn);
        return true;
    }

    if (id == MidiSpecial::jogTouch)
    {
        jogTouch (m.target.deck, down);
        return true;
    }

    if (id == MidiSpecial::vinyl)
    {
        auto& isDown = pressed[controlKey (m) + "|" + device];
        if (down && ! isDown)
        {
            // In GLOBAL (no deck): one VINYL button for both decks.
            const auto both = m.target.deck < 0;
            const auto first = both ? 0 : juce::jlimit (0, 1, keyboard.resolveDeck (m.target.deck));
            const auto on = ! vinyl[(size_t) first];

            for (int d = 0; d < 2; ++d)
            {
                if (! both && d != first)
                    continue;
                vinyl[(size_t) d] = on;
                if (! on)
                    jogTouch (d, false);
            }
        }
        isDown = down;
        return true;
    }

    if (id == MidiSpecial::vu || id == MidiSpecial::masterVu)
        return true; // output only

    if (id == MidiSpecial::scroll || id == MidiSpecial::treeScroll)
    {
        const auto& move = id == MidiSpecial::scroll ? keyboard.onLibraryMove : keyboard.onLibraryTreeMove;
        if (! message.isController() || ! m.isRelative() || move == nullptr)
            return true;

        auto rows = m.stepsFor (value);

        // ticks on a scroll: wheel steps per row (a jog wheel sends many small steps).
        if (m.ticksPerTurn > 1)
        {
            auto& rest = scrollRest[controlKey (m) + "|" + device];
            if ((rest > 0 && rows < 0) || (rest < 0 && rows > 0))
                rest = 0; // turned back: start counting again
            rest += rows;
            rows = rest / m.ticksPerTurn;
            rest -= rows * m.ticksPerTurn;
        }

        if (rows != 0)
            move (rows);
        return true;
    }

    // A controller's single FX section (Beat FX) is FX 1; its channel select switch
    // assigns the decks to it.
    if (id == MidiSpecial::fxRoute)
    {
        engine.setFxAssigned (juce::jlimit (0, 1, m.target.deck), 0, down);
        ledsSent.clear();
        return true;
    }

    if (id == MidiSpecial::fxRouteOnly)
    {
        if (down)
        {
            engine.setFxAssigned (AudioEngine::fxDeckA, 0, m.target.deck != 1);
            engine.setFxAssigned (AudioEngine::fxDeckB, 0, m.target.deck != 0);
            ledsSent.clear();
        }
        return true;
    }

    if (down || id.startsWith (MidiSpecial::holdPrefix))
        if (auto* state = stateFor (device))
            if (state->applyVariableTarget (id, down))
                ledsSent.clear(); // pads now show another mode

    return true;
}

std::vector<int> MidiController::decksFor (const MidiTarget& t) const
{
    if (t.deck != MidiTarget::fxDecks)
        return { t.deck };

    return { 0 }; // the controller's single FX section drives FX 1
}

std::optional<float> MidiController::valueOf (const juce::String& device, const MidiMapping& m, const juce::MidiMessage& message)
{
    if (message.isPitchWheel())
        return (float) message.getPitchWheelValue() / 16383.0f;

    if (! message.isController())
        return std::nullopt;

    if (m.lsb < 0)
        return (float) message.getControllerValue() / 127.0f;

    // 14-bit fader: the high 7 bits on the mapping's CC, the low 7 bits on the lsb CC.
    auto& [msb, lsb] = fine[controlKey (device, m.channel, false, m.number)];
    if (message.getControllerNumber() == m.lsb)
        lsb = message.getControllerValue();
    else
        msb = message.getControllerValue();

    return (float) (msb * 128 + lsb) / 16383.0f;
}

void MidiController::jogTouch (int deck, bool down)
{
    deck = juce::jlimit (0, AudioEngine::numDecks - 1, keyboard.resolveDeck (deck));
    auto& d = engine.getDeck (deck);
    const auto shouldScratch = down && vinyl[(size_t) deck];

    if (shouldScratch == scratching[(size_t) deck])
        return;

    scratching[(size_t) deck] = shouldScratch;

    if (shouldScratch)
    {
        // The hand stops the record: the audio holds at the touched point.
        scratchSeconds[(size_t) deck] = d.getPositionSeconds();
        d.startScratch();
        d.setScratchTarget (scratchSeconds[(size_t) deck]);
    }
    else
    {
        d.endScratch();
    }
}

void MidiController::jog (int deck, int steps, int ticksPerTurn)
{
    deck = juce::jlimit (0, AudioEngine::numDecks - 1, keyboard.resolveDeck (deck));
    auto& d = engine.getDeck (deck);
    const auto seconds = steps * secondsPerTurn / juce::jmax (1, ticksPerTurn);

    // Touched in vinyl mode: the audio follows the wheel, forwards or backwards.
    if (scratching[(size_t) deck])
    {
        scratchSeconds[(size_t) deck] = juce::jmax (0.0, scratchSeconds[(size_t) deck] + seconds);
        d.setScratchTarget (scratchSeconds[(size_t) deck]);
        return;
    }

    // Paused: the wheel moves through the track (search).
    if (! d.isPlaying())
    {
        if (steps != 0)
            d.seekToSeconds (juce::jmax (0.0, d.getPositionSeconds() + seconds));
        return;
    }

    const auto amount = juce::jlimit (-jogMaxNudge, jogMaxNudge, steps * jogNudgePerStep);

    engine.getDeck (deck).setNudge (amount);
    lastJogMs[(size_t) deck] = juce::Time::getMillisecondCounterHiRes();
    jogging[(size_t) deck] = amount != 0.0;
}

void MidiController::releaseJogs()
{
    const auto now = juce::Time::getMillisecondCounterHiRes();

    for (int d = 0; d < 2; ++d)
    {
        if (jogging[(size_t) d] && now - lastJogMs[(size_t) d] > jogReleaseMs)
        {
            engine.getDeck (d).setNudge (0.0);
            jogging[(size_t) d] = false;
        }
    }
}

//==============================================================================
std::optional<float> MidiController::getParameter (const MidiTarget& t) const
{
    const auto deck = juce::jlimit (0, AudioEngine::numDecks - 1, t.deck);
    auto& e = const_cast<AudioEngine&> (engine);
    auto& channel = e.getChannel (deck);
    auto& master = e.getMaster();
    const auto& id = t.id;

    if (id == MidiParams::tempo)
    {
        const auto& d = e.getDeck (deck);
        const auto range = d.getTempoRange();
        return (float) (0.5 - 0.5 * d.getTempo() / range); // top = slower
    }
    if (id == MidiParams::gain)    return toCentred (channel.gainDb, ChannelStrip::gainMinDb, 0.0f, ChannelStrip::gainMaxDb);
    if (id == MidiParams::high)    return toCentred (channel.highDb, ChannelStrip::eqMinDb, 0.0f, ChannelStrip::eqMaxDb);
    if (id == MidiParams::mid)     return toCentred (channel.midDb, ChannelStrip::eqMinDb, 0.0f, ChannelStrip::eqMaxDb);
    if (id == MidiParams::low)     return toCentred (channel.lowDb, ChannelStrip::eqMinDb, 0.0f, ChannelStrip::eqMaxDb);
    if (id == MidiParams::filter)  return (channel.filter + 1.0f) * 0.5f;
    if (id == MidiParams::volume)  return channel.volume.load();
    if (id == MidiParams::fxWet)   return e.getFxUnit (deck).dryWet.load();
    if (id == MidiParams::fxAmount) return e.getFxUnit (deck).amount.load();
    if (id == MidiParams::crossfader)   return (master.crossfader + 1.0f) * 0.5f;
    if (id == MidiParams::masterVolume) return master.masterVolume.load();
    if (id == MidiParams::cueMix)       return master.cueMix.load();
    if (id == MidiParams::phones)       return master.phonesVolume.load();
    return std::nullopt;
}

void MidiController::setParameter (const MidiTarget& t, float v)
{
    v = juce::jlimit (0.0f, 1.0f, v);
    const auto deck = juce::jlimit (0, AudioEngine::numDecks - 1, t.deck);
    auto& channel = engine.getChannel (deck);
    auto& master = engine.getMaster();
    const auto& id = t.id;

    if (id == MidiParams::tempo)
    {
        auto& d = engine.getDeck (deck);
        d.setTempo ((1.0 - 2.0 * v) * d.getTempoRange());
    }
    else if (id == MidiParams::gain)    channel.gainDb = fromCentred (v, ChannelStrip::gainMinDb, 0.0f, ChannelStrip::gainMaxDb);
    else if (id == MidiParams::high)    channel.highDb = fromCentred (v, ChannelStrip::eqMinDb, 0.0f, ChannelStrip::eqMaxDb);
    else if (id == MidiParams::mid)     channel.midDb  = fromCentred (v, ChannelStrip::eqMinDb, 0.0f, ChannelStrip::eqMaxDb);
    else if (id == MidiParams::low)     channel.lowDb  = fromCentred (v, ChannelStrip::eqMinDb, 0.0f, ChannelStrip::eqMaxDb);
    else if (id == MidiParams::filter)  channel.filter = v * 2.0f - 1.0f;
    else if (id == MidiParams::volume)  channel.volume = v;
    else if (id == MidiParams::fxWet)   engine.getFxUnit (deck).dryWet = v;
    else if (id == MidiParams::fxAmount) engine.getFxUnit (deck).amount = v;
    else if (id == MidiParams::crossfader)   master.crossfader = v * 2.0f - 1.0f;
    else if (id == MidiParams::masterVolume) master.masterVolume = v;
    else if (id == MidiParams::cueMix)       master.cueMix = v;
    else if (id == MidiParams::phones)       master.phonesVolume = v;
}

std::optional<bool> MidiController::getLedState (const MidiTarget& t) const
{
    if (t.id == MidiSpecial::vinyl)
        return vinyl[(size_t) juce::jlimit (0, 1, t.deck < 0 ? 0 : t.deck)];

    const auto* info = findActionById (t.id);
    if (info == nullptr)
        return std::nullopt;

    auto& e = const_cast<AudioEngine&> (engine);
    const auto d = t.deck;
    const auto hasDeck = d >= 0 && d < AudioEngine::numDecks;
    const auto a = info->action;

    if (a == Action::quantizeToggle) return e.isQuantizeOn();
    if (a == Action::recordToggle)   return e.getRecorder().isRecording();

    if (a >= Action::samplerPad1 && a <= Action::samplerPad8)
        return e.getSampler().isPlaying ((int) a - (int) Action::samplerPad1);

    if (! hasDeck)
        return std::nullopt;

    auto& deck = e.getDeck (d);

    if (a >= Action::hotcue1 && a <= Action::hotcue8)
        return deck.getHotcues()[(size_t) ((int) a - (int) Action::hotcue1)] >= 0.0;

    switch (a)
    {
        case Action::playPause:     return deck.isPlaying();
        case Action::syncToggle:    return deck.isSynced();
        case Action::setMaster:     return e.getMasterDeck() == d;
        case Action::keyLockToggle: return deck.isKeyLocked();
        case Action::loopToggle:    return deck.isLooping();
        case Action::fxToggle:      return e.getFxUnit (d).on.load();
        case Action::killLow:       return e.getChannel (d).killLow.load();
        case Action::killMid:       return e.getChannel (d).killMid.load();
        case Action::killHigh:      return e.getChannel (d).killHigh.load();
        case Action::headphoneCue:  return e.getChannel (d).cue.load();
        default:                    return std::nullopt;
    }
}

//==============================================================================
void MidiController::timerCallback()
{
    // A knob being learned: decide once it stops sending.
    if (pending.has_value() && juce::Time::getMillisecondCounterHiRes() - pendingSinceMs > learnWindowMs)
        finishLearning();

    releaseJogs();

    // New devices plugged in (every ~2 s).
    if (++ticks % (timerHz * 2) == 0)
        openNewDevices();

    if (ticks % 4 == 0)
    {
        updateLeds();
        sendMeters();
    }
}

void MidiController::updateLeds()
{
    const auto show = [this] (const juce::String& device, const MidiMapping& m)
    {
        if (m.mode != MidiMapping::Mode::button)
            return;

        auto target = m.target;
        if (target.deck == MidiTarget::fxDecks)
        {
            const auto decks = decksFor (target);
            target.deck = decks.empty() ? 0 : decks.front();
        }

        if (const auto state = getLedState (target))
            sendLed (device, m, *state);
    };

    for (const auto& m : map.getMappings())
        show (m.device, m);

    for (auto& [device, state] : controllers)
    {
        if (stateFor (device) == nullptr)
            continue;

        for (const auto& m : state.preset->mappings)
        {
            if (! state.conditionHolds (m.when))
                continue;

            auto copy = m;
            copy.device = device;
            const auto overridden = std::any_of (map.getMappings().begin(), map.getMappings().end(),
                                                 [&] (const MidiMapping& u) { return u.sameControl (copy); });
            if (! overridden)
                show (device, copy);
        }
    }
}

void MidiController::sendLed (const juce::String& device, const MidiMapping& m, bool on)
{
    sendLedValue (device, m, on ? m.ledOn : m.ledOff);
}

void MidiController::sendLedValue (const juce::String& device, const MidiMapping& m, int value)
{
    if (m.isPitchBend)
        return;

    const auto channel = m.ledChannel > 0 ? m.ledChannel : m.channel;
    const auto number = m.ledNumber >= 0 ? m.ledNumber : m.number;
    const auto key = controlKey (device, channel, m.isNote, number);
    const auto it = ledsSent.find (key);

    if (it != ledsSent.end() && it->second == value)
        return;

    ledsSent[key] = value;

    if (device.startsWith ("HID: "))
    {
        hid.sendLed (device, channel, m.isNote, number, value);
        return;
    }

    if (auto* out = getOutput (device))
    {
        const auto velocity = (juce::uint8) juce::jlimit (0, 127, value);
        out->sendMessageNow (m.isNote ? juce::MidiMessage::noteOn (channel, number, velocity)
                                      : juce::MidiMessage::controllerEvent (channel, number, velocity));
    }
}

void MidiController::sendMeters()
{
    // Peaks since the last update, as a value from ledOff (silence) to ledMax (0 dBFS).
    std::array<float, AudioEngine::numMeters> levels {};
    for (int i = 0; i < AudioEngine::numMeters; ++i)
        levels[(size_t) i] = engine.takeControllerPeak ((AudioEngine::Meter) i);

    for (auto& [device, state] : controllers)
    {
        if (stateFor (device) == nullptr)
            continue;

        for (const auto& m : state.preset->mappings)
        {
            if (! m.outputOnly || ! (m.target.id == MidiSpecial::vu || m.target.id == MidiSpecial::masterVu))
                continue;

            const auto meter = m.target.id == MidiSpecial::masterVu ? AudioEngine::meterMaster
                                                                     : (AudioEngine::Meter) juce::jlimit (0, 1, m.target.deck);
            // A dB scale: -48 dB .. 0 dB fills the meter, as the eye reads a level meter.
            const auto db = juce::Decibels::gainToDecibels (levels[(size_t) meter], -48.0f);
            const auto fill = juce::jlimit (0.0f, 1.0f, (db + 48.0f) / 48.0f);
            const auto value = m.ledOff + juce::roundToInt (fill * (float) (m.ledMax - m.ledOff));
            sendLedValue (device, m, value);
        }
    }
}

void MidiController::sendInit (const juce::String& device)
{
    const auto* preset = ControllerPresets::findFor (device);
    if (preset == nullptr || preset->init.empty() || presetsOff.contains (device) || device.startsWith ("HID: "))
        return;

    if (auto* out = getOutput (device))
        for (const auto& message : preset->init)
            out->sendMessageNow (message);
}

} // namespace bati
