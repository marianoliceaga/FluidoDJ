#include "ui/KeyboardPanel.h"

#include "ui/BatiLookAndFeel.h"

namespace bati
{

namespace
{
    constexpr int rowHeight = 30;
    const char* const profileExtension = "*.batikeys";
}

//== KeyboardPanel ===============================================================
class KeyboardPanel::Row : public juce::Component
{
public:
    Row (KeyboardPanel& p, std::optional<Action> a, const juce::String& text)
        : panel (p), action (a)
    {
        name.setText (text, juce::dontSendNotification);
        addAndMakeVisible (name);

        if (! action.has_value()) // group header
        {
            name.setFont (juce::FontOptions (14.0f, juce::Font::bold));
            name.setColour (juce::Label::textColourId, Palette::accent);
            return;
        }

        key.setJustificationType (juce::Justification::centred);
        key.setColour (juce::Label::backgroundColourId, Palette::background);
        key.setColour (juce::Label::outlineColourId, Palette::outline);
        change.setButtonText (TRANS ("Change"));
        clear.setButtonText (TRANS ("Clear"));
        change.onClick = [this] { panel.startCapture (*action); };
        clear.onClick  = [this] { panel.keyMap.clearBinding (*action); };

        addAndMakeVisible (key);
        addAndMakeVisible (change);
        addAndMakeVisible (clear);
    }

