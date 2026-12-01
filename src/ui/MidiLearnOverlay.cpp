#include "ui/MidiLearnOverlay.h"

#include "ui/BatiLookAndFeel.h"
#include "ui/Controls.h"

namespace bati
{

namespace
{
    const juce::Colour learnColour { 0xffffd34d };
}

MidiLearnOverlay::MidiLearnOverlay (juce::Component& c, MidiController& m)
    : content (c), midi (m)
{
    setWantsKeyboardFocus (false);
    startTimerHz (4);
}

void MidiLearnOverlay::collect (juce::Component& parent, juce::Array<juce::Component*>& found) const
{
    for (auto* child : parent.getChildren())
    {
        if (child == this || ! child->isShowing())
            continue;

        if (child->getProperties().contains ("midiTarget"))
            found.add (child);
        else
            collect (*child, found);
    }
}

void MidiLearnOverlay::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colours::black.withAlpha (0.25f));

    juce::Array<juce::Component*> controls;
    collect (content, controls);

    const auto& selected = midi.getLearnTarget();

    for (auto* c : controls)
    {
        const auto [id, deck] = findMidiTarget (c);
        const MidiTarget target { id, deck };
        const auto r = getLocalArea (c, c->getLocalBounds()).toFloat().expanded (2.0f);
        const auto mapping = midi.describeMapping (target);

        if (target == selected)
        {
            g.setColour (learnColour.withAlpha (0.35f));
            g.fillRoundedRectangle (r, 3.0f);
            g.setColour (learnColour);
            g.drawRoundedRectangle (r, 3.0f, 2.5f);
        }
        else
        {
            g.setColour (mapping.isNotEmpty() ? Palette::accent.withAlpha (0.28f) : juce::Colours::white.withAlpha (0.06f));
            g.fillRoundedRectangle (r, 3.0f);
            g.setColour (mapping.isNotEmpty() ? Palette::accent : juce::Colours::white.withAlpha (0.45f));
            g.drawRoundedRectangle (r, 3.0f, 1.2f);
        }
    }

    // Help line at the bottom.
    auto banner = getLocalBounds().removeFromBottom (30).reduced (8, 3);
    g.setColour (juce::Colours::black.withAlpha (0.8f));
    g.fillRoundedRectangle (banner.toFloat(), 4.0f);
    g.setColour (learnColour);
    g.setFont (juce::FontOptions (14.0f, juce::Font::bold));

    juce::String text;
    if (selected.isValid())
    {
        const auto current = midi.describeMapping (selected);
        text = TRANS ("Move a knob, fader or button on the controller")
             + (current.isNotEmpty() ? "  (" + TRANS ("now:") + " " + current + ")" : juce::String());
    }
    else
    {
        text = TRANS ("MIDI LEARN: click a control (or press its key), then move the controller. Right-click removes. Click LEARN to finish.");
    }

    g.drawFittedText (text, banner.reduced (8, 0), juce::Justification::centred, 1);
}

juce::Component* MidiLearnOverlay::findControlAt (juce::Point<int> position)
{
    setInterceptsMouseClicks (false, false);
    auto* hit = content.getComponentAt (content.getLocalPoint (this, position));
    setInterceptsMouseClicks (true, true);
    return hit;
}

void MidiLearnOverlay::mouseDown (const juce::MouseEvent& e)
{
    auto* hit = findControlAt (e.getPosition());

    if (passThrough != nullptr && hit != nullptr && (hit == passThrough || passThrough->isParentOf (hit)))
    {
        midi.setLearning (false);
        return;
    }

    const auto [id, deck] = findMidiTarget (hit);
    if (id.isEmpty())
        return;

    if (e.mods.isPopupMenu())
        midi.clearTarget ({ id, deck });
    else
        midi.selectLearnTarget ({ id, deck });

    repaint();
}

} // namespace bati
