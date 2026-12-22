#include "ManualWindow.h"
#include "HelpWindows.h"
#include "Manual.h"
#include "SolColours.h"

namespace
{
    const juce::Colour pink { 0xffff9a9e }; // titoli e collegamenti, come nella finestra delle scorciatoie
    const juce::Colour pageColour { 0xff121418 };
    constexpr float margin = 20.0f;
    constexpr float bodySize = 14.0f;

    juce::Font makeFont (float size, bool bold = false)
    {
        return juce::Font (juce::FontOptions (size, bold ? juce::Font::bold : juce::Font::plain));
    }

    float widthOf (const juce::Font& font, const juce::String& text)
    {
        return juce::GlyphArrangement::getStringWidth (font, text);
    }

    juce::String linkName (const juce::String& id)
    {
        if (id == Manual::shortcutsLink)
            return "Keyboard shortcuts";

        const auto* chapter = Manual::find (id);
        return chapter != nullptr ? chapter->shortTitle : id;
    }

    //==============================================================================
    // La pagina del capitolo: le parole messe una per una, così i tasti sono tastini e i collegamenti si cliccano
    class PageView final : public juce::Component
    {
    public:
        std::function<void (const juce::String&)> onLink;

        void setChapter (const Manual::Chapter* newChapter, const juce::StringArray& newWords)
        {
            chapter = newChapter;
            words = newWords;
            layOut();
        }

        void setWidthAndLayOut (int width)
        {
            if (width == getWidth() && ! pieces.empty())
                return;

            setSize (width, std::max (getHeight(), 1));
            layOut();
        }

        // Dove sta la prima parola cercata (-1 = nessuna)
        float firstHighlight() const
        {
            for (const auto& piece : pieces)
                if (piece.highlighted)
                    return piece.area.getY();

            return -1.0f;
        }

        void paint (juce::Graphics& g) override
        {
            if (separatorY >= 0.0f)
            {
                g.setColour (SolColours::outline);
                g.fillRect (margin, separatorY, (float) getWidth() - margin * 2.0f, 1.0f);
            }

            for (const auto& box : tipBoxes)
            {
                g.setColour (SolColours::raisedLight);
                g.fillRect (box);
                g.setColour (SolColours::accent);
                g.fillRect (box.withWidth (3.0f));
            }

            for (size_t i = 0; i < pieces.size(); ++i)
            {
                const auto& piece = pieces[i];

                if (piece.highlighted)
                {
                    g.setColour (SolColours::accentDark);
                    g.fillRoundedRectangle (piece.area.withSizeKeepingCentre (piece.area.getWidth() + 4.0f, piece.font.getHeight() + 4.0f), 3.0f);
                }

                if (piece.isKey)
                {
                    const auto chip = piece.area.withSizeKeepingCentre (piece.area.getWidth(), 19.0f);
                    g.setColour (SolColours::raisedLight.brighter (0.15f));
                    g.fillRoundedRectangle (chip, 4.0f);
                    g.setColour (juce::Colour (0xff3e434c));
                    g.drawRoundedRectangle (chip.reduced (0.5f), 4.0f, 1.0f);
                }

                g.setColour (piece.colour);
                g.setFont (piece.font);
                g.drawText (piece.text, piece.area, piece.isKey ? juce::Justification::centred : juce::Justification::centredLeft, false);

                if (piece.link.isNotEmpty())
                {
                    // Un collegamento di più parole ha una sola riga sotto, anche negli spazi
                    auto left = piece.area.getX();

                    if (i > 0 && pieces[i - 1].link == piece.link && juce::exactlyEqual (pieces[i - 1].area.getY(), piece.area.getY()))
                        left = pieces[i - 1].area.getRight();

                    g.fillRect (left, piece.area.getCentreY() + piece.font.getHeight() * 0.42f, piece.area.getRight() - left, 1.0f);
                }
            }
        }

