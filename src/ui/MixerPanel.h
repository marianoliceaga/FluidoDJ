#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "audio/AudioEngine.h"
#include "autodj/AlbumWallController.h"
#include "i18n/Localisation.h"
#include "ui/Controls.h"

namespace bati
{

/** Mixer: per channel gain, EQ with kills, filter, headphone cue and fader; master,
    cue mix, headphone volume and crossfader. A third strip on the right is AlbumWall's
    channel, with its start button, Normalizar and its crossfader side. */
class MixerPanel : public juce::Component,
                   private juce::ChangeListener
{
public:
    MixerPanel (AudioEngine&, Localisation&, AlbumWallController&);
    ~MixerPanel() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    /** Height that fits every control comfortably. */
    static int getPreferredHeight (bool compact);

    /** The least height in which the mixer is still usable. */
    static int getMinimumHeight();

    /** Width of AlbumWall's strip, on top of the classic mixer. */
    static constexpr int albumWallWidth = 170;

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
    void setupAlbumWall();
    void layoutAlbumWall (juce::Rectangle<int> area, juce::Rectangle<int> bottom);
    void showDropMenu();
    void showAlbumWallState (const autodj::PlayerState&);

    AudioEngine& engine;
    Localisation& localisation;
    AlbumWallController& albumWall;
    ParameterSync sync;

    std::array<std::unique_ptr<Channel>, AudioEngine::numDecks> channels;
    MasterKnob masterVolume, cueMix, phonesVolume;
    juce::Slider crossfader;

    // AlbumWall's strip
    std::unique_ptr<Channel> albumWallChannel;
    juce::Label albumWallNow;
    juce::TextButton albumWallPlay, albumWallSkip, albumWallDrop, albumWallNormalize;
    juce::ComboBox albumWallAssign;
    juce::String albumWallNotice, albumWallShownError;
    juce::uint32 albumWallNoticeAt = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MixerPanel)
};

} // namespace bati
