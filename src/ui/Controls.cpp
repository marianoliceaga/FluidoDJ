#include "ui/Controls.h"

#include "ui/BatiLookAndFeel.h"

namespace bati
{

namespace
{
    void setupCommon (juce::Slider& slider, double min, double max, double defaultValue)
    {
        slider.setRange (min, max);
        slider.setValue (defaultValue, juce::dontSendNotification);
        slider.setDoubleClickReturnValue (true, defaultValue);
        slider.setScrollWheelEnabled (false);
        slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        slider.setPopupDisplayEnabled (true, true, nullptr);
    }
}

void setupKnob (juce::Slider& slider, double min, double max, double defaultValue,
                std::function<juce::String (double)> formatValue)
{
    slider.setSliderStyle (juce::Slider::RotaryVerticalDrag);
    slider.setMouseDragSensitivity (180);
    setupCommon (slider, min, max, defaultValue);

    // Knobs whose range goes through zero (EQ, gain) have zero at 12 o'clock.
    if (min < 0.0 && max > 0.0 && ! juce::approximatelyEqual (-min, max))
    {
        slider.setSkewFactorFromMidPoint (0.0);
        slider.setValue (defaultValue, juce::dontSendNotification);
    }

    if (formatValue != nullptr)
        slider.textFromValueFunction = std::move (formatValue);
}

void setMidiTarget (juce::Component& c, const juce::String& id, int deck)
{
    c.getProperties().set ("midiTarget", id);
    c.getProperties().set ("midiDeck", deck);
}

std::pair<juce::String, int> findMidiTarget (const juce::Component* c)
{
    for (; c != nullptr; c = c->getParentComponent())
        if (c->getProperties().contains ("midiTarget"))
            return { c->getProperties()["midiTarget"].toString(), (int) c->getProperties()["midiDeck"] };

    return { {}, -1 };
}

void setupFader (juce::Slider& slider, juce::Slider::SliderStyle style, double min, double max, double defaultValue)
{
    slider.setSliderStyle (style);
    setupCommon (slider, min, max, defaultValue);
    slider.textFromValueFunction = [] (double value) { return juce::String (juce::roundToInt (value * 100.0)) + " %"; };
}

//==============================================================================
ParameterSync::ParameterSync()
{
    startTimerHz (30);
}

void ParameterSync::bind (juce::Slider& slider, std::atomic<float>& value)
{
    slider.setValue (value.load(), juce::dontSendNotification);
    slider.onValueChange = [&slider, &value] { value = (float) slider.getValue(); };
    sliders.push_back ({ &slider, &value });
}

void ParameterSync::bind (juce::Button& button, std::atomic<bool>& value)
{
    button.setClickingTogglesState (true);
    button.setToggleState (value.load(), juce::dontSendNotification);
    button.onClick = [&button, &value] { value = button.getToggleState(); };
    buttons.push_back ({ &button, &value });
}

void ParameterSync::timerCallback()
{
    for (const auto& link : sliders)
    {
        const auto current = (double) link.value->load();

        if (! link.slider->isMouseButtonDown() && std::abs (link.slider->getValue() - current) > 1.0e-6)
            link.slider->setValue (current, juce::dontSendNotification);
    }

    for (const auto& link : buttons)
        if (link.button->getToggleState() != link.value->load())
            link.button->setToggleState (link.value->load(), juce::dontSendNotification);
}

//==============================================================================
namespace Icons
{
    namespace
    {
        constexpr float pi = juce::MathConstants<float>::pi;

        juce::Path stroked (const juce::Path& line, float thickness)
        {
            juce::Path result;
            juce::PathStrokeType (thickness, juce::PathStrokeType::curved, juce::PathStrokeType::rounded).createStrokedPath (result, line);
            return result;
        }
    }