        void mouseMove (const juce::MouseEvent& event) override
        {
            setMouseCursor (linkAt (event.position).isNotEmpty() ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
        }

        void mouseUp (const juce::MouseEvent& event) override
        {
            const auto link = linkAt (event.position);

            if (link.isNotEmpty() && event.mouseWasClicked() && onLink != nullptr)
                onLink (link);
        }

    private:
        struct Piece
        {
            juce::Rectangle<float> area;
            juce::String text;
            juce::Font font { juce::FontOptions() };
            juce::Colour colour;
            bool isKey = false, highlighted = false;
            juce::String link;
        };

        juce::String linkAt (juce::Point<float> position) const
        {
            for (const auto& piece : pieces)
                if (piece.link.isNotEmpty() && piece.area.contains (position))
                    return piece.link;

            return {};
        }

        bool isSearched (const juce::String& word) const
        {
            for (const auto& searched : words)
                if (word.containsIgnoreCase (searched))
                    return true;

            return false;
        }

        // Mette le parole in righe tra left e right, a partire da top; dà il fondo dell'ultima riga.
        // Una parola senza spazio prima resta attaccata a quella di prima, per esempio la virgola dopo un tasto.
        float flow (const std::vector<Manual::Span>& spans, float size, bool bold, juce::Colour colour, float left, float right, float top)
        {
            using Kind = Manual::Span::Kind;

            struct Token
            {
                juce::String text;
                Kind kind;
                juce::String link;
                bool spaceBefore;
            };

            std::vector<Token> tokens;
            auto pendingSpace = false;

            for (const auto& span : spans)
            {
                if (span.kind == Kind::key)
                {
                    tokens.push_back ({ span.text, span.kind, {}, pendingSpace });
                    pendingSpace = false;
                    continue;
                }

                juce::String word;

                for (auto c : span.text)
                {
                    if (juce::CharacterFunctions::isWhitespace (c))
                    {
                        if (word.isNotEmpty())
                            tokens.push_back ({ word, span.kind, span.target, pendingSpace });

                        word.clear();
                        pendingSpace = true;
                        continue;
                    }

                    word += c;
                }

                if (word.isNotEmpty())
                {
                    tokens.push_back ({ word, span.kind, span.target, pendingSpace });
                    pendingSpace = false;
                }
            }

            const auto plainFont = makeFont (size, bold);
            const auto boldFont = makeFont (size, true);
            const auto keyFont = makeFont (size - 1.5f);
            const auto lineHeight = std::round (size * 1.6f);
            const auto space = widthOf (plainFont, " ");
            auto x = left, lineTop = top;

            for (const auto& token : tokens)
            {
                const auto isKey = token.kind == Kind::key;
                const auto& font = isKey ? keyFont : token.kind == Kind::bold ? boldFont : plainFont;
                const auto width = widthOf (font, token.text) + (isKey ? 12.0f : 0.0f);
                auto gap = token.spaceBefore && x > left ? space : 0.0f;

                if (isKey && x > left && ! token.spaceBefore)
                    gap = 1.0f;

                if (x + gap + width > right && x > left)
                {
                    x = left;
                    lineTop += lineHeight;
                    gap = 0.0f;
                }

                Piece piece;
                piece.area = { x + gap, lineTop, width, lineHeight };
                piece.text = token.text;
                piece.font = font;
                piece.isKey = isKey;
                piece.link = token.kind == Kind::link ? token.link : juce::String();
                piece.colour = piece.link.isNotEmpty() ? pink : token.kind == Kind::bold ? juce::Colours::white : colour;
                piece.highlighted = ! isKey && isSearched (token.text);
                pieces.push_back (piece);

                x += gap + width;
            }

            return lineTop + lineHeight;
        }

        void layOut()
        {
            pieces.clear();
            tipBoxes.clear();
            separatorY = -1.0f;

            const auto width = (float) getWidth();
            const auto right = width - margin;
            auto y = 14.0f;

            if (chapter == nullptr || width < 100.0f)
            {
                repaint();
                return;
            }

            // Il titolo e, sulla stessa riga se c'è posto, dove si trova nella DAW
            Piece title;
            title.font = makeFont (22.0f, true);
            title.text = chapter->title;
            title.colour = juce::Colours::white;
            title.area = { margin, y, widthOf (title.font, title.text) + 2.0f, 32.0f };
            pieces.push_back (title);

            if (chapter->place.isNotEmpty())
            {
                Piece place;
                place.font = makeFont (11.5f);
                place.text = chapter->place;
                place.colour = SolColours::textDim;
                const auto placeWidth = widthOf (place.font, place.text) + 2.0f;
                const auto sameLine = right - placeWidth > title.area.getRight() + 16.0f;
                place.area = sameLine ? juce::Rectangle<float> (right - placeWidth, y + 6.0f, placeWidth, 24.0f)
                                      : juce::Rectangle<float> (margin, y + 30.0f, placeWidth, 18.0f);
                pieces.push_back (place);

                if (! sameLine)
                    y += 18.0f;
            }

            y += 40.0f;

            if (! chapter->written)
            {
                y = flow (Manual::parseSpans ("This chapter isn't written yet: it comes with the next delivery of the manual."),
                          bodySize, false, SolColours::text, margin, right, y) + 8.0f;
                y = flow (Manual::parseSpans ("Meanwhile you can start from {Getting started|" + Manual::firstChapter()
                                              + "}, or hold the mouse still over a button: a short explanation appears."),
                          bodySize, false, SolColours::text, margin, right, y);
            }

            auto previous = Manual::Block::Kind::paragraph;

            for (const auto& block : chapter->blocks)
            {
                using Kind = Manual::Block::Kind;

                if (previous == Kind::bullet && block.kind != Kind::bullet)
                    y += 8.0f; // un po' d'aria dopo un elenco

                previous = block.kind;

                switch (block.kind)
                {
                    case Kind::heading:
                        y = flow (block.spans, 15.5f, true, pink, margin, right, y + 8.0f) + 2.0f;
                        break;

                    case Kind::paragraph:
                        y = flow (block.spans, bodySize, false, SolColours::text, margin, right, y) + 8.0f;
                        break;

                    case Kind::bullet:
                    {
                        Piece bullet;
                        bullet.font = makeFont (bodySize, true);
                        bullet.text = juce::String::fromUTF8 ("\xe2\x80\xa2");
                        bullet.colour = SolColours::accentLight;
                        bullet.area = { margin + 4.0f, y, 10.0f, std::round (bodySize * 1.6f) };
                        pieces.push_back (bullet);
                        y = flow (block.spans, bodySize, false, SolColours::text, margin + 20.0f, right, y) + 2.0f;
                        break;
                    }

                    case Kind::tip:
                    {
                        const auto top = y + 6.0f;
                        const auto bottom = flow (block.spans, bodySize, false, SolColours::text, margin + 16.0f, right - 12.0f, top + 8.0f) + 8.0f;
                        tipBoxes.push_back ({ margin, top, width - margin * 2.0f, bottom - top });
                        y = bottom + 14.0f;
                        break;
                    }
                }
            }

            // In fondo: "Vedi anche", sotto una linea sottile
            if (! chapter->seeAlso.isEmpty())
            {
                separatorY = y + 12.0f;
                std::vector<Manual::Span> spans { { Manual::Span::Kind::text, "See also: ", {} } };

                for (const auto& id : chapter->seeAlso)
                {
                    if (spans.size() > 1)
                        spans.push_back ({ Manual::Span::Kind::text, juce::String::fromUTF8 (" \xc2\xb7 "), {} });

                    spans.push_back ({ Manual::Span::Kind::link, linkName (id), id });
                }

                y = flow (spans, 13.0f, false, SolColours::textDim, margin, right, separatorY + 8.0f);
            }

            setSize (getWidth(), (int) std::ceil (y + 12.0f));
            repaint();
        }

        const Manual::Chapter* chapter = nullptr;
        juce::StringArray words;
        std::vector<Piece> pieces;
        std::vector<juce::Rectangle<float>> tipBoxes;
        float separatorY = -1.0f;
    };

