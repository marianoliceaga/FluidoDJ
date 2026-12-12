#include "ui/AboutWindow.h"

#include "BinaryData.h"
#include "ui/BatiLookAndFeel.h"
#include "ui/MarkdownText.h"

namespace bati
{

namespace
{
    constexpr int windowWidth = 680, windowHeight = 600;

    juce::String embedded (const char* data, int size)
    {
        return juce::String::fromUTF8 (data, size);
    }

    /** Header (logo, name, version, copyright and support) above the license texts. */
    class AboutContent : public juce::Component
    {
    public:
        AboutContent()
        {
            logo = juce::ImageCache::getFromMemory (BinaryData::FluidoDJLogo_png, BinaryData::FluidoDJLogo_pngSize);

            const juce::String version (JUCE_APPLICATION_VERSION_STRING);

            title.setText ("FluidoDJ", juce::dontSendNotification);
            title.setFont (juce::FontOptions (26.0f, juce::Font::bold));
            title.setColour (juce::Label::textColourId, Palette::text);

            versionLabel.setText (TRANS ("Version") + " " + version, juce::dontSendNotification);
            versionLabel.setFont (juce::FontOptions (14.0f));
            versionLabel.setColour (juce::Label::textColourId, Palette::textDim);

            notice.setText ("Copyright (C) 2026 Mariano Liceaga. " + TRANS ("All rights reserved.") + "\n\n"
                            + TRANS ("FluidoDJ is licensed to you under the end user license agreement below. "
                                     "It includes third-party components that keep their own licenses; "
                                     "their notices and full texts are in the second tab.") + "\n\n"
                            + TRANS ("Support:") + " " + AboutWindow::supportEmail + "\n\n"
                            // Required by Discogs' API terms, in these words.
                            + "This application uses Discogs' API but is not affiliated with, sponsored or endorsed by Discogs.",
                            juce::dontSendNotification);
            notice.setFont (juce::FontOptions (13.5f));
            notice.setJustificationType (juce::Justification::topLeft);
            notice.setColour (juce::Label::textColourId, Palette::text);
            notice.setMinimumHorizontalScale (1.0f);

            supportButton.setButtonText (TRANS ("Write to support"));
            supportButton.setURL (juce::URL ("mailto:" + juce::String (AboutWindow::supportEmail)));
            supportButton.setFont (juce::FontOptions (14.0f, juce::Font::bold), false, juce::Justification::centredLeft);
            supportButton.setColour (juce::HyperlinkButton::textColourId, Palette::deckA);

            addTab (TRANS ("License agreement"), embedded (BinaryData::EULA_md, BinaryData::EULA_mdSize));
            addTab (TRANS ("Third-party"), embedded (BinaryData::THIRDPARTYNOTICES_md, BinaryData::THIRDPARTYNOTICES_mdSize));

            for (auto* c : std::initializer_list<juce::Component*> { &title, &versionLabel, &notice, &supportButton, &tabs })
                addAndMakeVisible (c);

            tabs.setTabBarDepth (30);
            tabs.setOutline (0);
            setSize (windowWidth, windowHeight);
        }

        void paint (juce::Graphics& g) override
        {
            g.fillAll (Palette::panel);

            if (logo.isValid())
            {
                g.setOpacity (1.0f);
                g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
                g.drawImage (logo, juce::Rectangle<float> (20.0f, 18.0f, 64.0f, 64.0f));
            }
        }

        void resized() override
        {
            auto area = getLocalBounds().reduced (20, 16);
            auto header = area.removeFromTop (70);
            header.removeFromLeft (84);
            title.setBounds (header.removeFromTop (38));
            versionLabel.setBounds (header);

            area.removeFromTop (8);
            notice.setBounds (area.removeFromTop (140));
            supportButton.setBounds (area.removeFromTop (28).removeFromLeft (220));

            area.removeFromTop (8);
            tabs.setBounds (area);
        }

    private:
        void addTab (const juce::String& name, const juce::String& markdown)
        {
            auto editor = std::make_unique<juce::TextEditor>();
            editor->setMultiLine (true, true);
            editor->setReadOnly (true);
            editor->setCaretVisible (false);
            editor->setScrollbarsShown (true);
            editor->setIndents (10, 8);
            editor->setColour (juce::TextEditor::backgroundColourId, Palette::well);
            editor->setColour (juce::TextEditor::outlineColourId, Palette::outline);
            editor->setColour (juce::TextEditor::focusedOutlineColourId, Palette::outline);

            // The files are Markdown: show them formatted, not as source.
            const auto mono = juce::Font::getDefaultMonospacedFontName();

            for (const auto& run : MarkdownText::parse (markdown))
            {
                using MarkdownText::Style;
                juce::FontOptions font (14.0f);
                auto colour = Palette::text;

                switch (run.style)
                {
                    case Style::body:     break;
                    case Style::bold:     font = juce::FontOptions (14.0f, juce::Font::bold); break;
                    case Style::italic:   font = juce::FontOptions (14.0f, juce::Font::italic); colour = Palette::textDim; break;
                    case Style::heading1: font = juce::FontOptions (21.0f, juce::Font::bold); break;
                    case Style::heading2: font = juce::FontOptions (17.0f, juce::Font::bold); colour = Palette::deckA; break;
                    case Style::heading3: font = juce::FontOptions (15.0f, juce::Font::bold); break;
                    case Style::code:     font = juce::FontOptions (mono, 12.5f, juce::Font::plain); colour = Palette::textDim; break;
                }

                editor->setFont (font);
                editor->setColour (juce::TextEditor::textColourId, colour);
                editor->insertTextAtCaret (run.text);
            }

            editor->setCaretPosition (0);
            tabs.addTab (name, Palette::panelLight, editor.release(), true);
        }

        juce::Image logo;
        juce::Label title, versionLabel, notice;
        juce::HyperlinkButton supportButton;
        juce::TabbedComponent tabs { juce::TabbedButtonBar::TabsAtTop };

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AboutContent)
    };

    juce::Component::SafePointer<juce::DialogWindow> openWindow;
}

void AboutWindow::show()
{
    if (openWindow != nullptr)
    {
        openWindow->toFront (true);
        return;
    }

    juce::DialogWindow::LaunchOptions options;
    options.content.setOwned (new AboutContent());
    options.dialogTitle                  = TRANS ("About FluidoDJ");
    options.dialogBackgroundColour       = Palette::panel;
    options.escapeKeyTriggersCloseButton = true;
    options.useNativeTitleBar            = true;
    options.resizable                    = true;
    openWindow = options.launchAsync();
}

} // namespace bati
