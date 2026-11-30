#include "control/MidiController.h"

namespace bati
{

namespace
{
    constexpr double learnWindowMs = 400.0; // collect CC values to tell knobs from encoders
    constexpr float takeoverWindow = 0.06f;
    constexpr float relativeStep = 1.0f / 200.0f;

    juce::String controlKey (const juce::String& device, int channel, bool isNote, int number)
    {
        return device + "|" + juce::String (channel) + (isNote ? "n" : "c") + juce::String (number);
    }

    juce::String controlKey (const MidiMapping& m) { return controlKey (m.device, m.channel, m.isNote, m.number); }

    /** 0..1 <-> a range whose middle is a fixed value (0 dB, filter off). */
    float fromCentred (float v, float min, float mid, float max) { return v < 0.5f ? min + (mid - min) * v * 2.0f : mid + (max - mid) * (v - 0.5f) * 2.0f; }
    float toCentred (float x, float min, float mid, float max)   { return x < mid ? 0.5f * (x - min) / (mid - min) : 0.5f + 0.5f * (x - mid) / (max - mid); }
}

MidiController::MidiController (AudioEngine& e, KeyboardController& k)
    : engine (e), keyboard (k)
{
    openNewDevices();
    startTimerHz (15);
}

MidiController::~MidiController()
{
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
        }
    }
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
    if (! (message.isNoteOnOrOff() || message.isController()))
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

void MidiController::handleMessage (const juce::String& device, const juce::MidiMessage& message)
{
    if (learning && learnTarget.isValid())
    {
        learnFrom (device, message);
        return;
    }

    for (const auto* m : map.findForMessage (device, message))
        apply (*m, message);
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
    save();

    if (onLearnChanged != nullptr)
        onLearnChanged();
}

juce::String MidiController::describeMapping (const MidiTarget& target) const
{
    if (const auto* m = map.findForTarget (target))
        return m->describeControl() + (m->mode == MidiMapping::Mode::relative ? " (encoder)" : "");

    return {};
}

void MidiController::learnFrom (const juce::String& device, const juce::MidiMessage& message)
{
    const auto isNote = message.isNoteOnOrOff();
    const auto number = isNote ? message.getNoteNumber() : message.getControllerNumber();

    // Note off of a note just learned: nothing more to learn.
    if (isNote && ! message.isNoteOn())
        return;

    if (pending.has_value()
        && (pending->device != device || pending->channel != message.getChannel() || pending->isNote != isNote || pending->number != number))
        finishLearning(); // another control moved: keep the first one

    if (! pending.has_value())
    {
        MidiMapping m;
        m.device = device;
        m.channel = message.getChannel();
        m.isNote = isNote;
        m.number = number;
        m.target = learnTarget;
        pending = m;
        pendingValues.clear();
        pendingSinceMs = juce::Time::getMillisecondCounterHiRes();
    }

    if (! isNote)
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

    if (MidiParams::isParameter (m.target.id))
        m.mode = m.isNote ? MidiMapping::Mode::button : MidiMapping::detectContinuousMode (pendingValues);
    else
        m.mode = MidiMapping::Mode::button;

    // A note can't drive a knob.
    if (m.mode == MidiMapping::Mode::button && MidiParams::isParameter (m.target.id))
        return;

    map.set (m);
    learnTarget = {}; // the next control is chosen on screen
    takeover.erase (controlKey (m));
    ledsSent.erase (controlKey (m));
    save();

    if (onLearnChanged != nullptr)
        onLearnChanged();
}

//==============================================================================
void MidiController::apply (const MidiMapping& m, const juce::MidiMessage& message)
{
    const auto key = controlKey (m);

    if (MidiParams::isParameter (m.target.id))
    {
        if (m.isNote)
            return;

        const auto value = message.getControllerValue();
        const auto current = getParameter (m.target).value_or (0.0f);

        if (m.mode == MidiMapping::Mode::relative)
        {
            setParameter (m.target, juce::jlimit (0.0f, 1.0f, current + (float) MidiMapping::relativeSteps (value) * relativeStep));
            return;
        }

        // Absolute with soft takeover: the knob only takes over once it reaches the
        // current value, so nothing jumps.
        const auto v = (float) value / 127.0f;
        auto& t = takeover[key];
        const auto crossed = t.last >= 0.0f && (t.last - current) * (v - current) <= 0.0f;

        if (t.caught || crossed || std::abs (v - current) < takeoverWindow)
        {
            setParameter (m.target, v);
            t.caught = true;
        }

        t.last = v;
        return;
    }

    const auto* info = findActionById (m.target.id);
    if (info == nullptr)
        return;

    const auto down = message.isNoteOn() || (message.isController() && message.getControllerValue() > 63);
    auto& isDown = pressed[key];

    if (down == isDown)
        return;

    isDown = down;
    keyboard.midiButton (info->action, m.target.deck, down);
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
    if (id == MidiParams::fxWet)   return e.getFx (deck).dryWet.load();
    if (id == MidiParams::fxAmount) return e.getFx (deck).amount.load();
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
    else if (id == MidiParams::fxWet)   engine.getFx (deck).dryWet = v;
    else if (id == MidiParams::fxAmount) engine.getFx (deck).amount = v;
    else if (id == MidiParams::crossfader)   master.crossfader = v * 2.0f - 1.0f;
    else if (id == MidiParams::masterVolume) master.masterVolume = v;
    else if (id == MidiParams::cueMix)       master.cueMix = v;
    else if (id == MidiParams::phones)       master.phonesVolume = v;
}

std::optional<bool> MidiController::getLedState (const MidiTarget& t) const
{
    const auto* info = findActionById (t.id);
    if (info == nullptr)
        return std::nullopt;

    auto& e = const_cast<AudioEngine&> (engine);
    const auto d = t.deck;
    const auto hasDeck = d >= 0 && d < AudioEngine::numDecks;
    const auto a = info->action;

    if (a == Action::quantizeToggle) return e.isQuantizeOn();
    if (a == Action::recordToggle)   return e.getRecorder().isRecording();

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
        case Action::fxToggle:      return e.getFx (d).on.load();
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

    // New devices plugged in (every ~2 s).
    if (++ticks % 30 == 0)
        openNewDevices();

    updateLeds();
}

void MidiController::updateLeds()
{
    for (const auto& m : map.getMappings())
    {
        if (m.mode != MidiMapping::Mode::button)
            continue;

        const auto state = getLedState (m.target);
        if (! state.has_value())
            continue;

        const auto key = controlKey (m);
        const auto value = *state ? 1 : 0;
        const auto it = ledsSent.find (key);

        if (it != ledsSent.end() && it->second == value)
            continue;

        ledsSent[key] = value;

        if (auto* out = getOutput (m.device))
        {
            const auto velocity = (juce::uint8) (*state ? 127 : 0);
            out->sendMessageNow (m.isNote ? juce::MidiMessage::noteOn (m.channel, m.number, velocity)
                                          : juce::MidiMessage::controllerEvent (m.channel, m.number, velocity));
        }
    }
}

} // namespace bati
