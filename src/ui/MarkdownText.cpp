#include "ui/MarkdownText.h"

namespace bati::MarkdownText
{

namespace
{
    class Builder
    {
    public:
        std::vector<Run> runs;

        void add (const juce::String& text, Style style)
        {
            if (text.isEmpty())
                return;

            if (! runs.empty() && runs.back().style == style)
                runs.back().text << text;
            else
                runs.push_back ({ text, style });
        }

        /** Text with inline marks: **bold**, *italic* / _italic_, `code`, [text](link), <url>. */
        void addInline (const juce::String& text, Style base = Style::body)
        {
            juce::String pending;
            auto flush = [&] { add (pending, base); pending.clear(); };

            for (int i = 0; i < text.length();)
            {
                const auto rest = text.substring (i);

                if (rest.startsWith ("**"))
                {
                    if (const auto end = text.indexOf (i + 2, "**"); end > i + 2)
                    {
                        flush();
                        add (stripCode (text.substring (i + 2, end)), base == Style::body ? Style::bold : base);
                        i = end + 2;
                        continue;
                    }
                }
                else if ((rest[0] == '*' || rest[0] == '_') && rest.length() > 1 && rest[1] != ' '
                         && (i == 0 || ! juce::CharacterFunctions::isLetterOrDigit (text[i - 1])))
                {
                    const auto end = text.indexOfChar (i + 1, rest[0]);
                    if (end > i + 1 && (end + 1 >= text.length() || ! juce::CharacterFunctions::isLetterOrDigit (text[end + 1])))
                    {
                        flush();
                        add (stripCode (text.substring (i + 1, end)), base == Style::body ? Style::italic : base);
                        i = end + 1;
                        continue;
                    }
                }
                else if (rest[0] == '`')
                {
                    if (const auto end = text.indexOfChar (i + 1, '`'); end > i)
                    {
                        pending << text.substring (i + 1, end);
                        i = end + 1;
                        continue;
                    }
                }
                else if (rest[0] == '[')
                {
                    const auto close = text.indexOfChar (i + 1, ']');
                    if (close > i && text[close + 1] == '(')
                    {
                        if (const auto end = text.indexOfChar (close + 2, ')'); end > close)
                        {
                            const auto label = text.substring (i + 1, close);
                            const auto link = text.substring (close + 2, end);
                            pending << stripCode (label);

                            // Links inside the file (#section) mean nothing here; web links stay readable.
                            if (! link.startsWithChar ('#') && link != label)
                                pending << " (" << link << ")";

                            i = end + 1;
                            continue;
                        }
                    }
                }
                else if (rest[0] == '<')
                {
                    const auto end = text.indexOfChar (i + 1, '>');
                    const auto inside = end > i ? text.substring (i + 1, end) : juce::String();
                    if (inside.startsWith ("http") || inside.startsWith ("mailto:") || inside.containsChar ('@'))
                    {
                        pending << (inside.startsWith ("mailto:") ? inside.substring (7) : inside);
                        i = end + 1;
                        continue;
                    }
                }
                else if (rest[0] == '\\' && rest.length() > 1 && juce::String ("\\`*_[]()#+-.!<>|").containsChar (rest[1]))
                {
                    pending += juce::String::charToString (rest[1]);
                    i += 2;
                    continue;
                }

                pending += juce::String::charToString (rest[0]);
                ++i;
            }

            flush();
        }

        static juce::String stripCode (const juce::String& s) { return s.removeCharacters ("`"); }
    };

    bool isTableSeparator (const juce::String& line)
    {
        return line.startsWithChar ('|') && line.containsOnly ("|-: ");
    }

    juce::StringArray tableCells (juce::String line)
    {
        line = line.trim();
        if (line.startsWithChar ('|')) line = line.substring (1);
        if (line.endsWithChar ('|'))   line = line.dropLastCharacters (1);

        juce::StringArray cells;
        cells.addTokens (line, "|", {});
        cells.trim();
        return cells;
    }

    bool isBullet (const juce::String& trimmed)
    {
        return trimmed.startsWith ("- ") || trimmed.startsWith ("* ") || trimmed.startsWith ("+ ");
    }

