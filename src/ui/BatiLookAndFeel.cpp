#include "ui/BatiLookAndFeel.h"

namespace bati
{

namespace
{
    constexpr float tooltipFontSize = 13.5f;
    constexpr int tooltipMaxWidth = 380;

    juce::TextLayout layoutTooltip (const juce::String& text)
    {
        juce::AttributedString s;
        s.setJustification (juce::Justification::centredLeft);
        s.append (text, juce::FontOptions (tooltipFontSize), Palette::text);

        juce::TextLayout layout;
        layout.createLayoutWithBalancedLineLengths (s, (float) tooltipMaxWidth);
        return layout;
    }
}

void paintCard (juce::Graphics& g, juce::Rectangle<float> bounds, juce::Colour accent, bool highlighted)
{
    bounds = bounds.reduced (0.5f);

    g.setGradientFill ({ Palette::panel.brighter (0.035f), 0.0f, bounds.getY(),
                         Palette::panel, 0.0f, bounds.getY() + 60.0f, false });
    g.fillRoundedRectangle (bounds, Metrics::cardRadius);

    if (highlighted && ! accent.isTransparent())
    {
        g.setColour (accent.withAlpha (0.22f));
        g.drawRoundedRectangle (bounds.reduced (1.5f), Metrics::cardRadius - 1.0f, 3.0f);
        g.setColour (accent);
        g.drawRoundedRectangle (bounds, Metrics::cardRadius, 1.6f);
    }
    else
    {
        g.setColour (Palette::outline);
        g.drawRoundedRectangle (bounds, Metrics::cardRadius, 1.0f);
    }
}

BatiLookAndFeel::BatiLookAndFeel()
    : juce::LookAndFeel_V4 (juce::LookAndFeel_V4::ColourScheme {
          Palette::background, // windowBackground
          Palette::panel,      // widgetBackground
          Palette::panelLight, // menuBackground
          Palette::outline,    // outline
          Palette::text,       // defaultText
          Palette::control,    // defaultFill
          juce::Colours::white,// highlightedText
          Palette::deckA,      // highlightedFill
          Palette::text })     // menuText
{
   #if JUCE_WINDOWS
    setDefaultSansSerifTypefaceName ("Segoe UI"); // elsewhere, the system's default sans-serif
   #endif

    setColour (juce::TextButton::buttonColourId, Palette::control);
    setColour (juce::TextButton::buttonOnColourId, Palette::accent);
    setColour (juce::TextButton::textColourOffId, Palette::text);
    setColour (juce::TextButton::textColourOnId, Palette::background);

    setColour (juce::ComboBox::backgroundColourId, Palette::control);
    setColour (juce::ComboBox::outlineColourId, Palette::outline);
    setColour (juce::ComboBox::textColourId, Palette::text);
    setColour (juce::ComboBox::arrowColourId, Palette::textDim);
    setColour (juce::Label::textColourId, Palette::text);

    setColour (juce::Slider::rotarySliderOutlineColourId, juce::Colour (0xff39404b));
    setColour (juce::Slider::rotarySliderFillColourId, Palette::accent);
    setColour (juce::Slider::thumbColourId, Palette::text);
    setColour (juce::Slider::trackColourId, Palette::accent);
    setColour (juce::Slider::backgroundColourId, Palette::well);
    setColour (juce::Slider::textBoxTextColourId, Palette::text);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);

    setColour (juce::PopupMenu::backgroundColourId, Palette::panelLight);
    setColour (juce::PopupMenu::textColourId, Palette::text);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, Palette::deckA.withAlpha (0.55f));
    setColour (juce::PopupMenu::highlightedTextColourId, juce::Colours::white);

    setColour (juce::TableHeaderComponent::backgroundColourId, Palette::panelLight);
    setColour (juce::TableHeaderComponent::textColourId, Palette::textDim);
    setColour (juce::TableHeaderComponent::outlineColourId, Palette::outline);
    setColour (juce::TableHeaderComponent::highlightColourId, Palette::accent.withAlpha (0.25f));
    setColour (juce::ListBox::outlineColourId, Palette::outline);
    setColour (juce::ListBox::backgroundColourId, Palette::background);
    setColour (juce::TextEditor::backgroundColourId, Palette::well);
    setColour (juce::TextEditor::textColourId, Palette::text);
    setColour (juce::TextEditor::outlineColourId, Palette::outline);
    setColour (juce::TextEditor::focusedOutlineColourId, Palette::accent);
    setColour (juce::ScrollBar::thumbColourId, juce::Colour (0xff4a5261));
    setColour (juce::TooltipWindow::backgroundColourId, juce::Colour (0xff10131a));
    setColour (juce::TooltipWindow::textColourId, Palette::text);
    setColour (juce::TooltipWindow::outlineColourId, Palette::outline);
    setColour (juce::TabbedButtonBar::tabOutlineColourId, Palette::outline);
    setColour (juce::TabbedComponent::outlineColourId, Palette::outline);
}

