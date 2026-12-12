#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "audio/AudioEngine.h"
#include "autodj/AlbumWallController.h"
#include "i18n/Localisation.h"
#include "ui/Controls.h"

namespace bati
{

/** Mixer: per channel gain, EQ with kills, filter, headphone cue and fader; master,
    cue mix, headphone volume and crossfader. A bar on top runs AlbumWall, which plays on
    decks A and B: Play, Skip, Drop, Normalizar, Take Over and Back to AlbumWall. */
class MixerPanel : public juce::Component,
                   private juce::ChangeListener,
                   private juce::Timer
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

    /** Height of AlbumWall's Take Over / Back to AlbumWall row. */
    static constexpr int handoverRowHeight = 24;

    /** Height of AlbumWall's bar on top of the mixer. */
    static constexpr int albumWallBarHeight = 26 + 3 + handoverRowHeight + 18 + 5 + 6;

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
    /** Take Over and Back to AlbumWall also depend on the decks: checked a few times a second. */
    void timerCallback() override;
    void updateHandoverButtons();
    void retranslate();
    void setupChannel (Channel&, ChannelStrip::Params&, juce::Colour accent);
    void layoutChannel (Channel&, juce::Rectangle<int> area, bool faderOnRight);
    void setupAlbumWall();
    void layoutAlbumWall (juce::Rectangle<int> area);
    void showDropMenu();
    void showAlbumWallState (const autodj::PlayerState&);

    AudioEngine& engine;
    Localisation& localisation;
    AlbumWallController& albumWall;
    ParameterSync sync;

    std::array<std::unique_ptr<Channel>, AudioEngine::numDecks> channels;
    MasterKnob masterVolume, cueMix, phonesVolume;
    juce::Slider crossfader;

    // AlbumWall's bar
    juce::Label albumWallNow;
    juce::TextButton albumWallPlay, albumWallSkip, albumWallDrop, albumWallNormalize;
    juce::TextButton albumWallTakeOver, albumWallBack;
    juce::String albumWallNotice, albumWallShownError;
    juce::uint32 albumWallNoticeAt = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MixerPanel)
};

} // namespace bati