    void refresh (std::optional<Action> capturing)
    {
        if (! action.has_value())
            return;

        if (capturing == action)
        {
            key.setText (TRANS ("Press a key... (Esc cancels)"), juce::dontSendNotification);
            key.setColour (juce::Label::textColourId, Palette::accent);
        }
        else
        {
            const auto binding = panel.keyMap.getBinding (*action);
            key.setText (binding.isValid() ? binding.getDescription() : juce::String ("-"), juce::dontSendNotification);
            key.setColour (juce::Label::textColourId, binding.isValid() ? Palette::text : Palette::textDim);
        }
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (4, 2);

        if (! action.has_value())
        {
            name.setBounds (area);
            return;
        }

        clear.setBounds (area.removeFromRight (80));
        area.removeFromRight (6);
        change.setBounds (area.removeFromRight (90));
        area.removeFromRight (8);
        key.setBounds (area.removeFromRight (220));
        name.setBounds (area);
    }

private:
    KeyboardPanel& panel;
    std::optional<Action> action;
    juce::Label name, key;
    juce::TextButton change, clear;
};

KeyboardPanel::KeyboardPanel (KeyMap& k)
    : keyMap (k)
{
    const auto addGroup = [this] (ActionScope scope, const juce::String& title)
    {
        rows.add (new Row (*this, std::nullopt, title));

        for (int i = 0; i < numActions; ++i)
        {
            const auto& info = getActionInfo ((Action) i);
            if (info.scope == scope)
            {
                auto text = TRANS (info.name);
                if (info.supportsFine)
                    text << "  (" << TRANS ("Shift = fine") << ")";
                rows.add (new Row (*this, info.action, text));
            }
        }
    };

    addGroup (ActionScope::focusedDeck, TRANS ("Deck with keyboard focus"));
    addGroup (ActionScope::global, TRANS ("Global"));

    for (auto* row : rows)
        rowsHolder.addAndMakeVisible (row);

    viewport.setViewedComponent (&rowsHolder, false);
    viewport.setScrollBarsShown (true, false);
    addAndMakeVisible (viewport);

    status.setColour (juce::Label::textColourId, Palette::textDim);
    addAndMakeVisible (status);

    resetButton.setButtonText (TRANS ("Restore defaults"));
    exportButton.setButtonText (TRANS ("Export..."));
    importButton.setButtonText (TRANS ("Import..."));
    resetButton.onClick  = [this] { stopCapture(); keyMap.resetToDefaults(); status.setText ({}, juce::dontSendNotification); };
    exportButton.onClick = [this] { exportProfile(); };
    importButton.onClick = [this] { importProfile(); };

    for (auto* b : { &resetButton, &exportButton, &importButton })
        addAndMakeVisible (b);

    setWantsKeyboardFocus (true);
    keyMap.addChangeListener (this);
    refreshRows();
}

KeyboardPanel::~KeyboardPanel()
{
    keyMap.removeChangeListener (this);
}

void KeyboardPanel::resized()
{
    auto area = getLocalBounds().reduced (12);

    auto buttons = area.removeFromBottom (30);
    resetButton.setBounds (buttons.removeFromLeft (170));
    buttons.removeFromLeft (8);
    exportButton.setBounds (buttons.removeFromLeft (110));
    buttons.removeFromLeft (8);
    importButton.setBounds (buttons.removeFromLeft (110));

    area.removeFromBottom (6);
    status.setBounds (area.removeFromBottom (24));
    area.removeFromBottom (4);

    viewport.setBounds (area);
    const auto width = area.getWidth() - viewport.getScrollBarThickness();
    rowsHolder.setSize (width, rows.size() * rowHeight);

    for (int i = 0; i < rows.size(); ++i)
        rows[i]->setBounds (0, i * rowHeight, width, rowHeight);
}

void KeyboardPanel::changeListenerCallback (juce::ChangeBroadcaster*)
{
    refreshRows();
}

void KeyboardPanel::refreshRows()
{
    for (auto* row : rows)
        static_cast<Row*> (row)->refresh (capturing);
}

void KeyboardPanel::startCapture (Action action)
{
    capturing = action;
    status.setText (TRANS ("Press the new key for") + " \"" + TRANS (getActionInfo (action).name) + "\"",
                    juce::dontSendNotification);
    refreshRows();
    grabKeyboardFocus();
}

void KeyboardPanel::stopCapture()
{
    capturing.reset();
    refreshRows();
}

bool KeyboardPanel::keyPressed (const juce::KeyPress& key)
{
    if (! capturing.has_value())
        return false;

    const auto action = *capturing;
    stopCapture();

    if (key == juce::KeyPress::escapeKey)
    {
        status.setText (TRANS ("Cancelled"), juce::dontSendNotification);
        return true;
    }

    const auto binding = KeyBinding::fromKeyPress (key);

    if (const auto previous = keyMap.setBinding (action, binding))
        status.setText (binding.getDescription() + ": " + TRANS ("removed from") + " \""
                          + TRANS (getActionInfo (*previous).name) + "\"",
                        juce::dontSendNotification);
    else
        status.setText (binding.getDescription() + " " + TRANS ("assigned"), juce::dontSendNotification);

    return true;
}

void KeyboardPanel::exportProfile()
{
    chooser = std::make_unique<juce::FileChooser> (TRANS ("Export shortcuts"),
                                                   juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
                                                       .getChildFile ("FluidoDJ.batikeys"),
                                                   profileExtension);

    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this] (const juce::FileChooser& fc)
    {
        auto file = fc.getResult();
        if (file == juce::File())
            return;

        file = file.withFileExtension ("batikeys");
        const auto ok = keyMap.toXml()->writeTo (file);
        status.setText (ok ? TRANS ("Shortcuts exported") : TRANS ("Could not write the file"), juce::dontSendNotification);
    });
}

void KeyboardPanel::importProfile()
{
    chooser = std::make_unique<juce::FileChooser> (TRANS ("Import shortcuts"),
                                                   juce::File::getSpecialLocation (juce::File::userDocumentsDirectory),
                                                   profileExtension);

    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this] (const juce::FileChooser& fc)
    {
        const auto file = fc.getResult();
        if (! file.existsAsFile())
            return;

        const auto xml = juce::XmlDocument::parse (file);
        const auto ok = xml != nullptr && keyMap.loadFromXml (*xml);
        status.setText (ok ? TRANS ("Shortcuts imported") : TRANS ("Not a FluidoDJ shortcuts file"), juce::dontSendNotification);
    });
}

} // namespace bati