    void draw (juce::Graphics& g, const juce::Path& icon, juce::Rectangle<float> area, juce::Colour colour)
    {
        const auto size = juce::jmin (area.getWidth(), area.getHeight());
        const auto box = area.withSizeKeepingCentre (size, size);
        g.setColour (colour);
        g.fillPath (icon, juce::AffineTransform::scale (size).translated (box.getX(), box.getY()));
    }

    juce::Path play()
    {
        juce::Path p;
        p.addTriangle (0.14f, 0.04f, 0.14f, 0.96f, 0.94f, 0.5f);
        return p.createPathWithRoundedCorners (0.08f);
    }

    juce::Path pause()
    {
        juce::Path p;
        p.addRoundedRectangle (0.12f, 0.06f, 0.28f, 0.88f, 0.06f);
        p.addRoundedRectangle (0.60f, 0.06f, 0.28f, 0.88f, 0.06f);
        return p;
    }

    juce::Path cueMarker()
    {
        juce::Path p;
        p.addTriangle (0.08f, 0.1f, 0.92f, 0.1f, 0.5f, 0.74f);
        p = p.createPathWithRoundedCorners (0.06f);
        p.addRoundedRectangle (0.44f, 0.56f, 0.12f, 0.4f, 0.05f);
        return p;
    }

    juce::Path load()
    {
        juce::Path p;
        p.addTriangle (0.12f, 0.58f, 0.88f, 0.58f, 0.5f, 0.1f);
        p = p.createPathWithRoundedCorners (0.06f);
        p.addRoundedRectangle (0.12f, 0.72f, 0.76f, 0.16f, 0.05f);
        return p;
    }

    juce::Path lock()
    {
        juce::Path shackle;
        shackle.startNewSubPath (0.3f, 0.5f);
        shackle.lineTo (0.3f, 0.34f);
        shackle.addCentredArc (0.5f, 0.34f, 0.2f, 0.2f, 0.0f, -pi * 0.5f, pi * 0.5f, false);
        shackle.lineTo (0.7f, 0.5f);

        auto p = stroked (shackle, 0.11f);
        p.addRoundedRectangle (0.16f, 0.46f, 0.68f, 0.48f, 0.09f);
        return p;
    }

    juce::Path headphones()
    {
        juce::Path band;
        band.addCentredArc (0.5f, 0.56f, 0.37f, 0.4f, 0.0f, -pi * 0.5f, pi * 0.5f, true);

        auto p = stroked (band, 0.1f);
        p.addRoundedRectangle (0.04f, 0.52f, 0.24f, 0.4f, 0.09f);
        p.addRoundedRectangle (0.72f, 0.52f, 0.24f, 0.4f, 0.09f);
        return p;
    }

    juce::Path gear()
    {
        // Even-odd fill: the hole is cut out of the toothed body.
        juce::Path p;
        p.addStar ({ 0.5f, 0.5f }, 8, 0.36f, 0.49f);
        p = p.createPathWithRoundedCorners (0.05f);
        p.addEllipse (0.34f, 0.34f, 0.32f, 0.32f);
        p.setUsingNonZeroWinding (false);
        return p;
    }

    juce::Path list()
    {
        juce::Path p;
        for (auto y : { 0.16f, 0.43f, 0.70f })
        {
            p.addRoundedRectangle (0.06f, y, 0.14f, 0.14f, 0.05f);
            p.addRoundedRectangle (0.3f, y, 0.64f, 0.14f, 0.05f);
        }
        return p;
    }

    juce::Path record()
    {
        juce::Path p;
        p.addEllipse (0.12f, 0.12f, 0.76f, 0.76f);
        return p;
    }

    juce::Path loop()
    {
        juce::Path arc;
        arc.addCentredArc (0.5f, 0.54f, 0.34f, 0.34f, 0.0f, pi * 0.3f, pi * 2.0f, true);
        auto p = stroked (arc, 0.11f);
        p.addTriangle (0.48f, 0.0f, 0.48f, 0.4f, 0.8f, 0.2f);
        return p;
    }

