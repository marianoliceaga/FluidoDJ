#include "ui/LicenceWindow.h"

#include "app/Licence.h"
#include "ui/BatiLookAndFeel.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace bati
{

namespace
{
    constexpr int windowWidth = 520;

    class LicenceContent : public juce::Component,
                           private juce::ChangeListener
    {
    public:
        explicit LicenceContent (Licence& l) : licence (l)
        {
            heading.setFont (juce::FontOptions (20.0f, juce::Font::bold));
            heading.setColour (juce::Label::textColourId, Palette::text);

            body.setFont (juce::FontOptions (14.0f));
            body.setJustificationType (juce::Justification::topLeft);
            body.setColour (juce::Label::textColourId, Palette::text);
            body.setMinimumHorizontalScale (1.0f);

            buyButton.onClick = [this] { licence.getBuyUrl().launchInDefaultBrowser(); };
            buyButton.setColour (juce::TextButton::buttonColourId, Palette::accent.darker (0.3f));

            keyLabel.setText (TRANS ("Licence key"), juce::dontSendNotification);
            keyLabel.setColour (juce::Label::textColourId, Palette::textDim);
            keyEditor.setTextToShowWhenEmpty ("XXXXXXXX-XXXX-XXXX-XXXX-XXXXXXXXXXXX", Palette::textDim);
            keyEditor.setColour (juce::TextEditor::backgroundColourId, Palette::well);
            keyEditor.setColour (juce::TextEditor::outlineColourId, Palette::outline);
            keyEditor.onReturnKey = [this] { activate(); };

            activateButton.setButtonText (TRANS ("Activate"));
            activateButton.onClick = [this] { activate(); };

            status.setFont (juce::FontOptions (13.0f));
            status.setJustificationType (juce::Justification::topLeft);

            for (auto* c : std::initializer_list<juce::Component*> { &heading, &body, &buyButton, &keyLabel, &keyEditor, &activateButton, &status })
                addAndMakeVisible (c);

            licence.addChangeListener (this);
            update();
            setSize (windowWidth, showsKeyBox() ? 330 : 230);
        }

        ~LicenceContent() override { licence.removeChangeListener (this); }

        void paint (juce::Graphics& g) override { g.fillAll (Palette::panel); }

        void resized() override
        {
            auto area = getLocalBounds().reduced (22, 18);
            heading.setBounds (area.removeFromTop (32));
            area.removeFromTop (6);
            body.setBounds (area.removeFromTop (88));
            area.removeFromTop (8);
            buyButton.setBounds (area.removeFromTop (34).removeFromLeft (240));

            if (showsKeyBox())
            {
                area.removeFromTop (18);
                keyLabel.setBounds (area.removeFromTop (22));
                auto row = area.removeFromTop (30);
                activateButton.setBounds (row.removeFromRight (110));
                row.removeFromRight (8);
                keyEditor.setBounds (row);
                area.removeFromTop (6);
                status.setBounds (area.removeFromTop (40));
            }
        }

    private:
        bool showsKeyBox() const
        {
            return licence.getChannel() == Licence::Channel::direct && Licence::canActivateKeys();
        }

        void changeListenerCallback (juce::ChangeBroadcaster*) override { update(); }

        void update()
        {
            const auto days = licence.getDaysLeft();

            switch (licence.getState())
            {
                case Licence::State::checking:
                    heading.setText (TRANS ("Checking the licence..."), juce::dontSendNotification);
                    body.setText ({}, juce::dontSendNotification);
                    break;

                case Licence::State::trial:
                    heading.setText (days == 1 ? TRANS ("Trial: 1 day left")
                                               : TRANS ("Trial: DAYS days left").replace ("DAYS", juce::String (days)),
                                     juce::dontSendNotification);
                    body.setText (TRANS ("Everything works during the 7-day trial. When it ends FluidoDJ still opens, "
                                         "with your library and settings, but it no longer plays until you buy it."),
                                  juce::dontSendNotification);
                    break;

                case Licence::State::expired:
                    heading.setText (TRANS ("The trial is over"), juce::dontSendNotification);
                    body.setText (TRANS ("FluidoDJ opens and keeps your library, playlists and settings, "
                                         "but playback needs a licence. Thank you for trying it!"),
                                  juce::dontSendNotification);
                    break;

                case Licence::State::licensed:
                    heading.setText (TRANS ("FluidoDJ is licensed"), juce::dontSendNotification);
                    body.setText (TRANS ("Thank you for buying FluidoDJ.")
                                      + (licence.getKey().isNotEmpty() ? "\n\n" + TRANS ("Licence key") + ": " + licence.getKey() : juce::String()),
                                  juce::dontSendNotification);
                    break;
            }

            const auto licensed = licence.getState() == Licence::State::licensed;
            buyButton.setVisible (! licensed);
            buyButton.setButtonText (licence.getChannel() == Licence::Channel::store ? TRANS ("Buy in the Microsoft Store")
                                                                                     : TRANS ("Buy FluidoDJ"));
            keyEditor.setEnabled (! licensed && ! busy);
            activateButton.setEnabled (! licensed && ! busy);
        }

        void activate()
        {
            if (busy)
                return;

            busy = true;
            setStatus (TRANS ("Activating..."), Palette::textDim);
            update();

            juce::Component::SafePointer<LicenceContent> safeThis (this);
            licence.activate (keyEditor.getText(), [safeThis] (bool ok, juce::String error)
            {
                if (safeThis == nullptr)
                    return;

                safeThis->busy = false;
                safeThis->setStatus (ok ? TRANS ("Activated. Enjoy FluidoDJ!") : error, ok ? Palette::accent : Palette::record);
                safeThis->update();
            });
        }

        void setStatus (const juce::String& text, juce::Colour colour)
        {
            status.setColour (juce::Label::textColourId, colour);
            status.setText (text, juce::dontSendNotification);
        }

        Licence& licence;
        juce::Label heading, body, keyLabel, status;
        juce::TextButton buyButton, activateButton;
        juce::TextEditor keyEditor;
        bool busy = false;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LicenceContent)
    };

    juce::Component::SafePointer<juce::DialogWindow> openWindow;
}

void LicenceWindow::show (Licence& licence)
{
    if (openWindow != nullptr)
    {
        openWindow->toFront (true);
        return;
    }

    juce::DialogWindow::LaunchOptions options;
    options.content.setOwned (new LicenceContent (licence));
    options.dialogTitle                  = TRANS ("FluidoDJ licence");
    options.dialogBackgroundColour       = Palette::panel;
    options.escapeKeyTriggersCloseButton = true;
    options.useNativeTitleBar            = true;
    options.resizable                    = false;
    openWindow = options.launchAsync();
}

juce::String LicenceWindow::badgeText (const Licence& licence)
{
    switch (licence.getState())
    {
        case Licence::State::trial:
            return licence.getDaysLeft() == 1 ? TRANS ("Trial: 1 day")
                                              : TRANS ("Trial: DAYS days").replace ("DAYS", juce::String (licence.getDaysLeft()));
        case Licence::State::expired:  return TRANS ("Buy FluidoDJ");
        case Licence::State::checking:
        case Licence::State::licensed: break;
    }

    return {};
}

} // namespace bati
