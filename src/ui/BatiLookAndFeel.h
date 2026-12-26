#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "library/TrackMarks.h"

namespace bati
{

/** Shared colours of the dark theme. */
namespace Palette
{
    inline const juce::Colour background { 0xff0d0f13 };
    inline const juce::Colour panel      { 0xff171a20 };
    inline const juce::Colour panelLight { 0xff242932 };
    inline const juce::Colour control    { 0xff2a303a }; // buttons, knob bodies
    inline const juce::Colour outline    { 0xff323944 };
    inline const juce::Colour well       { 0xff090b0e }; // waveform and meter backgrounds
    inline const juce::Colour text       { 0xffe8ebf0 };
    inline const juce::Colour textDim    { 0xff8b94a2 };
    inline const juce::Colour deckA      { 0xff3d9bff }; // blue
    inline const juce::Colour deckB      { 0xffff8f2d }; // orange
    inline const juce::Colour accent     { 0xff3ddc97 };
    inline const juce::Colour albumWall  { 0xffb36bff }; // violet: AlbumWall's channel
    inline const juce::Colour cue        { 0xffffd84a };
    inline const juce::Colour record     { 0xffff4b4b };
    inline const juce::Colour learn      { 0xffffd34d };
    inline const juce::Colour busy       { 0xffffee00 }; // bright yellow: work in progress (analysis)

    inline const juce::Colour vocals     { 0xffff78dc }; // pink: where somebody sings

    /** Colours of the phrases on the waveforms. */
    inline juce::Colour phrase (PhraseKind kind)
    {
        switch (kind)
        {
            case PhraseKind::intro:
            case PhraseKind::outro:     return juce::Colour (0xff6e7c96);
            case PhraseKind::groove:    return juce::Colour (0xff2b9c68);
            case PhraseKind::build:     return juce::Colour (0xffffaa28);
            case PhraseKind::drop:      return juce::Colour (0xfff03c5a);
            case PhraseKind::breakdown: return juce::Colour (0xff3c82eb);
        }
        return juce::Colour (0xff6e7c96);
    }

    /** Colours of hotcues 1-8. */
    inline juce::Colour hotcue (int slot)
    {
        static const juce::Colour colours[] { juce::Colour (0xffff4d4d), juce::Colour (0xffff9f1c), juce::Colour (0xffffe14d),
                                              juce::Colour (0xff4dff88), juce::Colour (0xff4dd2ff), juce::Colour (0xff6b7bff),
                                              juce::Colour (0xffc86bff), juce::Colour (0xffff6bd2) };
        return colours[(slot % 8 + 8) % 8];
    }
}

/** Sizes shared by the panels. */
namespace Metrics
{
    constexpr float cardRadius    = 8.0f;
    constexpr float controlRadius = 6.0f;
}

/** Rounded panel ("card") with a thin outline. A non-transparent accent lights the
    outline (deck with keyboard focus). */
void paintCard (juce::Graphics&, juce::Rectangle<float> bounds, juce::Colour accent = juce::Colours::transparentBlack,
                bool highlighted = false);

class BatiLookAndFeel : public juce::LookAndFeel_V4
{
public:
    BatiLookAndFeel();

    /** Text / icon colour of a button: dark on a bright "on" colour, light otherwise. */
    static juce::Colour getButtonInk (juce::Button&);

    //== Buttons ====================================================================
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour& backgroundColour,
                               bool highlighted, bool down) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool highlighted, bool down) override;
    juce::Font getTextButtonFont (juce::TextButton&, int buttonHeight) override;

    //== Sliders ====================================================================
    void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height, float sliderPos,
                           float rotaryStartAngle, float rotaryEndAngle, juce::Slider&) override;
    void drawLinearSlider (juce::Graphics&, int x, int y, int width, int height, float sliderPos,
                           float minSliderPos, float maxSliderPos, juce::Slider::SliderStyle, juce::Slider&) override;
    int getSliderThumbRadius (juce::Slider&) override;
    juce::Label* createSliderTextBox (juce::Slider&) override;

    //== Combo boxes, tooltips, tables ==============================================
    void drawComboBox (juce::Graphics&, int width, int height, bool isButtonDown,
                       int buttonX, int buttonY, int buttonW, int buttonH, juce::ComboBox&) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override;
    void positionComboBoxText (juce::ComboBox&, juce::Label&) override;

    juce::Rectangle<int> getTooltipBounds (const juce::String& tipText, juce::Point<int> screenPos,
                                           juce::Rectangle<int> parentArea) override;
    void drawTooltip (juce::Graphics&, const juce::String& text, int width, int height) override;

    void drawTableHeaderBackground (juce::Graphics&, juce::TableHeaderComponent&) override;
    void drawTableHeaderColumn (juce::Graphics&, juce::TableHeaderComponent&, const juce::String& columnName, int columnId,
                                int width, int height, bool isMouseOver, bool isMouseDown, int columnFlags) override;

    void drawPopupMenuBackground (juce::Graphics&, int width, int height) override;
};

} // namespace bati
