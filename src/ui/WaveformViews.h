#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "app/Settings.h"
#include "audio/Deck.h"
#include "ui/Controls.h"

#include <functional>

namespace bati
{

/** Zoom of the scrolling waveforms, shared by both decks. */
class WaveformZoom : public juce::ChangeBroadcaster
{
public:
    static constexpr double minSeconds = 1.0, maxSeconds = 64.0, defaultSeconds = 8.0;

    double getSecondsVisible() const { return secondsVisible; }
    void zoomIn()  { setSecondsVisible (secondsVisible / step); }
    void zoomOut() { setSecondsVisible (secondsVisible * step); }
    void setSecondsVisible (double seconds);

private:
    static constexpr double step = 1.25;
    double secondsVisible = defaultSeconds;
};

/** Whole-track waveform. Click or drag to jump to a position. The strip at the bottom shows
    the phrases (right-click one to correct it), the line at the top the vocals. */
class WaveformOverview : public juce::Component,
                         private juce::ChangeListener,
                         private juce::Timer
{
public:
    WaveformOverview (Deck&, const Settings&, juce::Colour accent);
    ~WaveformOverview() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;

    /** Hint shown while no track is loaded. */
    void setEmptyText (const juce::String& text) { emptyText = text; repaint(); }

    /** One drawn column: outer (peak) and inner (loudness) half-heights 0..1 and its colour. */
    struct Column { float peak, rms; juce::Colour colour; };

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;
    void buildColumns();
    void seekTo (float x);

    Deck& deck;
    const Settings& settings;
    const juce::Colour accent;
    juce::String emptyText;
    bool menuShown = false; // by the mouse button that is down: it must not seek
    std::vector<Column> columns;
    LoadedTrack::Ptr imageTrack;
    float lastPlayheadX = -1.0f;
};

/** Zoomed waveform that scrolls past a fixed playhead in the centre.
    Drag: scratch when paused, nudge when playing. Mouse wheel: zoom. Phrases and vocals as
    in WaveformOverview. */
class ScrollingWaveform : public juce::Component,
                          private juce::ChangeListener
{
public:
    ScrollingWaveform (Deck&, WaveformZoom&, const Settings&, juce::Colour accent, juce::String deckName);
    ~ScrollingWaveform() override;

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    void setEmptyText (const juce::String& text);

    /** Marks the waveform of the deck with keyboard focus. */
    void setFocused (bool);

    std::function<void()> onClicked;

private:
    enum class DragMode { none, scratch, nudge };

    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    double secondsPerPixel() const;
    /** Height of the phrase strip: 0 when there is nothing to show in it. */
    float phraseStripHeight() const;

    Deck& deck;
    WaveformZoom& zoom;
    const Settings& settings;
    const juce::Colour accent;
    const juce::String deckName;
    juce::String emptyText;
    bool focused = false;

    // Redraw on every screen refresh while the position is moving.
    double lastPaintedPosition = -1.0;
    juce::VBlankAttachment vblank { this, [this]
    {
        const auto now = deck.getDisplayPositionSeconds();
        if (now != lastPaintedPosition)
        {
            lastPaintedPosition = now;
            repaint();
        }
    } };

    DragMode dragMode = DragMode::none;
    double dragStartSeconds = 0.0;

    // The waveform is rendered at the screen's pixel resolution into this image.
    juce::Image image;
    std::vector<juce::uint32> columnBright, columnDim;
    std::vector<float> columnPeak, columnRms;
};

/** Top area: the two scrolling waveforms (A above B) with zoom buttons. */
class WaveformArea : public juce::Component,
                     private juce::ChangeListener
{
public:
    WaveformArea (Deck& deckA, Deck& deckB, WaveformZoom&, Settings&);
    ~WaveformArea() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    /** Re-applies texts after a language change. */
    void retranslate();

    void setFocusedDeck (int deck);
    std::function<void (int deck)> onDeckClicked;

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;

    WaveformZoom& zoom;
    Settings& settings;
    ScrollingWaveform waveA, waveB;
    IconButton zoomInButton, zoomOutButton;
    juce::Label zoomLabel;
};

} // namespace bati
