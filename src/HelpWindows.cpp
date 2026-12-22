#include "HelpWindows.h"
#include "Shortcuts.h"
#include "SolColours.h"

namespace
{
    constexpr int groupHeight = 26;
    constexpr int rowHeight = 21;

    // L'elenco, già filtrato dalla ricerca: il nome del gruppo in rosso, poi le righe "cosa ... tasti"
    class ShortcutList final : public juce::Component
    {
    public:
        void setFilter (const juce::String& text)
        {
            filter = text.trim();
            shown.clear();

            for (const auto& shortcut : Shortcuts::all())
                if (filter.isEmpty() || juce::String (shortcut.action).containsIgnoreCase (filter)
                    || juce::String (shortcut.keys).containsIgnoreCase (filter) || juce::String (shortcut.group).containsIgnoreCase (filter))
                    shown.push_back (&shortcut);

            auto height = 8;

            for (size_t i = 0; i < shown.size(); ++i)
                height += (i == 0 || shown[i]->group != shown[i - 1]->group ? groupHeight : 0) + rowHeight;

            setSize (getWidth(), std::max (height, 40));
            repaint();
        }

        void paint (juce::Graphics& g) override
        {
            if (shown.empty())
            {
                g.setColour (SolColours::textDim);
                g.setFont (juce::FontOptions (13.0f));
                g.drawText ("No shortcut with \"" + filter + "\"", getLocalBounds().reduced (12, 0), juce::Justification::centredLeft);
                return;
            }

            auto y = 4;
            const auto keysWidth = getWidth() * 45 / 100;

            for (size_t i = 0; i < shown.size(); ++i)
            {
                if (i == 0 || shown[i]->group != shown[i - 1]->group)
                {
                    g.setColour (juce::Colour (0xffff9a9e));
                    g.setFont (juce::FontOptions (11.5f, juce::Font::bold));
                    g.drawText (juce::String (shown[i]->group).toUpperCase(), 12, y + 8, getWidth() - 24, 16, juce::Justification::bottomLeft);
                    y += groupHeight;
                }

                g.setColour (SolColours::text);
                g.setFont (juce::FontOptions (13.0f));
                g.drawText (juce::String::fromUTF8 (shown[i]->action), 12, y, getWidth() - keysWidth - 24, rowHeight, juce::Justification::centredLeft, true);

                g.setColour (SolColours::textDim.brighter (0.3f));
                g.drawText (juce::String::fromUTF8 (shown[i]->keys), getWidth() - keysWidth - 12, y, keysWidth, rowHeight, juce::Justification::centredRight, true);

                g.setColour (SolColours::outline.withAlpha (0.5f));
                g.fillRect (12, y + rowHeight - 1, getWidth() - 24, 1);
                y += rowHeight;
            }
        }

    private:
        juce::String filter;
        std::vector<const Shortcuts::Shortcut*> shown;
    };

    class ShortcutsContent final : public juce::Component
    {
    public:
        ShortcutsContent()
        {
            search.setTextToShowWhenEmpty ("Search (for example \"copy\" or \"Ctrl+E\")", SolColours::textDim);
            search.onTextChange = [this] { list.setFilter (search.getText()); };
            search.onEscapeKey = [this] { search.clear(); list.setFilter ({}); };
            addAndMakeVisible (search);

            viewport.setViewedComponent (&list, false);
            viewport.setScrollBarsShown (true, false);
            addAndMakeVisible (viewport);

            setSize (520, 560);
            list.setFilter ({});
        }

        void paint (juce::Graphics& g) override
        {
            g.fillAll (SolColours::panel);
        }

        void resized() override
        {
            auto area = getLocalBounds().reduced (10);
            search.setBounds (area.removeFromTop (28));
            area.removeFromTop (8);
            viewport.setBounds (area);
            list.setSize (area.getWidth() - viewport.getScrollBarThickness(), list.getHeight());
            list.setFilter (search.getText());
        }

        void visibilityChanged() override
        {
            if (isShowing())
                search.grabKeyboardFocus();
        }

    private:
        juce::TextEditor search;
        juce::Viewport viewport;
        ShortcutList list;
    };

    juce::Component::SafePointer<juce::DialogWindow> shortcutsWindow;
}

namespace HelpWindows
{
    void showShortcuts (juce::Component& parent)
    {
        if (shortcutsWindow != nullptr)
        {
            shortcutsWindow->toFront (true);
            return;
        }

        juce::DialogWindow::LaunchOptions options;
        options.content.setOwned (new ShortcutsContent());
        options.dialogTitle = "Keyboard shortcuts";
        options.dialogBackgroundColour = SolColours::panel;
        options.componentToCentreAround = &parent;
        options.escapeKeyTriggersCloseButton = true;
        options.useNativeTitleBar = true;
        options.resizable = true;
        shortcutsWindow = options.launchAsync();
    }

    void showAbout (juce::Component& parent)
    {
        auto* app = juce::JUCEApplicationBase::getInstance();
        const auto version = app != nullptr ? app->getApplicationVersion() : juce::String();

        juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                          .withIconType (juce::MessageBoxIconType::InfoIcon)
                                          .withTitle ("Sol DAW")
                                          .withMessage ("Version " + version + "\n\n"
                                                        "Franco's DAW, written together with Claude (Anthropic).\n\n"
                                                        "Built with JUCE " + juce::SystemStats::getJUCEVersion().fromFirstOccurrenceOf ("v", false, false)
                                                        + ".\nHome-made sounds, sampler and drums.")
                                          .withButton ("OK", 0)
                                          .withAssociatedComponent (&parent),
                                      nullptr);
    }
}