    juce::Path jumpBack()
    {
        juce::Path line;
        for (auto x : { 0.5f, 0.9f })
        {
            line.startNewSubPath (x, 0.14f);
            line.lineTo (x - 0.36f, 0.5f);
            line.lineTo (x, 0.86f);
        }
        return stroked (line, 0.13f);
    }

    juce::Path jumpForward()
    {
        auto p = jumpBack();
        p.applyTransform (juce::AffineTransform::scale (-1.0f, 1.0f).translated (1.0f, 0.0f));
        return p;
    }

    juce::Path grid()
    {
        juce::Path p;
        p.addRoundedRectangle (0.06f, 0.08f, 0.1f, 0.84f, 0.04f);
        p.addRoundedRectangle (0.32f, 0.34f, 0.08f, 0.58f, 0.04f);
        p.addRoundedRectangle (0.56f, 0.34f, 0.08f, 0.58f, 0.04f);
        p.addRoundedRectangle (0.80f, 0.34f, 0.08f, 0.58f, 0.04f);
        return p;
    }

    juce::Path chevronDown()
    {
        juce::Path line;
        line.startNewSubPath (0.16f, 0.34f);
        line.lineTo (0.5f, 0.68f);
        line.lineTo (0.84f, 0.34f);
        return stroked (line, 0.13f);
    }

    juce::Path chevronUp()
    {
        auto p = chevronDown();
        p.applyTransform (juce::AffineTransform::scale (1.0f, -1.0f).translated (0.0f, 1.0f));
        return p;
    }

    juce::Path midi()
    {
        juce::Path ring;
        ring.addEllipse (0.07f, 0.07f, 0.86f, 0.86f);
        auto p = stroked (ring, 0.1f);

        // Five pins on the lower half, like a DIN socket.
        for (int i = 0; i < 5; ++i)
        {
            const auto angle = pi * (float) i / 4.0f;
            const auto x = 0.5f + 0.24f * std::cos (angle);
            const auto y = 0.48f + 0.24f * std::sin (angle);
            p.addEllipse (x - 0.065f, y - 0.065f, 0.13f, 0.13f);
        }
        return p;
    }

    juce::Path info()
    {
        // Even-odd fill: an "i" cut out of a disc.
        juce::Path p;
        p.addEllipse (0.05f, 0.05f, 0.9f, 0.9f);
        p.addEllipse (0.43f, 0.2f, 0.14f, 0.14f);
        p.addRoundedRectangle (0.43f, 0.42f, 0.14f, 0.38f, 0.05f);
        p.setUsingNonZeroWinding (false);
        return p;
    }

    juce::Path book()
    {
        // An open book: two pages leaning on the spine.
        juce::Path p;
        p.startNewSubPath (0.04f, 0.18f);
        p.lineTo (0.46f, 0.26f);
        p.lineTo (0.46f, 0.90f);
        p.lineTo (0.04f, 0.82f);
        p.closeSubPath();
        p.startNewSubPath (0.96f, 0.18f);
        p.lineTo (0.54f, 0.26f);
        p.lineTo (0.54f, 0.90f);
        p.lineTo (0.96f, 0.82f);
        p.closeSubPath();
        return p;
    }

    juce::Path zoomIn()
    {
        juce::Path p;
        p.addRoundedRectangle (0.1f, 0.42f, 0.8f, 0.16f, 0.06f);
        p.addRoundedRectangle (0.42f, 0.1f, 0.16f, 0.8f, 0.06f);
        return p;
    }

