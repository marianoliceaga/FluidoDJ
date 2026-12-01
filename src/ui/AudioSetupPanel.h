#pragma once

#include <juce_audio_utils/juce_audio_utils.h>

#include "audio/AudioEngine.h"

namespace bati
{

/** Audio device selection plus Master / Headphones output routing. */
class AudioSetupPanel : public juce::Component,
                        private juce::ChangeListener
{
public:
    explicit AudioSetupPanel (AudioEngine&);
    ~AudioSetupPanel() override;

    void resized() override;

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void refreshRouting();
    void routingChanged();

    AudioEngine& engine;
    juce::AudioDeviceSelectorComponent selector;
    juce::Label masterLabel, cueLabel;
    juce::ComboBox masterBox, cueBox;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AudioSetupPanel)
};

} // namespace bati
