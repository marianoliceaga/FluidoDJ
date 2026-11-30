#include <juce_gui_basics/juce_gui_basics.h>

#include "audio/Deck.h"
#include "control/KeyMap.h"
#include "ui/BatiLookAndFeel.h"
#include "ui/KeyboardPanel.h"

namespace bati
{

class KeyMapTests : public juce::UnitTest
{
public:
    KeyMapTests() : juce::UnitTest ("KeyMap", "FluidoDJ") {}

    void runTest() override
    {
        const auto press = [] (int code, int mods = 0) { return KeyBinding::fromKeyPress (juce::KeyPress (code, juce::ModifierKeys (mods), 0)); };
        bool fine = false;

        beginTest ("Every action has a table entry in enum order");
        for (int i = 0; i < numActions; ++i)
            expect (getActionInfo ((Action) i).action == (Action) i);

        beginTest ("Default keys");
        KeyMap map;
        expect (map.findAction (press (' '), fine) == Action::playPause);
        expect (map.findAction (press ('c'), fine) == Action::cue);
        expect (map.findAction (press ('C'), fine) == Action::cue, "letters are case-insensitive");
        expect (map.findAction (press (juce::KeyPress::tabKey), fine) == Action::toggleFocus);
        expect (map.findAction (press (juce::KeyPress::F3Key), fine) == Action::volumeBDown);
        expect (map.findAction (press ('=', juce::ModifierKeys::ctrlModifier), fine) == Action::zoomIn);
        expect (! map.findAction (press ('='), fine).has_value(), "zoom needs Ctrl");

        beginTest ("No two default actions share a key");
        for (int i = 0; i < numActions; ++i)
            for (int j = i + 1; j < numActions; ++j)
                if (map.getBinding ((Action) i).isValid())
                    expect (! (map.getBinding ((Action) i) == map.getBinding ((Action) j)),
                            juce::String (getActionInfo ((Action) i).id) + " vs " + getActionInfo ((Action) j).id);

        beginTest ("Shift = fine only for actions that support it");
        expect (map.findAction (press ('w', juce::ModifierKeys::shiftModifier), fine) == Action::tempoUp);
        expect (fine);
        expect (! map.findAction (press (' ', juce::ModifierKeys::shiftModifier), fine).has_value());

        beginTest ("Reassigning a used key takes it from the other action");
        const auto previous = map.setBinding (Action::cue, press (' '));
        expect (previous == Action::playPause);
        expect (! map.getBinding (Action::playPause).isValid());
        expect (map.findAction (press (' '), fine) == Action::cue);

        beginTest ("XML round trip");
        map.setBinding (Action::killLow, press ('k', juce::ModifierKeys::altModifier));
        KeyMap copy;
        expect (copy.loadFromXml (*map.toXml()));
        for (int i = 0; i < numActions; ++i)
            expect (copy.getBinding ((Action) i) == map.getBinding ((Action) i), getActionInfo ((Action) i).id);

        beginTest ("Reset to defaults");
        copy.resetToDefaults();
        expect (copy.findAction (press (' '), fine) == Action::playPause);

        beginTest ("Descriptions");
        expectEquals (press ('f', juce::ModifierKeys::ctrlModifier).getDescription(), juce::String ("Ctrl + F"));
        expectEquals (press (' ').getDescription(), juce::String ("Space"));

        beginTest ("Tempo range and clamping");
        Deck deck;
        deck.setTempo (0.07);
        expectWithinAbsoluteError (deck.getTempo(), 0.07, 1e-9);
        deck.setTempo (0.2);
        expectWithinAbsoluteError (deck.getTempo(), 0.08, 1e-9, "clamped to ±8 %");
        deck.cycleTempoRange();
        expectWithinAbsoluteError (deck.getTempoRange(), 0.16, 1e-9);
        deck.setTempo (0.2);
        expectWithinAbsoluteError (deck.getTempo(), 0.16, 1e-9);
        deck.cycleTempoRange();
        deck.cycleTempoRange();
        expectWithinAbsoluteError (deck.getTempoRange(), 0.08, 1e-9, "cycles back to ±8 %");
        expectWithinAbsoluteError (deck.getTempo(), 0.08, 1e-9, "narrowing clamps the tempo");
    }
};

static KeyMapTests keyMapTests;

/** Renders the shortcut editor to a PNG when FLUIDODJ_SNAPSHOT_DIR is set, so its
    layout can be reviewed without opening the app. */
class KeyboardPanelSnapshot : public juce::UnitTest
{
public:
    KeyboardPanelSnapshot() : juce::UnitTest ("KeyboardPanel snapshot", "FluidoDJ") {}

    void runTest() override
    {
        beginTest ("Snapshot");
        const auto dir = juce::SystemStats::getEnvironmentVariable ("FLUIDODJ_SNAPSHOT_DIR", {});

        if (dir.isEmpty())
            return;

        BatiLookAndFeel lookAndFeel;
        juce::LookAndFeel::setDefaultLookAndFeel (&lookAndFeel);
        {
            KeyMap map;
            KeyboardPanel panel (map);
            panel.setSize (680, 560);

            juce::Image image (juce::Image::ARGB, 680, 560, true);
            {
                juce::Graphics g (image);
                g.fillAll (Palette::panel);
                panel.paintEntireComponent (g, true);
            }

            juce::FileOutputStream out (juce::File (dir).getChildFile ("keyboard_panel.png"));
            out.setPosition (0);
            out.truncate();
            expect (juce::PNGImageFormat().writeImageToStream (image, out));
        }
        juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
    }
};

static KeyboardPanelSnapshot keyboardPanelSnapshot;

} // namespace bati
