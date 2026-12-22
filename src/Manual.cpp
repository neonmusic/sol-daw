#include "Manual.h"
#include "ManualData.h"

namespace Manual
{
    juce::String chapterFor (Place place)
    {
        switch (place)
        {
            case Place::arrangement: return "tracks";
            case Place::pianoRoll:   return "pianoroll";
            case Place::tracker:     return "tracker";
            case Place::sequencer:   return "sequencer";
            case Place::synth:       return "synth";
            case Place::sampler:     return "sampler";
            case Place::drum:        return "drum";
            case Place::mixer:       return "mixer";
            case Place::reference:   return "reference";
            case Place::library:     return "library";
            case Place::settings:    return "settings";
            case Place::sol:         return "sol";
        }

        return firstChapter();
    }

    // [tasto], *grassetto*, {testo|capitolo}. Un segno senza la sua chiusura resta com'è.
    std::vector<Span> parseSpans (const juce::String& text)
    {
        std::vector<Span> spans;
        juce::String plain;

        const auto flush = [&]
        {
            if (plain.isNotEmpty())
                spans.push_back ({ Span::Kind::text, plain, {} });

            plain.clear();
        };

        for (int i = 0; i < text.length(); ++i)
        {
            const auto c = text[i];
            const auto close = c == '[' ? ']' : c == '*' ? '*' : c == '{' ? '}' : 0;
            const auto end = close != 0 ? text.indexOfChar (i + 1, (juce::juce_wchar) close) : -1;

            if (end <= i + 1)
            {
                plain += c;
                continue;
            }

            const auto inside = text.substring (i + 1, end);
            flush();

            if (c == '[')
                spans.push_back ({ Span::Kind::key, inside, {} });
            else if (c == '*')
                spans.push_back ({ Span::Kind::bold, inside, {} });
            else
                spans.push_back ({ Span::Kind::link, inside.upToFirstOccurrenceOf ("|", false, false).trim(),
                                   inside.fromFirstOccurrenceOf ("|", false, false).trim() });

            i = end;
        }

        flush();
        return spans;
    }

    Chapter parseChapter (const juce::String& id, const juce::String& text)
    {
        Chapter chapter;
        chapter.id = id;
        chapter.written = true;

        juce::StringArray lines;
        lines.addLines (text);

        auto line = 0;

        // L'intestazione: title, where, see
        for (; line < lines.size(); ++line)
        {
            const auto current = lines[line].trim();

            if (current.startsWith ("title:"))
                chapter.title = current.fromFirstOccurrenceOf (":", false, false).trim();
            else if (current.startsWith ("where:"))
                chapter.place = current.fromFirstOccurrenceOf (":", false, false).trim();
            else if (current.startsWith ("see:"))
                chapter.seeAlso.addTokens (current.fromFirstOccurrenceOf (":", false, false), ",", {});
            else if (current.isNotEmpty() && ! current.startsWith ("//"))
                break;
        }

        chapter.seeAlso.trim();
        chapter.seeAlso.removeEmptyStrings();

        juce::String paragraph;
        auto paragraphKind = Block::Kind::paragraph;

        const auto finishParagraph = [&]
        {
            if (paragraph.isNotEmpty())
                chapter.blocks.push_back ({ paragraphKind, parseSpans (paragraph) });

            paragraph.clear();
            paragraphKind = Block::Kind::paragraph;
        };

        for (; line < lines.size(); ++line)
        {
            const auto current = lines[line].trim();

            if (current.startsWith ("//"))
                continue; // una nota per chi scrive, non si vede

            if (current.isEmpty())
            {
                finishParagraph();
            }
            else if (current.startsWith ("## "))
            {
                finishParagraph();
                chapter.blocks.push_back ({ Block::Kind::heading, parseSpans (current.substring (3).trim()) });
            }
            else if (current.startsWith ("- "))
            {
                finishParagraph();
                chapter.blocks.push_back ({ Block::Kind::bullet, parseSpans (current.substring (2).trim()) });
            }
            else if (current.startsWith (">"))
            {
                // Le righe "> " di seguito fanno un solo riquadro
                if (paragraphKind != Block::Kind::tip)
                    finishParagraph();

                paragraphKind = Block::Kind::tip;
                paragraph << (paragraph.isEmpty() ? "" : " ") << current.substring (1).trim();
            }
            else
            {
                if (paragraphKind == Block::Kind::tip)
                    finishParagraph();

                paragraph << (paragraph.isEmpty() ? "" : " ") << current;
            }
        }

        finishParagraph();
        return chapter;
    }

    std::vector<Chapter> parseManual (const juce::String& index, const std::function<juce::String (const juce::String&)>& chapterText)
    {
        std::vector<Chapter> manual;
        juce::StringArray lines;
        lines.addLines (index);
        juce::String group;

        for (const auto& rawLine : lines)
        {
            const auto line = rawLine.trim();

            if (line.startsWith ("//"))
                continue;

            if (line.startsWith ("#"))
            {
                group = line.substring (1).trim();
                continue;
            }

            if (! line.contains ("|"))
                continue;

            const auto id = line.upToFirstOccurrenceOf ("|", false, false).trim();
            const auto title = line.fromFirstOccurrenceOf ("|", false, false).trim();
            const auto text = chapterText (id);

            auto chapter = text.isNotEmpty() ? parseChapter (id, text) : Chapter();
            chapter.id = id;
            chapter.group = group;
            chapter.shortTitle = title;

            if (chapter.title.isEmpty())
                chapter.title = title;

            manual.push_back (std::move (chapter));
        }

        return manual;
    }

    const std::vector<Chapter>& chapters()
    {
        static const auto manual = []
        {
            const auto resource = [] (const juce::String& fileName)
            {
                for (int i = 0; i < ManualData::namedResourceListSize; ++i)
                {
                    if (fileName == ManualData::getNamedResourceOriginalFilename (ManualData::namedResourceList[i]))
                    {
                        auto size = 0;
                        const auto* data = ManualData::getNamedResource (ManualData::namedResourceList[i], size);
                        return juce::String::fromUTF8 (data, size);
                    }
                }

                return juce::String();
            };

            return parseManual (resource ("index.txt"), [&] (const juce::String& id) { return resource (id + ".txt"); });
        }();

        return manual;
    }

    const Chapter* find (const juce::String& id)
    {
        for (const auto& chapter : chapters())
            if (chapter.id == id)
                return &chapter;

        return nullptr;
    }

    juce::String firstChapter()
    {
        return "getting-started";
    }

    juce::String plainText (const Chapter& chapter)
    {
        juce::String text;
        text << chapter.title << "\n";

        for (const auto& block : chapter.blocks)
        {
            text << (block.kind == Block::Kind::bullet ? "- " : "");

            for (const auto& span : block.spans)
                text << span.text;

            text << "\n";
        }

        return text;
    }

    juce::StringArray searchWords (const juce::String& query)
    {
        juce::StringArray words;
        words.addTokens (query, " \t,.;:!?\"", "");
        words.trim();

        for (int i = words.size(); --i >= 0;)
            if (words[i].length() < 2)
                words.remove (i);

        return words;
    }

    juce::StringArray search (const std::vector<Chapter>& manual, const juce::String& query)
    {
        juce::StringArray found;
        const auto words = searchWords (query);

        if (words.isEmpty())
            return found;

        for (const auto& chapter : manual)
        {
            if (! chapter.written)
                continue;

            const auto text = plainText (chapter);
            auto all = true;

            for (const auto& word : words)
                all = all && text.containsIgnoreCase (word);

            if (all)
                found.add (chapter.id);
        }

        return found;
    }
}
