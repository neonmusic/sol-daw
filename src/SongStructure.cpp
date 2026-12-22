#include "SongStructure.h"

namespace SongStructure
{
    juce::String styleName (Style style)
    {
        switch (style)
        {
            case Style::song:       return "Song";
            case Style::electronic: return "Electronic";
            case Style::hiphop:     return "Hip-hop";
            case Style::free:       return "Free";
        }

        return {};
    }

    juce::String styleExamples (Style style)
    {
        switch (style)
        {
            case Style::song:       return "pop, rock, ballad, funk, synthwave";
            case Style::electronic: return "techno, house, EDM, drum and bass, IDM, synthwave";
            case Style::hiphop:     return "rap, trap, R&B";
            case Style::free:       return "every part name, no templates";
        }

        return {};
    }

    const juce::StringArray& partsOf (Style style)
    {
        static const juce::StringArray song { "Intro", "Verse", "Pre-Chorus", "Chorus", "Post-Chorus", "Bridge", "Solo", "Outro" };
        static const juce::StringArray electronic { "Intro", "Groove", "Build-up", "Drop", "Breakdown", "Break", "Solo", "Outro" };
        static const juce::StringArray hiphop { "Intro", "Verse", "Pre-Hook", "Hook", "Bridge", "Interlude", "Outro" };
        static const juce::StringArray free { "Intro", "Verse", "Groove", "Pre-Chorus", "Pre-Hook", "Build-up", "Chorus", "Hook", "Drop",
                                              "Post-Chorus", "Bridge", "Breakdown", "Break", "Solo", "Interlude", "Outro" };

        switch (style)
        {
            case Style::song:       return song;
            case Style::electronic: return electronic;
            case Style::hiphop:     return hiphop;
            case Style::free:       return free;
        }

        return free;
    }

    Role roleOf (const juce::String& kind)
    {
        if (kind == "Intro" || kind == "Outro")
            return Role::frame;

        if (kind == "Verse" || kind == "Groove")
            return Role::story;

        if (kind == "Pre-Chorus" || kind == "Pre-Hook" || kind == "Build-up")
            return Role::rise;

        if (kind == "Chorus" || kind == "Post-Chorus" || kind == "Hook" || kind == "Drop")
            return Role::peak;

        if (kind == "Bridge" || kind == "Breakdown" || kind == "Break" || kind == "Solo" || kind == "Interlude")
            return Role::contrast;

        return Role::other;
    }

    juce::uint32 colourOf (const juce::String& kind)
    {
        switch (roleOf (kind))
        {
            case Role::frame:    return 0xff34405a; // blu ardesia
            case Role::story:    return 0xff2c5a4e; // verde scuro
            case Role::rise:     return 0xff6e5424; // ambra
            case Role::peak:     return 0xff82222f; // il rosso di Sol, scuro
            case Role::contrast: return 0xff4b3a7a; // viola
            case Role::other:    break;
        }

        return 0xff3a3d44;
    }

    //==============================================================================

    juce::String Structure::displayName (int index) const
    {
        if (! juce::isPositiveAndBelow (index, (int) sections.size()))
            return {};

        const auto& section = sections[(size_t) index];

        if (section.name.isNotEmpty())
            return section.name;

        // La stessa parte che torna: Chorus, Chorus 2, Chorus 3 (contando solo quelle senza un nome scritto)
        auto same = 0, before = 0;

        for (int i = 0; i < (int) sections.size(); ++i)
            if (sections[(size_t) i].kind == section.kind && sections[(size_t) i].name.isEmpty())
            {
                ++same;

                if (i < index)
                    ++before;
            }

        return same > 1 && before > 0 ? section.kind + " " + juce::String (before + 1) : section.kind;
    }

    juce::uint32 Structure::colourAt (int index) const
    {
        if (! juce::isPositiveAndBelow (index, (int) sections.size()))
            return 0;

        const auto& section = sections[(size_t) index];
        return section.colour != 0 ? section.colour : colourOf (section.kind);
    }

    int Structure::sectionAt (int bar) const
    {
        for (int i = 0; i < (int) sections.size(); ++i)
            if (bar >= sections[(size_t) i].startBar && bar < sections[(size_t) i].endBar())
                return i;

        return -1;
    }