//== Buttons ======================================================================
juce::Colour BatiLookAndFeel::getButtonInk (juce::Button& button)
{
    if (button.getToggleState())
    {
        const auto on = button.findColour (juce::TextButton::buttonOnColourId);
        return on.getPerceivedBrightness() > 0.5f ? Palette::background : juce::Colours::white;
    }

    return button.findColour (juce::TextButton::textColourOffId).withMultipliedAlpha (button.isEnabled() ? 1.0f : 0.4f);
}

void BatiLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& button, const juce::Colour& backgroundColour,
                                            bool highlighted, bool down)
{
    const auto bounds = button.getLocalBounds().toFloat().reduced (0.5f);
    const auto radius = juce::jmin (Metrics::controlRadius, bounds.getHeight() * 0.5f);
    const auto on = button.getToggleState();

    auto fill = backgroundColour; // already the on colour when toggled
    if (! button.isEnabled())  fill = fill.withMultipliedAlpha (0.45f);
    else if (down)             fill = fill.darker (0.18f);
    else if (highlighted)      fill = fill.brighter (on ? 0.12f : 0.14f);

    g.setColour (fill);
    g.fillRoundedRectangle (bounds, radius);

    if (on)
    {
        // A soft top highlight makes lit buttons read as "on" at a glance.
        g.setGradientFill ({ juce::Colours::white.withAlpha (0.16f), 0.0f, bounds.getY(),
                             juce::Colours::transparentWhite, 0.0f, bounds.getCentreY(), false });
        g.fillRoundedRectangle (bounds, radius);
    }
    else
    {
        g.setColour (juce::Colours::white.withAlpha (highlighted ? 0.16f : 0.08f));
        g.drawRoundedRectangle (bounds, radius, 1.0f);
    }
}

juce::Font BatiLookAndFeel::getTextButtonFont (juce::TextButton&, int buttonHeight)
{
    return juce::FontOptions (juce::jlimit (12.0f, 15.0f, (float) buttonHeight * 0.5f), juce::Font::bold);
}

void BatiLookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& button, bool, bool)
{
    g.setFont (getTextButtonFont (button, button.getHeight()));
    g.setColour (getButtonInk (button));
    g.drawFittedText (button.getButtonText(), button.getLocalBounds().reduced (4, 1), juce::Justification::centred, 1, 0.7f);
}

