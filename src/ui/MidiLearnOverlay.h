#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "control/MidiController.h"

namespace bati
{

/** Covers the main window while MIDI LEARN is on: outlines every learnable control
    (green = assigned), a click selects the control to learn, a right-click removes
    its assignment. Clicks never reach the controls underneath. */
class MidiLearnOverlay : public juce::Component,
                         private juce::Timer
{
public:
    MidiLearnOverlay (juce::Component& content, MidiController&);

    /** Components the overlay lets through (the LEARN button itself). */
    void setPassThrough (juce::Component* c) { passThrough = c; }

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;

    void refresh() { repaint(); }

private:
    void timerCallback() override { repaint(); }
    juce::Component* findControlAt (juce::Point<int>);
    void collect (juce::Component&, juce::Array<juce::Component*>&) const;

    juce::Component& content;
    MidiController& midi;
    juce::Component* passThrough = nullptr;
};

} // namespace bati