    juce::Path zoomOut()
    {
        juce::Path p;
        p.addRoundedRectangle (0.1f, 0.42f, 0.8f, 0.16f, 0.06f);
        return p;
    }
}

//==============================================================================
void IconButton::paintButton (juce::Graphics& g, bool highlighted, bool down)
{
    auto& lf = getLookAndFeel();
    lf.drawButtonBackground (g, *this, findColour (getToggleState() ? buttonOnColourId : buttonColourId), highlighted, down);

    if (icon.isEmpty())
    {
        lf.drawButtonText (g, *this, highlighted, down);
        return;
    }

    const auto ink = BatiLookAndFeel::getButtonInk (*this);
    const auto bounds = getLocalBounds().toFloat();
    const auto text = getButtonText();
    const auto iconSize = juce::jlimit (9.0f, 18.0f, bounds.getHeight() * 0.48f);

    if (text.isEmpty())
    {
        Icons::draw (g, icon, bounds.withSizeKeepingCentre (iconSize, iconSize), ink);
        return;
    }

    const auto font = lf.getTextButtonFont (*this, getHeight());
    const auto gap = 6.0f;
    const auto available = bounds.getWidth() - 8.0f - iconSize - gap;
    const auto textWidth = juce::jmin (available, juce::GlyphArrangement::getStringWidth (font, text) + 1.0f);
    auto content = bounds.withSizeKeepingCentre (iconSize + gap + textWidth, bounds.getHeight());

    Icons::draw (g, icon, content.removeFromLeft (iconSize).withSizeKeepingCentre (iconSize, iconSize), ink);
    content.removeFromLeft (gap);
    g.setColour (ink);
    g.setFont (font);
    g.drawFittedText (text, content.toNearestInt(), juce::Justification::centredLeft, 1, 0.7f);
}

//==============================================================================
TransportButton::TransportButton (Kind k, juce::Colour colour)
    : juce::Button (k == Kind::cue ? "Cue" : "Play"), kind (k), activeColour (colour)
{
}

void TransportButton::setLit (bool shouldBeLit)
{
    if (lit != shouldBeLit)
    {
        lit = shouldBeLit;
        repaint();
    }
}

void TransportButton::mouseDown (const juce::MouseEvent& e)
{
    juce::Button::mouseDown (e);
    if (onPress != nullptr)
        onPress();
}

void TransportButton::mouseUp (const juce::MouseEvent& e)
{
    juce::Button::mouseUp (e);
    if (onRelease != nullptr)
        onRelease();
}

void TransportButton::paintButton (juce::Graphics& g, bool isHighlighted, bool isDown)
{
    const auto bounds = getLocalBounds().toFloat().reduced (1.0f);
    const auto radius = 8.0f;

    auto fill = lit ? activeColour : Palette::control;
    if (isDown)             fill = fill.darker (0.2f);
    else if (isHighlighted) fill = fill.brighter (lit ? 0.1f : 0.16f);

    g.setColour (fill);
    g.fillRoundedRectangle (bounds, radius);

    if (lit)
    {
        g.setGradientFill ({ juce::Colours::white.withAlpha (0.2f), 0.0f, bounds.getY(),
                             juce::Colours::transparentWhite, 0.0f, bounds.getCentreY(), false });
        g.fillRoundedRectangle (bounds, radius);
    }

    g.setColour (lit ? activeColour.brighter (0.4f) : activeColour.withAlpha (isHighlighted ? 0.95f : 0.7f));
    g.drawRoundedRectangle (bounds, radius, 1.6f);

    const auto ink = lit ? Palette::background : activeColour;
    const auto iconSize = juce::jlimit (12.0f, 24.0f, bounds.getHeight() * 0.42f);

    if (kind == Kind::playPause)
    {
        Icons::draw (g, lit ? Icons::pause() : Icons::play(), bounds.withSizeKeepingCentre (iconSize, iconSize), ink);
    }
    else
    {
        const juce::Font font (juce::FontOptions (juce::jlimit (14.0f, 20.0f, bounds.getHeight() * 0.42f), juce::Font::bold));
        const auto textWidth = juce::GlyphArrangement::getStringWidth (font, "CUE") + 1.0f;
        const auto markerSize = iconSize * 0.72f;
        auto content = bounds.withSizeKeepingCentre (markerSize + 7.0f + textWidth, bounds.getHeight());

        Icons::draw (g, Icons::cueMarker(), content.removeFromLeft (markerSize).withSizeKeepingCentre (markerSize, markerSize), ink);
        g.setColour (ink);
        g.setFont (font);
        g.drawText ("CUE", content, juce::Justification::centredRight);
    }
}

//==============================================================================
void KeyChip::paint (juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat();

    if (! key.isValid())
    {
        g.setColour (Palette::outline);
        g.drawRoundedRectangle (area.reduced (0.5f), 5.0f, 1.0f);
        g.setColour (Palette::textDim);
        g.setFont (juce::FontOptions (13.0f));
        g.drawText ("--", area, juce::Justification::centred);
        return;
    }

    g.setColour (key.getColour());
    g.fillRoundedRectangle (area, 5.0f);
    g.setColour (Palette::background);
    g.setFont (juce::FontOptions (14.0f, juce::Font::bold));
    g.drawText (key.toString (settings.getKeyNotation()), area, juce::Justification::centred);
}

//==============================================================================
void PhaseMeter::paint (juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat();
    g.setColour (Palette::well);
    g.fillRoundedRectangle (area, 2.0f);

    const auto centre = area.getCentreX();
    g.setColour (Palette::outline.brighter (0.3f));
    g.fillRect (centre - 0.5f, area.getY(), 1.0f, area.getHeight());

    if (std::isnan (difference))
        return;

    // The follower is behind when the difference is positive: show it to the left.
    const auto x = centre - (float) (difference / 0.5) * area.getWidth() * 0.5f;
    const auto inPhase = std::abs (difference) < 0.01; // within 1 % of a beat
    g.setColour (inPhase ? Palette::accent : colour);
    g.fillRect (juce::Rectangle<float>::leftTopRightBottom (juce::jmin (centre, x), area.getY() + 1.0f,
                                                            juce::jmax (centre, x) + 1.0f, area.getBottom() - 1.0f));
}

//==============================================================================
LevelMeter::LevelMeter (std::function<float()> peakSource)
    : source (std::move (peakSource))
{
    startTimerHz (30);
}

void LevelMeter::timerCallback()
{
    const auto peak = source != nullptr ? source() : 0.0f;
    const auto decayed = level * 0.85f;
    const auto next = juce::jmax (peak, decayed);

    if (std::abs (next - level) > 0.001f)
    {
        level = next;
        repaint();
    }
}

void LevelMeter::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    const auto horizontal = bounds.getWidth() > bounds.getHeight();
    const auto length = horizontal ? bounds.getWidth() : bounds.getHeight();

