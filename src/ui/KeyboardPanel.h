#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "control/KeyMap.h"

#include <optional>

namespace bati
{

/** Keyboard tab: one row per action with its key, "Change" (press a key) and "Clear".
    Profiles can be exported and imported as files. */
class KeyboardPanel : public juce::Component,
                      private juce::ChangeListener
{
public:
    explicit KeyboardPanel (KeyMap&);
    ~KeyboardPanel() override;

    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    class Row;

    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void startCapture (Action);
    void stopCapture();
    void refreshRows();
    void exportProfile();
    void importProfile();

    KeyMap& keyMap;
    juce::Viewport viewport;
    juce::Component rowsHolder;
    juce::OwnedArray<juce::Component> rows;
    juce::Label status;
    juce::TextButton resetButton, exportButton, importButton;
    std::unique_ptr<juce::FileChooser> chooser;

    std::optional<Action> capturing;
};

} // namespace bati
