#include <juce_core/juce_core.h>

#include "ui/MarkdownText.h"

namespace bati
{

class MarkdownTextTests final : public juce::UnitTest
{
public:
    MarkdownTextTests() : juce::UnitTest ("About window text", "FluidoDJ") {}

    void runTest() override
    {
        using MarkdownText::Style;
        const auto bullet = juce::String::charToString (0x2022);

        beginTest ("Wrapped paragraphs are joined and marks taken out");
        {
            const auto runs = MarkdownText::parse (juce::String (juce::CharPointer_UTF8 ("# Title\n\n*Updated* \xc2\xb7 [Espa\xc3\xb1ol](#es)\n\n"
                                                   "First line of a\nparagraph with **bold** and `code`.\n\n"
                                                   "See <https://example.com> or [the site](https://a.b).\n")));
            const auto text = MarkdownText::plainText (runs);

            expect (runs.front() == MarkdownText::Run { "Title", Style::heading1 });
            expect (text.contains ("First line of a paragraph with bold and code."), text);
            expect (text.contains ("See https://example.com or the site (https://a.b)."), text);
            expect (! text.contains ("#es") && ! text.contains ("**") && ! text.contains ("`"), text);
            expect (text.contains (juce::String (juce::CharPointer_UTF8 ("Updated \xc2\xb7 Espa\xc3\xb1ol\n"))), "accented letters survive");
            expect (std::find (runs.begin(), runs.end(), MarkdownText::Run { "bold", Style::bold }) != runs.end());
            expect (std::find (runs.begin(), runs.end(), MarkdownText::Run { "Updated", Style::italic }) != runs.end());
        }

        beginTest ("Bullets keep together; continuation lines join the item");
        {
            const auto text = MarkdownText::plainText (MarkdownText::parse ("You may:\n\n- one item\n  that wraps;\n- two.\n\nAfter."));
            expect (text.contains ("  " + bullet + "  one item that wraps;\n  " + bullet + "  two.\n\nAfter."), text);
        }

        beginTest ("Tables become a list; code blocks stay as written");
        {
            const auto runs = MarkdownText::parse ("| Component | Version | License |\n|---|---|---|\n| JUCE | 8.0.17 | Commercial |\n\n"
                                                   "```text\nMIT License\n\n    indented   line\n```\n");
            // (the last run loses its trailing newline)
            const auto text = MarkdownText::plainText (runs);
            expect (! text.contains ("|") && ! text.contains ("Component"), text);
            expect (text.contains ("JUCE " + juce::String::charToString (0x2014) + " 8.0.17 " + juce::String::charToString (0xb7) + " Commercial"), text);
            expect (std::find (runs.begin(), runs.end(), MarkdownText::Run { "MIT License\n\n    indented   line", Style::code }) != runs.end());
        }

        beginTest ("The real license files have no Markdown left");
        {
            const auto root = juce::File (__FILE__).getParentDirectory().getParentDirectory();

            for (const auto* name : { "EULA.md", "THIRD-PARTY-NOTICES.md" })
            {
                const auto file = root.getChildFile (name);
                if (! file.existsAsFile())
                    continue;

                const auto runs = MarkdownText::parse (file.loadFileAsString());
                juce::String prose;
                for (const auto& r : runs)
                    if (r.style != Style::code)
                        prose << r.text;

                expect (prose.length() > 1000, name);
                expect (! prose.contains ("**") && ! prose.contains ("](") && ! prose.contains ("```") && ! prose.contains ("|---"), name);

                juce::StringArray lines;
                lines.addLines (prose);
                for (const auto& l : lines)
                    expect (! l.trimStart().startsWithChar ('#'), l);
            }
        }
    }
};

static MarkdownTextTests markdownTextTests;

} // namespace bati
