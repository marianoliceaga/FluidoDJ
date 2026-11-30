#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "audio/AudioEngine.h"
#include "i18n/Localisation.h"
#include "ui/Controls.h"

namespace bati
{

/** Mixer: per channel gain, EQ with kills, filter, headphone cue and fader; master,
    cue mix, headphone volume and crossfader. */
class MixerPanel : public juce::Component,
                   private juce::ChangeListener
{
public:
    MixerPanel (AudioEngine&, Localisation&);
    ~MixerPanel() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    /** Height that fits every control comfortably. */
    static int getPreferredHeight (bool compact);

    /** The least height in which the mixer is still usable. */
    static int getMinimumHeight();

private:
    struct KnobRow
    {
        juce::Label label;
        juce::Slider knob;
        std::unique_ptr<juce::TextButton> kill;
    };

    struct Channel
    {
        explicit Channel (std::function<float()> meterSource) : meter (std::move (meterSource)) {}

        enum Row { gain, high, mid, low, filter, numRows };
        std::array<KnobRow, numRows> rows;
        IconButton cue;
        juce::Slider volume;
        LevelMeter meter;
    };

    struct MasterKnob
    {
        juce::Label label;
        juce::Slider knob;
    };

    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void retranslate();
    void setupChannel (Channel&, ChannelStrip::Params&, juce::Colour accent);
    void layoutChannel (Channel&, juce::Rectangle<int> area, bool faderOnRight);

    AudioEngine& engine;
    Localisation& localisation;
    ParameterSync sync;

    std::array<std::unique_ptr<Channel>, AudioEngine::numDecks> channels;
    MasterKnob masterVolume, cueMix, phonesVolume;
    juce::Slider crossfader;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MixerPanel)
};

} // namespace bati