    int Structure::endBar() const
    {
        return sections.empty() ? 0 : sections.back().endBar();
    }

    int Structure::add (const juce::String& kind, int bar, int bars)
    {
        bar = std::max (0, bar);

        if (sectionAt (bar) >= 0 || bars < 1)
            return -1;

        // Fino alla parte dopo, al massimo
        auto limit = std::numeric_limits<int>::max();

        for (const auto& section : sections)
            if (section.startBar > bar)
                limit = std::min (limit, section.startBar);

        Section section;
        section.startBar = bar;
        section.bars = std::min (bars, limit - bar);
        section.kind = kind;
        const auto at = std::find_if (sections.begin(), sections.end(), [bar] (const Section& s) { return s.startBar > bar; });
        const auto index = (int) (at - sections.begin());
        sections.insert (at, section);
        return index;
    }

    void Structure::remove (int index)
    {
        if (juce::isPositiveAndBelow (index, (int) sections.size()))
            sections.erase (sections.begin() + index);
    }

    void Structure::move (int index, int startBar)
    {
        if (! juce::isPositiveAndBelow (index, (int) sections.size()))
            return;

        auto& section = sections[(size_t) index];
        const auto lowest = index > 0 ? sections[(size_t) index - 1].endBar() : 0;
        const auto highest = index + 1 < (int) sections.size() ? sections[(size_t) index + 1].startBar - section.bars
                                                               : std::numeric_limits<int>::max() / 2;
        section.startBar = juce::jlimit (lowest, std::max (lowest, highest), startBar);
    }

    void Structure::setStart (int index, int startBar)
    {
        if (! juce::isPositiveAndBelow (index, (int) sections.size()))
            return;

        auto& section = sections[(size_t) index];
        const auto end = section.endBar();
        const auto lowest = index > 0 ? sections[(size_t) index - 1].endBar() : 0;
        section.startBar = juce::jlimit (lowest, end - 1, startBar);
        section.bars = end - section.startBar;
    }

    void Structure::setEnd (int index, int endBar)
    {
        if (! juce::isPositiveAndBelow (index, (int) sections.size()))
            return;

        auto& section = sections[(size_t) index];
        const auto highest = index + 1 < (int) sections.size() ? sections[(size_t) index + 1].startBar : std::numeric_limits<int>::max() / 2;
        section.bars = juce::jlimit (section.startBar + 1, highest, endBar) - section.startBar;
    }

    void Structure::duplicate (int index)
    {
        if (! juce::isPositiveAndBelow (index, (int) sections.size()))
            return;

        auto copy = sections[(size_t) index];
        copy.name = {};
        copy.startBar = copy.endBar();

        for (auto i = (size_t) index + 1; i < sections.size(); ++i)
            sections[i].startBar += copy.bars;

        sections.insert (sections.begin() + index + 1, copy);
    }

    //==============================================================================