    bool isNumbered (const juce::String& trimmed)
    {
        const auto dot = trimmed.indexOf (". ");
        return dot > 0 && dot <= 3 && trimmed.substring (0, dot).containsOnly ("0123456789");
    }
}

std::vector<Run> parse (const juce::String& markdown)
{
    juce::StringArray lines;
    lines.addLines (markdown.replace ("\r\n", "\n"));

    Builder out;
    juce::String paragraph;       // text of the paragraph or list item being joined
    juce::String itemPrefix;      // "•  " or "3. " while joining a list item
    bool tableHeader = false;

    auto endBlock = [&]
    {
        if (paragraph.isNotEmpty())
        {
            if (itemPrefix.isNotEmpty())
                out.add ("  " + itemPrefix, Style::body);

            out.addInline (paragraph);
            out.add ("\n", Style::body);

            // Paragraphs get a blank line after them; list items stay together.
            if (itemPrefix.isEmpty())
                out.add ("\n", Style::body);
        }

        paragraph.clear();
        itemPrefix.clear();
    };

    auto endList = [&]
    {
        // A blank line after the last item of a list.
        if (! out.runs.empty() && ! out.runs.back().text.endsWith ("\n\n"))
            out.add ("\n", Style::body);
    };

    for (int i = 0; i < lines.size(); ++i)
    {
        const auto& line = lines[i];
        const auto trimmed = line.trim();

        // Fenced code: kept line by line, as written.
        if (trimmed.startsWith ("```"))
        {
            endBlock();
            juce::String code;

            for (++i; i < lines.size() && ! lines[i].trim().startsWith ("```"); ++i)
                code << lines[i] << "\n";

            out.add (code, Style::code);
            out.add ("\n", Style::body);
            continue;
        }

        if (trimmed.isEmpty())
        {
            const auto wasItem = itemPrefix.isNotEmpty();
            endBlock();

            // A list ends at a blank line not followed by another item.
            if (wasItem)
            {
                auto next = i + 1;
                while (next < lines.size() && lines[next].trim().isEmpty())
                    ++next;

                const auto nextTrimmed = next < lines.size() ? lines[next].trim() : juce::String();
                if (! isBullet (nextTrimmed) && ! isNumbered (nextTrimmed))
                    endList();
            }

            tableHeader = false;
            continue;
        }

        if (trimmed == "---" || trimmed == "***" || trimmed == "___")
        {
            endBlock();
            continue;
        }

        if (trimmed.startsWithChar ('#'))
        {
            endBlock();
            const auto level = trimmed.initialSectionContainingOnly ("#").length();
            const auto style = level == 1 ? Style::heading1 : level == 2 ? Style::heading2 : Style::heading3;

            // Space above a heading, unless it starts the text.
            if (! out.runs.empty() && ! out.runs.back().text.endsWith ("\n\n"))
                out.add ("\n", Style::body);

            out.addInline (trimmed.substring (level).trim(), style);
            out.add ("\n\n", Style::body);
            continue;
        }

        // Tables: one line per row, the first cell in bold and the rest after it.
        if (trimmed.startsWithChar ('|'))
        {
            endBlock();

            if (isTableSeparator (trimmed))
                continue;

            const auto cells = tableCells (trimmed);
            const auto isHeader = i + 1 < lines.size() && isTableSeparator (lines[i + 1].trim());
            tableHeader = isHeader;

            if (isHeader || cells.isEmpty())
                continue;

            out.add ("  " + juce::String::charToString (0x2022) + "  ", Style::body);
            out.addInline (cells[0], Style::bold);

            juce::StringArray rest (cells);
            rest.remove (0);
            rest.removeEmptyStrings();

            if (! rest.isEmpty())
            {
                out.add (" " + juce::String::charToString (0x2014) + " ", Style::body);
                out.addInline (rest.joinIntoString (" " + juce::String::charToString (0x00b7) + " "));
            }

            out.add ("\n", Style::body);

            if (i + 1 >= lines.size() || ! lines[i + 1].trim().startsWithChar ('|'))
                out.add ("\n", Style::body);

            continue;
        }

        // Lines indented by four spaces (outside lists) are code, as written.
        if (line.startsWith ("    ") && paragraph.isEmpty())
        {
            out.add (line.substring (4) + "\n", Style::code);

            if (i + 1 >= lines.size() || ! lines[i + 1].startsWith ("    "))
                out.add ("\n", Style::body);

            continue;
        }

        if (isBullet (trimmed) || isNumbered (trimmed))
        {
            endBlock();

            if (isBullet (trimmed))
            {
                itemPrefix = juce::String::charToString (0x2022) + "  ";
                paragraph = trimmed.substring (2).trim();
            }
            else
            {
                itemPrefix = trimmed.upToFirstOccurrenceOf (". ", true, false);
                paragraph = trimmed.fromFirstOccurrenceOf (". ", false, false).trim();
            }

            continue;
        }

        // A line of a paragraph (or the continuation of a list item): join it to the rest.
        if (paragraph.isNotEmpty())
            paragraph << " ";

        paragraph << trimmed;
    }

    endBlock();

    // No blank lines at the end.
    while (! out.runs.empty())
    {
        auto& last = out.runs.back();
        last.text = last.text.trimEnd();

        if (last.text.isNotEmpty())
            break;

        out.runs.pop_back();
    }

    return out.runs;
}

juce::String plainText (const std::vector<Run>& runs)
{
    juce::String text;
    for (const auto& r : runs)
        text << r.text;
    return text;
}

} // namespace bati::MarkdownText