    //==============================================================================
    // L'indice: un gruppo per colonna, i capitoli sotto. Con una ricerca, quelli che non c'entrano si spengono.
    class ChapterIndex final : public juce::Component
    {
    public:
        std::function<void (const juce::String&)> onChoose;

        ChapterIndex()
        {
            for (const auto& chapter : Manual::chapters())
            {
                if (groups.empty() || groups.back().name != chapter.group)
                    groups.push_back ({ chapter.group, {} });

                groups.back().chapters.push_back (&chapter);
            }
        }

        int preferredHeight() const
        {
            size_t most = 0;

            for (const auto& group : groups)
                most = std::max (most, group.chapters.size());

            return titleHeight + (int) most * rowHeight + 4;
        }

        void setCurrent (const juce::String& id)
        {
            current = id;
            repaint();
        }

        void setFound (bool isSearching, const juce::StringArray& foundIds)
        {
            searching = isSearching;
            found = foundIds;
            repaint();
        }

        void paint (juce::Graphics& g) override
        {
            for (size_t column = 0; column < groups.size(); ++column)
            {
                const auto area = columnArea ((int) column);
                g.setColour (pink);
                g.setFont (makeFont (11.0f, true));
                g.drawText (groups[column].name.toUpperCase(), area.withHeight (titleHeight - 4).reduced (6, 0), juce::Justification::bottomLeft, true);

                for (size_t row = 0; row < groups[column].chapters.size(); ++row)
                {
                    const auto* chapter = groups[column].chapters[row];
                    const auto box = entryArea ((int) column, (int) row);
                    const auto isCurrent = chapter->id == current;
                    const auto isFound = found.contains (chapter->id);

                    if (isCurrent)
                    {
                        g.setColour (SolColours::accentDark);
                        g.fillRoundedRectangle (box.toFloat(), 4.0f);
                    }
                    else if (box.contains (hovered))
                    {
                        g.setColour (SolColours::raisedLight);
                        g.fillRoundedRectangle (box.toFloat(), 4.0f);
                    }

                    auto colour = chapter->written ? SolColours::text : SolColours::textDim;

                    if (searching)
                        colour = isFound ? juce::Colours::white : SolColours::textDim.withAlpha (0.45f);

                    if (isCurrent)
                        colour = juce::Colours::white;

                    g.setColour (colour);
                    g.setFont (makeFont (13.0f, searching && isFound));
                    g.drawText (chapter->shortTitle, box.reduced (8, 0), juce::Justification::centredLeft, true);

                    if (searching && isFound)
                    {
                        g.setColour (SolColours::accentLight);
                        g.fillEllipse ((float) box.getRight() - 12.0f, (float) box.getCentreY() - 3.0f, 6.0f, 6.0f);
                    }
                }
            }
        }

