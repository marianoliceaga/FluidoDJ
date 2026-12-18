#pragma once

#include <juce_audio_devices/juce_audio_devices.h>

#include "audio/AudioEngine.h"
#include "control/KeyboardController.h"
#include "control/ControllerPresets.h"
#include "control/HidBridge.h"
#include "control/MidiMapping.h"

#include <array>
#include <map>
#include <optional>

namespace bati
{

/** MIDI control: opens every MIDI input, drives actions and parameters from the
    built-in mapping of known controllers and from the learned mappings, and sends LED
    feedback to the matching MIDI outputs.

    Built-in mappings (ControllerPresets) load by themselves for known controllers. What
    the user learns on a control replaces the built-in mapping of that control; removing
    a learned control's target in LEARN also silences the built-in controls for it.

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

    //== Built-in controller mappings ===============================================
    struct Connected
    {
        juce::String device;
        const ControllerPreset* preset = nullptr; // known model, even if turned off
        bool enabled = true;
        int userMappings = 0;                     // learned on this device
    };

    std::vector<Connected> getControllers() const;

    /** Devices whose built-in mapping is off (saved by the app). */
    void setPresetsOff (const juce::StringArray& devices);
    const juce::StringArray& getPresetsOff() const { return presetsOff; }
    void setPresetEnabled (const juce::String& device, bool enabled);

    /** Forgets what was learned on a device (back to its built-in mapping). */
    void resetUserMappings (const juce::String& device);

    /** Called on the message thread when a controller appears or a preset is turned on/off. */
    std::function<void()> onControllersChanged;

    /** Treats a device as connected (tests, and inputs opened elsewhere). */
    void addDevice (const juce::String& name);

    /** True when a HID controller's MIDI twin (see ControllerPreset::twin) is open as well. */
    bool hasMidiTwin (const juce::String& hidDevice) const;

    /** Decks the FX controls of one-FX-section controllers drive (the FX channel switch). */
    bool isFxRouted (int deck) const { return fxRoute[(size_t) juce::jlimit (0, 1, deck)]; }

    //== Value helpers (also used by tests) ========================================
    /** Parameter value as 0..1, the way a knob or fader sends it. */
    std::optional<float> getParameter (const MidiTarget&) const;
    void setParameter (const MidiTarget&, float value01);

    /** On/off state shown on the controller's LED, if the target has one. */
    std::optional<bool> getLedState (const MidiTarget&) const;

    /** Vinyl mode of a deck's jog wheel: touching its top scratches (on by default). */
    bool isVinylMode (int deck) const { return vinyl[(size_t) juce::jlimit (0, 1, deck)]; }

    /** Handles a message as if it came from a device (message thread). */
    void handleMessage (const juce::String& device, const juce::MidiMessage&);

private:
    void handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage&) override;
    void handleAsyncUpdate() override;
    void timerCallback() override;

    void openNewDevices();
    void learnFrom (const juce::String& device, const juce::MidiMessage&);
    void finishLearning();
    void apply (const juce::String& device, const MidiMapping&, const juce::MidiMessage&);
    bool applySpecial (const juce::String& device, const MidiMapping&, const juce::MidiMessage&, bool down);
    void jog (int deck, int steps, int ticksPerTurn);
    void jogTouch (int deck, bool down);
    std::optional<float> valueOf (const juce::String& device, const MidiMapping&, const juce::MidiMessage&);
    void sendMeters();
    void sendInit (const juce::String& device);
    void releaseJogs();
    std::vector<int> decksFor (const MidiTarget&) const;
    void sendLed (const juce::String& device, const MidiMapping&, bool on);
    void sendLedValue (const juce::String& device, const MidiMapping&, int value);
    ControllerState* stateFor (const juce::String& device);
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
    std::map<juce::String, int> scrollRest; // library.scroll with ticks: steps not yet a whole row
    std::map<juce::String, int> ledsSent;   // -1 unknown, 0 off, 1 on

    // Connected devices with a known model (by input name).
    std::map<juce::String, ControllerState> controllers;
    juce::StringArray presetsOff;
    std::array<bool, 2> fxRoute { true, true };

    // Jog wheels: nudge until the wheel stops for a moment.
    std::array<double, 2> lastJogMs { 0.0, 0.0 };
    std::array<bool, 2> jogging { false, false };
    std::array<bool, 2> vinyl { true, true };
    std::array<bool, 2> scratching { false, false }; // touched in vinyl mode
    std::array<double, 2> scratchSeconds { 0.0, 0.0 };

    // 14-bit faders: the last high and low 7 bits of each control.
    std::map<juce::String, std::pair<int, int>> fine;

    int ticks = 0;

    HidBridge hid; // last: its thread stops before the rest goes

    JUCE_DECLARE_WEAK_REFERENCEABLE (MidiController)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MidiController)
};

} // namespace bati
