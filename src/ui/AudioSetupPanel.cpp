#include "ui/AudioSetupPanel.h"

#include "ui/BatiLookAndFeel.h"

namespace bati
{

namespace
{
    constexpr int noneId    = 1;
    constexpr int firstPair = 2; // combo id = pair index + firstPair
}

AudioSetupPanel::AudioSetupPanel (AudioEngine& e)
    : engine (e),
      selector (e.getDeviceManager(),
                0, 0,   // no inputs
                2, 8,   // outputs
                false, false,
                true,   // show channels as stereo pairs
                false)
{
    masterLabel.setText (TRANS ("Master output") + ":", juce::dontSendNotification);
    cueLabel.setText (TRANS ("Headphones (cue) output") + ":", juce::dontSendNotification);

    for (auto* label : { &masterLabel, &cueLabel })
        label->setJustificationType (juce::Justification::centredRight);

    masterBox.onChange = [this] { routingChanged(); };
    cueBox.onChange    = [this] { routingChanged(); };

    for (auto* c : std::initializer_list<juce::Component*> { &selector, &masterLabel, &cueLabel, &masterBox, &cueBox })
        addAndMakeVisible (c);

    engine.getDeviceManager().addChangeListener (this);
    refreshRouting();
    setSize (600, 520);
}

AudioSetupPanel::~AudioSetupPanel()
{
    engine.getDeviceManager().removeChangeListener (this);
}

void AudioSetupPanel::resized()
{
    auto area = getLocalBounds().reduced (12);

    auto cueRow = area.removeFromBottom (28);
    area.removeFromBottom (8);
    auto masterRow = area.removeFromBottom (28);
    area.removeFromBottom (12);

    // Same column split as the JUCE selector: labels on the left third.
    const auto labelWidth = area.getWidth() / 3;
    masterLabel.setBounds (masterRow.removeFromLeft (labelWidth));
    masterBox.setBounds (masterRow.reduced (8, 0));
    cueLabel.setBounds (cueRow.removeFromLeft (labelWidth));
    cueBox.setBounds (cueRow.reduced (8, 0));

    selector.setBounds (area);
}

void AudioSetupPanel::changeListenerCallback (juce::ChangeBroadcaster*)
{
    refreshRouting();
}

void AudioSetupPanel::refreshRouting()
{
    const auto pairs = engine.getOutputPairNames();

    masterBox.clear (juce::dontSendNotification);
    cueBox.clear (juce::dontSendNotification);
    cueBox.addItem (TRANS ("None"), noneId);

    for (int i = 0; i < pairs.size(); ++i)
    {
        masterBox.addItem (pairs[i], i + firstPair);
        cueBox.addItem (pairs[i], i + firstPair);
    }

    const auto masterPair = engine.getMasterPair();
    const auto cuePair    = engine.getCuePair();

    masterBox.setSelectedId (juce::isPositiveAndBelow (masterPair, pairs.size()) ? masterPair + firstPair : 0,
                             juce::dontSendNotification);
    cueBox.setSelectedId (juce::isPositiveAndBelow (cuePair, pairs.size()) ? cuePair + firstPair : noneId,
                          juce::dontSendNotification);
}

void AudioSetupPanel::routingChanged()
{
    const auto masterPair = masterBox.getSelectedId() >= firstPair ? masterBox.getSelectedId() - firstPair : 0;
    auto cuePair = cueBox.getSelectedId() >= firstPair ? cueBox.getSelectedId() - firstPair
                                                       : AudioEngine::noOutput;

    // Master and headphones cannot share the same outputs.
    if (cuePair == masterPair)
    {
        cuePair = AudioEngine::noOutput;
        cueBox.setSelectedId (noneId, juce::dontSendNotification);
    }

    engine.setRouting (masterPair, cuePair);
}

} // namespace bati
