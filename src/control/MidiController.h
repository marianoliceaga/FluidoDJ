#pragma once

#include <juce_audio_devices/juce_audio_devices.h>

#include "audio/AudioEngine.h"
#include "control/KeyboardController.h"
#include "control/MidiMapping.h"

#include <map>
#include <optional>

namespace bati
{

/** Generic MIDI control: opens every MIDI input, drives actions and parameters from
    the learned mappings, and sends LED feedback to the matching MIDI outputs.

    Learn: while learning, the UI selects a target (selectLearnTarget) and the next
    control moved on the hardware is assigned to it.
*/
class MidiController : private juce::MidiInputCallback,
                       private juce::AsyncUpdater,
                       private juce::Timer
{
public:
    MidiController (AudioEngine&, KeyboardController&);
    ~MidiController() override;

    /** Mappings file (.batimidi). Loads it if it exists; changes are saved there. */
    void setFile (const juce::File&);

    MidiMap& getMap() { return map; }
    void save();

    //== Learn ======================================================================
    bool isLearning() const { return learning; }
    void setLearning (bool);

    const MidiTarget& getLearnTarget() const { return learnTarget; }
    void selectLearnTarget (const MidiTarget&);
    void clearTarget (const MidiTarget&);

    /** "Ch 1 CC 21" or "" if the target has no control. */
    juce::String describeMapping (const MidiTarget&) const;

    /** Called on the message thread when learning, the selection or mappings change. */
    std::function<void()> onLearnChanged;

    juce::StringArray getInputNames() const;

    //== Value helpers (also used by tests) ========================================
    /** Parameter value as 0..1, the way a knob or fader sends it. */
    std::optional<float> getParameter (const MidiTarget&) const;
    void setParameter (const MidiTarget&, float value01);

    /** On/off state shown on the controller's LED, if the target has one. */
    std::optional<bool> getLedState (const MidiTarget&) const;

    /** Handles a message as if it came from a device (message thread). */
    void handleMessage (const juce::String& device, const juce::MidiMessage&);

private:
    void handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage&) override;
    void handleAsyncUpdate() override;
    void timerCallback() override;

    void openNewDevices();
    void learnFrom (const juce::String& device, const juce::MidiMessage&);
    void finishLearning();
    void apply (const MidiMapping&, const juce::MidiMessage&);
    void updateLeds();
    juce::MidiOutput* getOutput (const juce::String& name);

    AudioEngine& engine;
    KeyboardController& keyboard;
    MidiMap map;
    juce::File file;

    std::vector<std::unique_ptr<juce::MidiInput>> inputs;
    std::map<juce::String, std::unique_ptr<juce::MidiOutput>> outputs;
    juce::StringArray failedOutputs;

    juce::CriticalSection queueLock;
    std::vector<std::pair<juce::String, juce::MidiMessage>> queue;

    bool learning = false;
    MidiTarget learnTarget;
    std::optional<MidiMapping> pending; // control being learned
    std::vector<int> pendingValues;
    double pendingSinceMs = 0.0;

    // Soft takeover: last value each absolute control sent, and whether it has caught the parameter.
    struct Takeover { float last = -1.0f; bool caught = false; };
    std::map<juce::String, Takeover> takeover;
    std::map<juce::String, bool> pressed;   // buttons held down
    std::map<juce::String, int> ledsSent;   // -1 unknown, 0 off, 1 on

    int ticks = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MidiController)
};

} // namespace bati
