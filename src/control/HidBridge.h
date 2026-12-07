#pragma once

#include <juce_core/juce_core.h>
#include <juce_audio_basics/juce_audio_basics.h>

#include <functional>
#include <map>
#include <memory>

namespace bati
{

struct ControllerPreset;

/** Opens the HID controllers that have a built-in preset (hid="vendor:product"), reads their
    input reports on a background thread and passes on what changed as MIDI messages (see
    HidReport.h). LED values go back to the device in an output report.

    Built with hidapi (FLUIDODJ_HID). Without it this class does nothing. */
class HidBridge : private juce::Thread
{
public:
    HidBridge();
    ~HidBridge() override;

    /** Both are called on the bridge's own thread. */
    std::function<void (const juce::String& device)> onConnected;
    std::function<void (const juce::String& device, const juce::MidiMessage&)> onMessage;

    /** Any thread. Sets an LED in the device's output report; it is sent shortly after. */
    void sendLed (const juce::String& device, int channel, bool isNote, int number, int value);

    bool isAvailable() const;

    /** Stops the reading thread (call before the callbacks' owner goes away). */
    void stop();

private:
    void run() override;

    struct Device;
    void scan();
    void readAll();
    void writeLeds();

    juce::CriticalSection lock;
    std::map<juce::String, std::unique_ptr<Device>> devices; // by device name
    double lastScanMs = 0.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (HidBridge)
};

} // namespace bati
