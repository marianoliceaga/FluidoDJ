#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "app/Settings.h"
#include "library/MusicalKey.h"

#include <atomic>
#include <functional>
#include <vector>

namespace bati
{

/** Marks a control as MIDI-learnable: id is an action id ("deck.play") or a parameter
    id ("mixer.volume"), deck is 0/1 or -1 for global. */
void setMidiTarget (juce::Component&, const juce::String& id, int deck = -1);

/** The learnable target of a component or its nearest marked parent ("" if none). */
std::pair<juce::String, int> findMidiTarget (const juce::Component*);

/** Icons drawn as paths in a 1 x 1 box. */
namespace Icons
{
    juce::Path play();
    juce::Path pause();
    juce::Path cueMarker();
    juce::Path load();
    juce::Path lock();
    juce::Path headphones();
    juce::Path gear();
    juce::Path list();
    juce::Path record();
    juce::Path loop();
    juce::Path jumpBack();
    juce::Path jumpForward();
    juce::Path grid();
    juce::Path chevronDown();
    juce::Path chevronUp();
    juce::Path midi();
    juce::Path info();
    juce::Path book();
    juce::Path zoomIn();
    juce::Path zoomOut();

    /** Fills the icon, scaled to the largest square that fits the area and centred. */
    void draw (juce::Graphics&, const juce::Path& icon, juce::Rectangle<float> area, juce::Colour);
}

/** A text button that can also show an icon (before the text, or alone). */
class IconButton : public juce::TextButton
{
public:
    IconButton() = default;

    void setIcon (juce::Path newIcon) { icon = std::move (newIcon); repaint(); }
    void paintButton (juce::Graphics&, bool highlighted, bool down) override;

private:
    juce::Path icon;
};

/** Rotary knob: vertical drag, double-click resets to the default, no mouse wheel. */
void setupKnob (juce::Slider&, double min, double max, double defaultValue,
                std::function<juce::String (double)> formatValue = {});

/** Linear fader with the same mouse behaviour as knobs. */
void setupFader (juce::Slider&, juce::Slider::SliderStyle, double min, double max, double defaultValue);

/** Keeps sliders and toggle buttons in sync with engine parameters in both directions:
    user changes are written to the parameter, and changes made elsewhere (keyboard,
    MIDI) are shown on the control. */
class ParameterSync : private juce::Timer
{
public:
    ParameterSync();

    void bind (juce::Slider&, std::atomic<float>&);
    void bind (juce::Button&, std::atomic<bool>&);

private:
    void timerCallback() override;

    struct SliderLink { juce::Slider* slider; std::atomic<float>* value; };
    struct ButtonLink { juce::Button* button; std::atomic<bool>* value; };
    std::vector<SliderLink> sliders;
    std::vector<ButtonLink> buttons;
};

/** Big transport button drawn with an icon: play/pause, or a text label (CUE). */
class TransportButton : public juce::Button
{
public:
    enum class Kind { playPause, cue };

    TransportButton (Kind, juce::Colour activeColour);

    /** Lit state (playing / previewing); independent of the toggle state. */
    void setLit (bool);

    std::function<void()> onPress, onRelease;

    void paintButton (juce::Graphics&, bool isHighlighted, bool isDown) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    Kind kind;
    juce::Colour activeColour;
    bool lit = false;
};

/** Musical key shown as a chip in its Camelot colour, in the user's notation. */
class KeyChip : public juce::Component,
                public juce::SettableTooltipClient
{
public:
    explicit KeyChip (Settings& s) : settings (s) {}

    void setKey (MusicalKey newKey) { if (newKey != key) { key = newKey; repaint(); } }
    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent& e) override { if (onClick != nullptr && ! e.mods.isPopupMenu()) onClick(); }

    std::function<void()> onClick;

private:
    Settings& settings;
    MusicalKey key;
};

/** Phase meter: a bar from the centre showing how far the deck's beats are ahead
    (right) or behind (left) of the master, up to half a beat each way. */
class PhaseMeter : public juce::Component,
                   public juce::SettableTooltipClient
{
public:
    explicit PhaseMeter (juce::Colour c) : colour (c) {}

    void setDifference (double beats)
    {
        if (std::isnan (beats) != std::isnan (difference) || std::abs (beats - difference) > 0.002)
        {
            difference = beats;
            repaint();
        }
    }

    void paint (juce::Graphics&) override;

private:
    juce::Colour colour;
    double difference = std::numeric_limits<double>::quiet_NaN();
};

/** Segmented peak meter fed by a polling function; horizontal when wider than tall. */
class LevelMeter : public juce::Component,
                   public juce::SettableTooltipClient,
                   private juce::Timer
{
public:
    explicit LevelMeter (std::function<float()> peakSource);

    void paint (juce::Graphics&) override;

private:
    void timerCallback() override;

    std::function<float()> source;
    float level = 0.0f;
};

} // namespace bati