        void mouseMove (const juce::MouseEvent& event) override
        {
            hovered = event.getPosition();
            setMouseCursor (chapterAt (hovered) != nullptr ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
            repaint();
        }

        void mouseExit (const juce::MouseEvent&) override
        {
            hovered = { -1, -1 };
            repaint();
        }

        void mouseUp (const juce::MouseEvent& event) override
        {
            if (const auto* chapter = chapterAt (event.getPosition()); chapter != nullptr && event.mouseWasClicked() && onChoose != nullptr)
                onChoose (chapter->id);
        }

    private:
        static constexpr int titleHeight = 22;
        static constexpr int rowHeight = 23;

        struct Group
        {
            juce::String name;
            std::vector<const Manual::Chapter*> chapters;
        };

        juce::Rectangle<int> columnArea (int column) const
        {
            const auto width = getWidth() / std::max (1, (int) groups.size());
            return { column * width, 0, width - 8, getHeight() };
        }

        juce::Rectangle<int> entryArea (int column, int row) const
        {
            return columnArea (column).withY (titleHeight + row * rowHeight).withHeight (rowHeight - 2);
        }

        const Manual::Chapter* chapterAt (juce::Point<int> position) const
        {
            for (size_t column = 0; column < groups.size(); ++column)
                for (size_t row = 0; row < groups[column].chapters.size(); ++row)
                    if (entryArea ((int) column, (int) row).contains (position))
                        return groups[column].chapters[row];

            return nullptr;
        }

        std::vector<Group> groups;
        juce::String current;
        bool searching = false;
        juce::StringArray found;
        juce::Point<int> hovered { -1, -1 };
    };

