#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "app/Settings.h"
#include "audio/AudioEngine.h"
#include "control/MidiController.h"

namespace bati
{

/** Preferences, Controllers tab: the connected MIDI controllers, whether their built-in
    mapping is on, resetting what was learned on them, and the supported models. */
class ControllersPanel : public juce::Component,
                         private juce::Timer
{
public:
    explicit ControllersPanel (MidiController&);
    ~ControllersPanel() override;

    void resized() override;
    void paint (juce::Graphics&) override;

private:
    struct Row : public juce::Component
    {
        juce::Label name, status;
        juce::ToggleButton useBuiltIn;
        juce::TextButton reset;
        void resized() override;
    };

    void timerCallback() override;
    void rebuild();
    juce::String signature() const;

    MidiController& midi;
    juce::Label title, empty, supportedTitle, supported, albumWallHelp;
    juce::OwnedArray<Row> rows;
    juce::String lastSignature;
};

/** Preferences, Sampler tab: the sound of each of the 8 SAMPLER pads and the level. */
class SamplerPanel : public juce::Component,
                     private juce::Timer
{
public:
    SamplerPanel (AudioEngine&, Settings&);
    ~SamplerPanel() override;

    void resized() override;

private:
    struct Slot
    {
        juce::Label number, name;
        juce::TextButton play, choose, builtIn;
    };

    void timerCallback() override;
    void refresh();
    void chooseFile (int slot);
    void setBuiltIn (int slot);

    AudioEngine& engine;
    Settings& settings;
    juce::Label help, volumeLabel;
    juce::Slider volume;
    std::array<Slot, Sampler::numSlots> slots;
    std::unique_ptr<juce::FileChooser> chooser;
};

} // namespace bati