//== Sliders ======================================================================
void BatiLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height, float sliderPos,
                                        float startAngle, float endAngle, juce::Slider& slider)
{
    const auto bounds = juce::Rectangle<int> (x, y, width, height).toFloat();
    const auto size = juce::jmin (bounds.getWidth(), bounds.getHeight());
    const auto centre = bounds.getCentre();
    const auto arcWidth = juce::jlimit (2.5f, 4.0f, size * 0.085f);
    const auto arcRadius = size * 0.5f - arcWidth * 0.5f - 1.0f;
    const auto angle = startAngle + sliderPos * (endAngle - startAngle);
    const auto accent = slider.findColour (juce::Slider::rotarySliderFillColourId);
    const auto enabled = slider.isEnabled();

    // Track.
    juce::Path track;
    track.addCentredArc (centre.x, centre.y, arcRadius, arcRadius, 0.0f, startAngle, endAngle, true);
    g.setColour (slider.findColour (juce::Slider::rotarySliderOutlineColourId));
    g.strokePath (track, juce::PathStrokeType (arcWidth, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // Value: from the centre on knobs whose range goes through zero (EQ, filter, gain).
    const auto bipolar = slider.getMinimum() < 0.0 && slider.getMaximum() > 0.0;
    const auto zeroAngle = bipolar ? startAngle + (float) slider.valueToProportionOfLength (0.0) * (endAngle - startAngle)
                                   : startAngle;

    if (std::abs (angle - zeroAngle) > 0.02f)
    {
        juce::Path value;
        value.addCentredArc (centre.x, centre.y, arcRadius, arcRadius, 0.0f,
                             juce::jmin (zeroAngle, angle), juce::jmax (zeroAngle, angle), true);
        g.setColour (accent.withMultipliedAlpha (enabled ? 1.0f : 0.4f));
        g.strokePath (value, juce::PathStrokeType (arcWidth, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // Body.
    const auto bodyRadius = arcRadius - arcWidth * 0.5f - 2.5f;
    const auto body = juce::Rectangle<float> (bodyRadius * 2.0f, bodyRadius * 2.0f).withCentre (centre);
    g.setGradientFill ({ Palette::control.brighter (0.22f), centre.x, body.getY(),
                         Palette::control.darker (0.25f), centre.x, body.getBottom(), false });
    g.fillEllipse (body);
    g.setColour (juce::Colours::black.withAlpha (0.45f));
    g.drawEllipse (body, 1.0f);

    // Pointer.
    const auto pointerLength = bodyRadius * 0.62f;
    const auto thickness = juce::jlimit (2.0f, 3.0f, size * 0.07f);
    juce::Path pointer;
    pointer.addRoundedRectangle (-thickness * 0.5f, -bodyRadius + 2.0f, thickness, pointerLength, thickness * 0.5f);
    g.setColour (enabled ? juce::Colours::white : Palette::textDim);
    g.fillPath (pointer, juce::AffineTransform::rotation (angle).translated (centre.x, centre.y));
}

int BatiLookAndFeel::getSliderThumbRadius (juce::Slider& slider)
{
    // Half the length of the fader cap, so the cap stays inside the slider's bounds.
    if (slider.getSliderStyle() == juce::Slider::LinearVertical || slider.getSliderStyle() == juce::Slider::LinearHorizontal)
        return 10;

    return juce::LookAndFeel_V4::getSliderThumbRadius (slider);
}

void BatiLookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height, float sliderPos,
                                        float minSliderPos, float maxSliderPos, juce::Slider::SliderStyle style,
                                        juce::Slider& slider)
{
    if (style == juce::Slider::LinearBar || style == juce::Slider::LinearBarVertical)
    {
        const auto bounds = juce::Rectangle<int> (x, y, width, height).toFloat().reduced (0.5f);
        const auto radius = juce::jmin (Metrics::controlRadius, bounds.getHeight() * 0.5f);

        g.setColour (Palette::well);
        g.fillRoundedRectangle (bounds, radius);

        {
            juce::Graphics::ScopedSaveState state (g);
            juce::Path clip;
            clip.addRoundedRectangle (bounds, radius);
            g.reduceClipRegion (clip);
            g.setColour (slider.findColour (juce::Slider::trackColourId));
            g.fillRect (bounds.withRight (juce::jmax (bounds.getX(), sliderPos)));
        }

        g.setColour (juce::Colours::white.withAlpha (slider.isMouseOverOrDragging() ? 0.2f : 0.1f));
        g.drawRoundedRectangle (bounds, radius, 1.0f);
        return;
    }

    if (style != juce::Slider::LinearVertical && style != juce::Slider::LinearHorizontal)
    {
        juce::LookAndFeel_V4::drawLinearSlider (g, x, y, width, height, sliderPos, minSliderPos, maxSliderPos, style, slider);
        return;
    }

    const auto vertical = style == juce::Slider::LinearVertical;
    const auto bounds = juce::Rectangle<int> (x, y, width, height).toFloat();
    const auto trackWidth = 5.0f;
    const auto fillColour = slider.findColour (juce::Slider::trackColourId);
    const auto capColour = slider.findColour (juce::Slider::thumbColourId);

    // Groove.
    const auto groove = vertical ? juce::Rectangle<float> (trackWidth, bounds.getHeight()).withCentre (bounds.getCentre())
                                 : juce::Rectangle<float> (bounds.getWidth(), trackWidth).withCentre (bounds.getCentre());
    g.setColour (Palette::well);
    g.fillRoundedRectangle (groove, trackWidth * 0.5f);
    g.setColour (juce::Colours::white.withAlpha (0.08f));
    g.drawRoundedRectangle (groove, trackWidth * 0.5f, 1.0f);

    // Level below the cap (not on bipolar faders such as tempo and crossfader).
    const auto bipolar = slider.getMinimum() < 0.0 && slider.getMaximum() > 0.0;

    if (bipolar)
    {
        // Centre mark.
        g.setColour (Palette::textDim.withAlpha (0.7f));
        if (vertical)
            g.fillRect (bounds.getCentreX() - 9.0f, bounds.getCentreY() - 0.5f, 18.0f, 1.0f);
        else
            g.fillRect (bounds.getCentreX() - 0.5f, bounds.getCentreY() - 9.0f, 1.0f, 18.0f);
    }
    else if (! fillColour.isTransparent())
    {
        g.setColour (fillColour.withMultipliedAlpha (0.75f));
        g.fillRoundedRectangle (vertical ? groove.withTop (sliderPos) : groove.withRight (sliderPos), trackWidth * 0.5f);
    }

    // Cap.
    const auto capLength = 20.0f;
    const auto capBreadth = juce::jmin (vertical ? bounds.getWidth() : bounds.getHeight(), 30.0f) - 2.0f;
    const auto cap = vertical ? juce::Rectangle<float> (capBreadth, capLength).withCentre ({ bounds.getCentreX(), sliderPos })
                              : juce::Rectangle<float> (capLength, capBreadth).withCentre ({ sliderPos, bounds.getCentreY() });

    g.setColour (juce::Colours::black.withAlpha (0.35f));
    g.fillRoundedRectangle (cap.translated (0.0f, 1.5f), 3.5f);

    const auto capBase = juce::Colour (0xff596273);
    g.setGradientFill (vertical ? juce::ColourGradient (capBase.brighter (0.35f), 0.0f, cap.getY(), capBase.darker (0.25f), 0.0f, cap.getBottom(), false)
                                : juce::ColourGradient (capBase.brighter (0.35f), cap.getX(), 0.0f, capBase.darker (0.25f), cap.getRight(), 0.0f, false));
    g.fillRoundedRectangle (cap, 3.5f);
    g.setColour (juce::Colours::black.withAlpha (0.5f));
    g.drawRoundedRectangle (cap, 3.5f, 1.0f);

    g.setColour (capColour);
    if (vertical)
        g.fillRect (cap.getX() + 3.0f, cap.getCentreY() - 1.0f, cap.getWidth() - 6.0f, 2.0f);
    else
        g.fillRect (cap.getCentreX() - 1.0f, cap.getY() + 3.0f, 2.0f, cap.getHeight() - 6.0f);
}

juce::Label* BatiLookAndFeel::createSliderTextBox (juce::Slider& slider)
{
    auto* label = juce::LookAndFeel_V4::createSliderTextBox (slider);
    label->setFont (juce::FontOptions (13.0f, juce::Font::bold));
    label->setColour (juce::Label::outlineColourId, juce::Colours::transparentBlack);
    label->setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);
    return label;
}

//== Combo boxes ==================================================================
void BatiLookAndFeel::drawComboBox (juce::Graphics& g, int width, int height, bool, int, int, int, int, juce::ComboBox& box)
{
    const auto bounds = juce::Rectangle<int> (0, 0, width, height).toFloat().reduced (0.5f);
    const auto radius = juce::jmin (Metrics::controlRadius, bounds.getHeight() * 0.5f);

    g.setColour (box.findColour (juce::ComboBox::backgroundColourId));
    g.fillRoundedRectangle (bounds, radius);
    g.setColour (juce::Colours::white.withAlpha (box.isMouseOver (true) ? 0.16f : 0.08f));
    g.drawRoundedRectangle (bounds, radius, 1.0f);

    const auto arrow = juce::Rectangle<float> ((float) width - 18.0f, (float) height * 0.5f - 2.5f, 8.0f, 5.0f);
    juce::Path path;
    path.startNewSubPath (arrow.getTopLeft());
    path.lineTo (arrow.getCentreX(), arrow.getBottom());
    path.lineTo (arrow.getTopRight());
    g.setColour (box.findColour (juce::ComboBox::arrowColourId).withMultipliedAlpha (box.isEnabled() ? 1.0f : 0.3f));
    g.strokePath (path, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

juce::Font BatiLookAndFeel::getComboBoxFont (juce::ComboBox& box)
{
    return juce::FontOptions (juce::jlimit (12.0f, 15.0f, (float) box.getHeight() * 0.5f), juce::Font::bold);
}

void BatiLookAndFeel::positionComboBoxText (juce::ComboBox& box, juce::Label& label)
{
    label.setBounds (8, 1, box.getWidth() - 28, box.getHeight() - 2);
    label.setFont (getComboBoxFont (box));
}

//== Tooltips =====================================================================
juce::Rectangle<int> BatiLookAndFeel::getTooltipBounds (const juce::String& tipText, juce::Point<int> screenPos,
                                                        juce::Rectangle<int> parentArea)
{
    const auto layout = layoutTooltip (tipText);
    const auto w = (int) (layout.getWidth() + 20.0f);
    const auto h = (int) (layout.getHeight() + 12.0f);

    return juce::Rectangle<int> (screenPos.x > parentArea.getCentreX() ? screenPos.x - (w + 12) : screenPos.x + 24,
                                 screenPos.y > parentArea.getCentreY() ? screenPos.y - (h + 6)  : screenPos.y + 6,
                                 w, h)
             .constrainedWithin (parentArea);
}

void BatiLookAndFeel::drawTooltip (juce::Graphics& g, const juce::String& text, int width, int height)
{
    const auto bounds = juce::Rectangle<int> (width, height).toFloat();

    g.setColour (findColour (juce::TooltipWindow::backgroundColourId));
    g.fillRoundedRectangle (bounds, 5.0f);
    g.setColour (Palette::outline.brighter (0.3f));
    g.drawRoundedRectangle (bounds.reduced (0.5f), 5.0f, 1.0f);

    layoutTooltip (text).draw (g, bounds.reduced (10.0f, 6.0f));
}

//== Tables and menus =============================================================
void BatiLookAndFeel::drawTableHeaderBackground (juce::Graphics& g, juce::TableHeaderComponent& header)
{
    const auto bounds = header.getLocalBounds();
    g.setColour (Palette::panelLight);
    g.fillRect (bounds);
    g.setColour (Palette::outline);
    g.fillRect (bounds.withTop (bounds.getBottom() - 1));
}

void BatiLookAndFeel::drawTableHeaderColumn (juce::Graphics& g, juce::TableHeaderComponent&, const juce::String& columnName,
                                             int, int width, int height, bool isMouseOver, bool isMouseDown, int columnFlags)
{
    if (isMouseDown)
        g.fillAll (Palette::accent.withAlpha (0.2f));
    else if (isMouseOver)
        g.fillAll (juce::Colours::white.withAlpha (0.05f));

    auto area = juce::Rectangle<int> (width, height).reduced (6, 0);
    const auto sorted = (columnFlags & (juce::TableHeaderComponent::sortedForwards | juce::TableHeaderComponent::sortedBackwards)) != 0;

    if (sorted)
    {
        const auto arrow = area.removeFromRight (12).toFloat().withSizeKeepingCentre (8.0f, 5.0f);
        const auto up = (columnFlags & juce::TableHeaderComponent::sortedForwards) != 0;
        juce::Path path;
        path.addTriangle (arrow.getX(), up ? arrow.getBottom() : arrow.getY(),
                          arrow.getRight(), up ? arrow.getBottom() : arrow.getY(),
                          arrow.getCentreX(), up ? arrow.getY() : arrow.getBottom());
        g.setColour (Palette::accent);
        g.fillPath (path);
    }

    g.setColour (sorted ? Palette::text : Palette::textDim);
    g.setFont (juce::FontOptions (12.5f, juce::Font::bold));
    // toUpperCase leaves accented letters as they are on some systems ("TRANSICIóN").
    auto upper = columnName.toUpperCase();
    for (const auto* pair : { "\xc3\xa1\xc3\x81", "\xc3\xa9\xc3\x89", "\xc3\xad\xc3\x8d", "\xc3\xb3\xc3\x93",
                              "\xc3\xba\xc3\x9a", "\xc3\xb1\xc3\x91", "\xc3\xbc\xc3\x9c" })
    {
        const juce::String both = juce::String::fromUTF8 (pair);
        upper = upper.replace (both.substring (0, 1), both.substring (1, 2));
    }
    g.drawFittedText (upper, area, juce::Justification::centredLeft, 1);
}

void BatiLookAndFeel::drawPopupMenuBackground (juce::Graphics& g, int width, int height)
{
    g.fillAll (findColour (juce::PopupMenu::backgroundColourId));
    g.setColour (Palette::outline.brighter (0.2f));
    g.drawRect (0, 0, width, height);
}

} // namespace bati