    //==============================================================================

    juce::String lastChapter; // l'ultimo visto, per Aiuto → Manuale

    class ManualContent final : public juce::Component
    {
    public:
        ManualContent()
        {
            page.onLink = [this] (const juce::String& id) { follow (id); };
            viewport.setViewedComponent (&page, false);
            viewport.setScrollBarsShown (true, false);
            viewport.setScrollBarThickness (10);
            addAndMakeVisible (viewport);

            backButton.setTooltip (juce::String::fromUTF8 ("Back to the previous chapter (Alt+\xe2\x86\x90)"));
            backButton.setWantsKeyboardFocus (false);
            backButton.onClick = [this] { goBack(); };
            addAndMakeVisible (backButton);

            search.setTextToShowWhenEmpty ("Search the manual (for example \"sample\" or \"octave\")", SolColours::textDim);
            search.setJustification (juce::Justification::centredLeft);
            search.setIndents (8, 0);
            search.onTextChange = [this] { searchChanged(); };
            search.onReturnKey = [this] { openFirstFound(); };
            search.onEscapeKey = [this] { search.clear(); searchChanged(); grabKeyboardFocus(); };
            addAndMakeVisible (search);

            foundLabel.setColour (juce::Label::textColourId, SolColours::textDim);
            foundLabel.setFont (juce::FontOptions (12.0f));
            addAndMakeVisible (foundLabel);

            index.onChoose = [this] (const juce::String& id) { showChapter (id); };
            addAndMakeVisible (index);

            setWantsKeyboardFocus (true);
            setSize (900, 640);
        }

        void showChapter (const juce::String& id, bool rememberCurrent = true)
        {
            const auto* chapter = Manual::find (id);

            if (chapter == nullptr || id == currentId)
                return;

            if (rememberCurrent && currentId.isNotEmpty())
                history.add (currentId);

            currentId = id;
            lastChapter = id;
            page.setChapter (chapter, words);
            index.setCurrent (id);
            backButton.setEnabled (! history.isEmpty());
            scrollToFirstWord();
        }

        void paint (juce::Graphics& g) override
        {
            g.fillAll (SolColours::panel);

            // Il riquadro del capitolo, con il bordo rosso
            const auto frame = viewport.getBounds().toFloat().expanded (1.0f, 6.0f);
            g.setColour (pageColour);
            g.fillRoundedRectangle (frame, 6.0f);
            g.setColour (SolColours::accent);
            g.drawRoundedRectangle (frame.reduced (0.5f), 6.0f, 1.0f);
        }

        void resized() override
        {
            auto area = getLocalBounds().reduced (12);

            index.setBounds (area.removeFromBottom (index.preferredHeight()));
            area.removeFromBottom (10);

            auto row = area.removeFromBottom (28);
            backButton.setBounds (row.removeFromLeft (84));
            row.removeFromLeft (8);
            search.setBounds (row.removeFromLeft (std::min (380, row.getWidth() / 2)));
            row.removeFromLeft (8);
            foundLabel.setBounds (row.removeFromLeft (120));
            area.removeFromBottom (14);

            viewport.setBounds (area.reduced (1, 6));
            page.setWidthAndLayOut (viewport.getWidth() - viewport.getScrollBarThickness());
        }