    g.setColour (Palette::well);
    g.fillRoundedRectangle (bounds, 2.5f);

    // -48 dB .. +3 dB over the meter, in LED-like segments.
    constexpr float minDb = -48.0f, maxDb = 3.0f;
    const auto db = juce::Decibels::gainToDecibels (level, minDb);
    const auto proportion = juce::jlimit (0.0f, 1.0f, (db - minDb) / (maxDb - minDb));

    const auto segment = 4.0f, gap = 1.0f;
    const auto count = juce::jmax (1, (int) ((length - 2.0f + gap) / segment));
    const auto lit = (int) std::ceil (proportion * (float) count - 0.001f);

    for (int i = 0; i < count; ++i)
    {
        const auto segmentDb = minDb + (maxDb - minDb) * ((float) i + 0.5f) / (float) count;
        const auto colour = segmentDb > 0.0f  ? Palette::record
                          : segmentDb > -6.0f ? juce::Colour (0xffffb02e)
                                              : Palette::accent;
        const auto start = 1.0f + (float) i * segment;

        g.setColour (i < lit ? colour : colour.withAlpha (0.1f));
        g.fillRect (horizontal ? juce::Rectangle<float> (bounds.getX() + start, bounds.getY() + 1.0f, segment - gap, bounds.getHeight() - 2.0f)
                               : juce::Rectangle<float> (bounds.getX() + 1.0f, bounds.getBottom() - start - (segment - gap),
                                                         bounds.getWidth() - 2.0f, segment - gap));
    }
}

} // namespace bati
