#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "app/Settings.h"
#include "audio/AudioEngine.h"
#include "control/DeckFocus.h"
#include "i18n/Localisation.h"
#include "streaming/StreamingService.h"
#include "ui/Controls.h"
#include "ui/WaveformViews.h"

namespace bati
{

/** One deck: track info, whole-track waveform, tempo fader, hotcues, loop, FX, CUE and
    PLAY. Clicking anywhere on it gives it the keyboard focus.

    The hotcue, loop and FX rows are shown together when there is room; in compact mode
    (small windows) one of them is shown at a time, chosen with tabs. The rows can also
    be folded away by hand.
*/
class DeckPanel : public juce::Component,
                  public juce::FileDragAndDropTarget,
                  public juce::DragAndDropTarget,
                  private juce::ChangeListener,
                  private juce::Timer
{
public:
    DeckPanel (AudioEngine&, int deckIndex, Localisation&, Settings&, DeckFocus&, StreamingService&);
    ~DeckPanel() override;

    /** Compact: tabs instead of the three rows. Set by the main layout. */
    void setCompact (bool);

    /** Micro: one line of title and info and one of transport buttons and waveform, as
        Traktor's small decks in its Browser layout. Set by the main layout. */
    void setMicro (bool);
    static int getMicroHeight();

    /** Height the deck needs for everything it shows (rows folded or not). */
    int getPreferredHeight() const;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;

    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void fileDragEnter (const juce::StringArray&, int, int) override;
    void fileDragExit (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray& files, int, int) override;

    // Tracks dragged from the library
    bool isInterestedInDragSource (const SourceDetails&) override;
    void itemDragEnter (const SourceDetails&) override;
    void itemDragExit (const SourceDetails&) override;
    void itemDropped (const SourceDetails&) override;

private:
    enum class Tab { cues, loop, fx };

    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;
    void retranslate();
    void refreshTrackInfo();
    void showTrackLocation();
    void chooseFile();
    void selectTab (Tab);
    void layoutCueRow (juce::Rectangle<int>);
    void layoutLoopRow (juce::Rectangle<int>, bool withGridButton);
    void layoutFxRow (juce::Rectangle<int>);
    void layoutGridRow (juce::Rectangle<int>);
    void layoutMicro();
    bool hasFocus() const { return focus.get() == index; }

    AudioEngine& engine;
    Deck& deck;
    const int index;
    Localisation& localisation;
    Settings& settings;
    DeckFocus& focus;
    StreamingService& streaming;
    const juce::Colour accent;

    bool compact = false;
    bool micro = false;
    bool rowsFolded = false;
    Tab tab = Tab::cues;

    juce::Label trackTitle, artistLabel, bpmLabel, timeLabel, tempoLabel;
    KeyChip keyChip { settings };
    IconButton loadButton, keyLockButton, foldButton;
    juce::TextButton rangeButton, syncButton, masterButton, keyDownButton, keyUpButton;
    juce::Label keyShiftLabel;
    PhaseMeter phaseMeter { accent };

    // Compact mode: one row at a time.
    juce::TextButton tabCues, tabLoop, tabFx;
    IconButton tabGrid;

    /** Hotcue button: click = set / jump, right-click = delete. */
    struct HotcueButton : juce::TextButton
    {
        std::function<void()> onRightClick;
        void mouseUp (const juce::MouseEvent& e) override
        {
            if (e.mods.isPopupMenu()) { if (onRightClick) onRightClick(); setState (buttonNormal); return; }
            juce::TextButton::mouseUp (e);
        }
    };

    std::array<HotcueButton, Deck::numHotcues> hotcueButtons;
    juce::TextButton loopInButton, loopOutButton, loopHalveButton, loopDoubleButton, beatHereButton, barHereButton;
    IconButton loopSizeButton, jumpBackButton, jumpForwardButton, gridButton;
    juce::Label gridLabel;

    // FX unit: ON, effect, Dry/Wet, parameter
    juce::TextButton fxButton;
    juce::ComboBox fxType;
    juce::Slider fxWet, fxAmount;
    ParameterSync fxSync;
    WaveformOverview overview;
    juce::Slider tempoFader;
    TransportButton cueButton, playButton;

    std::unique_ptr<juce::FileChooser> chooser;
    bool dragHover = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DeckPanel)
};

} // namespace bati