        bool keyPressed (const juce::KeyPress& key) override
        {
            auto position = viewport.getViewPosition();
            const auto pageStep = viewport.getHeight() - 40;

            if (key == juce::KeyPress ('f', juce::ModifierKeys::commandModifier, 0))
            {
                search.grabKeyboardFocus();
                return true;
            }

            if (key == juce::KeyPress (juce::KeyPress::leftKey, juce::ModifierKeys::altModifier, 0)
                || key == juce::KeyPress (juce::KeyPress::backspaceKey))
            {
                goBack();
                return true;
            }

            if (key.isKeyCode (juce::KeyPress::upKey))            position.y -= 40;
            else if (key.isKeyCode (juce::KeyPress::downKey))     position.y += 40;
            else if (key.isKeyCode (juce::KeyPress::pageUpKey))   position.y -= pageStep;
            else if (key.isKeyCode (juce::KeyPress::pageDownKey)) position.y += pageStep;
            else if (key.isKeyCode (juce::KeyPress::spaceKey))    position.y += pageStep;
            else if (key.isKeyCode (juce::KeyPress::homeKey))     position.y = 0;
            else if (key.isKeyCode (juce::KeyPress::endKey))      position.y = page.getHeight();
            else return false;

            viewport.setViewPosition (position);
            return true;
        }

        void visibilityChanged() override
        {
            if (isShowing())
                grabKeyboardFocus();
        }

    private:
        void follow (const juce::String& id)
        {
            if (id == Manual::shortcutsLink)
                HelpWindows::showShortcuts (*this);
            else
                showChapter (id);
        }

        void goBack()
        {
            if (history.isEmpty())
                return;

            const auto previous = history[history.size() - 1];
            history.remove (history.size() - 1);
            showChapter (previous, false);
        }

        void searchChanged()
        {
            const auto query = search.getText();
            words = Manual::searchWords (query);
            const auto found = Manual::search (Manual::chapters(), query);
            index.setFound (! words.isEmpty(), found);

            foundLabel.setText (words.isEmpty() ? juce::String()
                                : found.isEmpty() ? juce::String ("No chapters")
                                : found.size() == 1 ? juce::String ("1 chapter") : juce::String (found.size()) + " chapters",
                                juce::dontSendNotification);

            page.setChapter (Manual::find (currentId), words);
            scrollToFirstWord();
        }

        // Invio nella ricerca: il primo capitolo trovato, se non sei già su uno di quelli
        void openFirstFound()
        {
            const auto found = Manual::search (Manual::chapters(), search.getText());

            if (! found.isEmpty() && ! found.contains (currentId))
                showChapter (found[0]);
        }

        void scrollToFirstWord()
        {
            const auto y = page.firstHighlight();
            viewport.setViewPosition (0, y >= 0.0f ? std::max (0, (int) y - 40) : 0);
        }

        PageView page;
        juce::Viewport viewport;
        juce::TextButton backButton { juce::String::fromUTF8 ("\xe2\x86\x90 Back") };
        juce::TextEditor search;
        juce::Label foundLabel;
        ChapterIndex index;

        juce::String currentId;
        juce::StringArray history, words;
    };

    juce::Component::SafePointer<juce::DialogWindow> manualWindow;
}

namespace ManualWindow
{
    void show (juce::Component& parent, const juce::String& chapterId)
    {
        auto id = chapterId.isNotEmpty() ? chapterId : lastChapter.isNotEmpty() ? lastChapter : Manual::firstChapter();

        if (Manual::find (id) == nullptr)
            id = Manual::firstChapter();

        if (manualWindow != nullptr)
        {
            if (auto* content = dynamic_cast<ManualContent*> (manualWindow->getContentComponent()))
                content->showChapter (id);

            manualWindow->toFront (true);
            return;
        }

        auto content = std::make_unique<ManualContent>();
        content->showChapter (id);

        juce::DialogWindow::LaunchOptions options;
        options.content.setOwned (content.release());
        options.dialogTitle = "Sol DAW Manual";
        options.dialogBackgroundColour = SolColours::panel;
        options.componentToCentreAround = &parent;
        options.escapeKeyTriggersCloseButton = true;
        options.useNativeTitleBar = true;
        options.resizable = true;
        manualWindow = options.launchAsync();

        if (manualWindow != nullptr)
            manualWindow->setResizeLimits (680, 480, 2400, 1600);
    }
}