    const std::vector<Template>& templatesOf (Style style)
    {
        static const std::vector<Template> song {
            { "Pop", { { "Intro", 4 }, { "Verse", 8 }, { "Pre-Chorus", 4 }, { "Chorus", 8 }, { "Verse", 8 }, { "Pre-Chorus", 4 }, { "Chorus", 8 },
                       { "Bridge", 8 }, { "Chorus", 8 }, { "Outro", 4 } } },
            { "Rock", { { "Intro", 8 }, { "Verse", 16 }, { "Chorus", 8 }, { "Verse", 16 }, { "Chorus", 8 }, { "Solo", 16 }, { "Chorus", 8 }, { "Outro", 8 } } },
            { "Ballad", { { "Intro", 4 }, { "Verse", 8 }, { "Verse", 8 }, { "Chorus", 8 }, { "Verse", 8 }, { "Chorus", 8 }, { "Bridge", 8 },
                          { "Chorus", 8 }, { "Outro", 4 } } },
            // Synthwave cantata: il ritornello grande, e l'assolo (sax o chitarra) prima dell'ultimo
            { "Synthwave", { { "Intro", 8 }, { "Verse", 16 }, { "Pre-Chorus", 8 }, { "Chorus", 16 }, { "Verse", 16 }, { "Pre-Chorus", 8 },
                             { "Chorus", 16 }, { "Solo", 16 }, { "Chorus", 16 }, { "Outro", 8 } } } };

        static const std::vector<Template> electronic {
            { "Techno", { { "Intro", 16 }, { "Groove", 32 }, { "Breakdown", 16 }, { "Build-up", 8 }, { "Drop", 32 }, { "Groove", 16 }, { "Outro", 16 } } },
            { "House", { { "Intro", 16 }, { "Groove", 16 }, { "Breakdown", 16 }, { "Build-up", 8 }, { "Drop", 32 }, { "Break", 8 }, { "Drop", 16 },
                         { "Outro", 16 } } },
            { "EDM", { { "Intro", 8 }, { "Build-up", 8 }, { "Drop", 16 }, { "Breakdown", 16 }, { "Build-up", 8 }, { "Drop", 16 }, { "Outro", 8 } } },
            { "Liquid DnB", { { "Intro", 32 }, { "Drop", 32 }, { "Breakdown", 16 }, { "Build-up", 16 }, { "Drop", 32 }, { "Outro", 32 } } },
            { "IDM", { { "Intro", 8 }, { "Groove", 16 }, { "Break", 8 }, { "Groove", 16 }, { "Breakdown", 8 }, { "Groove", 16 }, { "Outro", 8 } } },
            // Synthwave strumentale: il tema del lead come drop, il break con i pad, l'assolo
            { "Synthwave", { { "Intro", 16 }, { "Groove", 16 }, { "Build-up", 8 }, { "Drop", 16 }, { "Breakdown", 8 }, { "Solo", 16 }, { "Build-up", 8 },
                             { "Drop", 16 }, { "Outro", 16 } } } };

        static const std::vector<Template> hiphop {
            { "Rap", { { "Intro", 4 }, { "Hook", 8 }, { "Verse", 16 }, { "Hook", 8 }, { "Verse", 16 }, { "Hook", 8 }, { "Outro", 4 } } },
            { "Trap", { { "Intro", 8 }, { "Hook", 16 }, { "Verse", 16 }, { "Hook", 16 }, { "Verse", 16 }, { "Hook", 16 }, { "Outro", 8 } } },
            { "R&B", { { "Intro", 4 }, { "Verse", 16 }, { "Pre-Hook", 4 }, { "Hook", 8 }, { "Verse", 16 }, { "Pre-Hook", 4 }, { "Hook", 8 },
                       { "Bridge", 8 }, { "Hook", 8 }, { "Outro", 4 } } } };

        static const std::vector<Template> none;

        switch (style)
        {
            case Style::song:       return song;
            case Style::electronic: return electronic;
            case Style::hiphop:     return hiphop;
            case Style::free:       break;
        }

        return none;
    }

    void fill (Structure& structure, const Template& chosen)
    {
        structure.sections.clear();
        auto bar = 0;

        for (const auto& [kind, bars] : chosen.parts)
        {
            structure.sections.push_back ({ bar, bars, kind, {}, 0, {} });
            bar += bars;
        }
    }

    juce::String describe (const Structure& structure)
    {
        if (structure.sections.empty())
            return "Francesco hasn't marked the song structure.\n";

        juce::String text;
        text << "Style chosen by Francesco: " << styleName (structure.style) << " (" << styleExamples (structure.style) << ").\n";

        for (int i = 0; i < (int) structure.sections.size(); ++i)
        {
            const auto& section = structure.sections[(size_t) i];
            text << "  bars " << (section.startBar + 1) << "-" << section.endBar() << " (" << section.bars << (section.bars == 1 ? " bar" : " bars")
                 << "): " << structure.displayName (i);

            if (section.name.isNotEmpty() && section.name != section.kind)
                text << " (a " << section.kind << ")";

            text << "\n";

            if (section.notes.trim().isNotEmpty())
                text << "    Francesco's notes on this part: " << section.notes.trim().replace ("\n", " / ") << "\n";
        }

        return text;
    }
}
