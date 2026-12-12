#pragma once

#include <juce_core/juce_core.h>

#include <vector>

namespace bati
{

/** Turns the Markdown of the license files (EULA.md, THIRD-PARTY-NOTICES.md) into styled
    runs of text for the About window: headings, paragraphs joined back into one line each
    (the files are wrapped at 95 columns), bullets, tables as lists, code blocks kept as
    they are, and the inline marks (**bold**, *italic*, `code`, links) taken out. */
namespace MarkdownText
{
    enum class Style { body, bold, italic, heading1, heading2, heading3, code };

    struct Run
    {
        juce::String text;
        Style style = Style::body;

        bool operator== (const Run&) const = default;
    };

    std::vector<Run> parse (const juce::String& markdown);

    /** Only the text, for tests. */
    juce::String plainText (const std::vector<Run>&);
}

} // namespace bati
