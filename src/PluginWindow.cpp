#include "PluginWindow.h"
#include "PluginHost.h"
#include "SolColours.h"
#include "effects/FxLook.h"

namespace PluginWindow
{
namespace
{
    constexpr int stripHeight = 32;

    std::vector<Sidechain::Choice> inputChoices (const PluginHost& host)
    {
        return Sidechain::listChoices != nullptr ? Sidechain::listChoices (&host) : std::vector<Sidechain::Choice>();
    }

    // La striscia di Sol DAW e sotto il pannello del plugin
    class Content final : public juce::Component,
                          private juce::Timer
    {
    public:
        // on: l'accensione del posto nella catena (nullptr per uno strumento: niente Bypass)
        Content (std::shared_ptr<void> ownerToKeep, std::atomic<bool>* onToUse, int slotIdToShow, PluginHost& hostToShow)
            : owner (std::move (ownerToKeep)), on (onToUse), slotId (slotIdToShow), host (hostToShow)
        {
            auto* plugin = host.getPlugin();
            editor.reset (plugin->hasEditor() ? plugin->createEditorIfNeeded() : nullptr);

            if (editor == nullptr)
                editor = std::make_unique<juce::GenericAudioProcessorEditor> (*plugin); // un plugin senza pannello: le sue manopole in fila

            addAndMakeVisible (*editor);

            bypass.setLookAndFeel (&FxLook::look());
            bypass.setClickingTogglesState (true);
            bypass.setTooltip ("Bypass: the sound passes through the plugin unchanged");
            bypass.setWantsKeyboardFocus (false);
            bypass.onClick = [this] { if (on != nullptr) on->store (! bypass.getToggleState()); };
            addChildComponent (bypass);
            bypass.setVisible (on != nullptr);

            // I preset del plugin (quelli che dà lui), se ne ha più di uno
            for (int i = 0; i < plugin->getNumPrograms(); ++i)
                programs.addItem (juce::String (i + 1) + ". " + plugin->getProgramName (i), i + 1);

            programs.setTextWhenNothingSelected ("Presets");
            programs.setTooltip ("The plugin's own presets");
            programs.setWantsKeyboardFocus (false);
            programs.onChange = [this]
            {
                if (auto* p = host.getPlugin(); p != nullptr && programs.getSelectedId() > 0)
                    p->setCurrentProgram (programs.getSelectedId() - 1);
            };
            addChildComponent (programs);
            programs.setVisible (plugin->getNumPrograms() > 1);

            automate.setTooltip ("Automation lane for a knob of the plugin, in the Tracks view (touch a knob first: it comes first)");
            automate.setWantsKeyboardFocus (false);
            automate.onClick = [this] { showAutomateMenu(); };
            addChildComponent (automate);
            automate.setVisible (onAutomate != nullptr);

            // Un synth (non un effetto della pagina Plugins) con l'ingresso: il canale che ci entra
            audioIn.setTooltip ("Audio in: another track, group or return plays into the plugin's input (BESSEL's AUDIO PLANET)");
            audioIn.setWantsKeyboardFocus (false);
            audioIn.onClick = [this] { audioInMenu (host, [this] { refresh(); }).showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&audioIn)); };
            addChildComponent (audioIn);
            audioIn.setVisible (on == nullptr && host.hasAudioInput());

            info.setColour (juce::Label::textColourId, SolColours::textDim);
            info.setFont (juce::FontOptions (12.0f));
            info.setJustificationType (juce::Justification::centredRight);
            addAndMakeVisible (info);

            refresh();
            setSize (std::max (420, editor->getWidth()), editor->getHeight() + stripHeight);
            startTimerHz (4);
        }

        ~Content() override
        {
            stopTimer();
            editor = nullptr; // il pannello va via prima del plugin
        }

        int getSlotId() const { return slotId; }
        const PluginHost& getHost() const { return host; }

        // Un plugin che si lascia allargare (es. Aether): le sue misure ammesse, più la striscia in cima
        bool editorResizable() const { return editor->isResizable(); }

        juce::Rectangle<int> editorLimits() const // x, y = minimo; width, height = massimo
        {
            if (const auto* limits = editor->getConstrainer())
                return { std::max (420, limits->getMinimumWidth()), limits->getMinimumHeight() + stripHeight,
                         limits->getMaximumWidth(), limits->getMaximumHeight() + stripHeight };

            return { 420, 200 + stripHeight, 4096, 4096 };
        }
        bool ownerGone() const { return owner.use_count() <= 1; } // nessuno lo tiene più (tolto, traccia cancellata): solo questa finestra

        bool isOn() const { return on == nullptr || on->load(); }

        void paint (juce::Graphics& g) override
        {
            g.fillAll (FxLook::background);
            g.setColour (isOn() ? FxLook::red : FxLook::dim);
            g.fillRect (0, stripHeight - 2, getWidth(), 2);
        }

        void resized() override
        {
            auto strip = getLocalBounds().removeFromTop (stripHeight).reduced (6, 4).withTrimmedBottom (2);
            if (bypass.isVisible())
            {
                bypass.setBounds (strip.removeFromLeft (70));
                strip.removeFromLeft (6);
            }

            if (programs.isVisible())
            {
                programs.setBounds (strip.removeFromLeft (std::min (220, strip.getWidth() / 2)));
                strip.removeFromLeft (6);
            }

            if (automate.isVisible())
            {
                automate.setBounds (strip.removeFromLeft (100));
                strip.removeFromLeft (6);
            }

            if (audioIn.isVisible())
                audioIn.setBounds (strip.removeFromLeft (std::min (190, strip.getWidth() / 2)));

            info.setBounds (strip);

            // Allargando la finestra si allarga il pannello (solo se il plugin lo permette)
            if (editor->isResizable())
                editor->setBounds (getLocalBounds().withTrimmedTop (stripHeight));
            else
                editor->setTopLeftPosition (0, stripHeight);
        }

        // Il pannello del plugin cambia misura (alcuni si allargano): la finestra lo segue
        void childBoundsChanged (juce::Component* child) override
        {
            if (child == editor.get())
                setSize (std::max (420, editor->getWidth()), editor->getHeight() + stripHeight);
        }

        // Il tasto destro sulla striscia: gli stessi comandi dei pulsanti
        void mouseDown (const juce::MouseEvent& event) override
        {
            if (! event.mods.isPopupMenu() || event.y >= stripHeight)
                return;

            juce::PopupMenu menu;
            const juce::Component::SafePointer<Content> safe (this);

            if (audioIn.isVisible())
                menu.addSubMenu (audioInText (host), audioInMenu (host, [safe] { if (safe != nullptr) safe->refresh(); }));

            if (automate.isVisible())
                menu.addItem ("Automation lane for a knob...", [safe] { if (safe != nullptr) safe->showAutomateMenu(); });

            if (bypass.isVisible())
                menu.addItem ("Bypass", true, ! isOn(), [safe] { if (safe != nullptr && safe->on != nullptr) safe->on->store (! safe->on->load()); });

            if (menu.getNumItems() > 0)
                menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
        }

    private:
        void timerCallback() override { refresh(); }

        // In cima l'ultima manopola toccata; poi tutte, a gruppi di 40
        void showAutomateMenu()
        {
            auto* plugin = host.getPlugin();

            if (plugin == nullptr || onAutomate == nullptr)
                return;

            const auto choose = [hostPtr = &host] (const juce::String& id, bool write)
            {
                if (onAutomate != nullptr)
                    onAutomate (*hostPtr, id, write);
            };

            juce::PopupMenu menu;
            menu.addSectionHeader ("Automation lane in the Tracks view");
            const auto touched = host.lastTouchedParameter();

            if (auto* parameter = touched.isNotEmpty() ? host.findParameter (touched) : nullptr)
            {
                const auto name = parameter->getName (60);
                menu.addItem ("Last touched: " + name, [choose, touched] { choose (touched, false); });
                menu.addItem ("Last touched: " + name + ", write it by moving the knob (press Play)", [choose, touched] { choose (touched, true); });
            }
            else
            {
                menu.addItem ("Touch a knob in the plugin: it will be here first", false, false, nullptr);
            }

            menu.addSeparator();
            std::vector<juce::AudioProcessorParameter*> automatable;

            for (auto* parameter : plugin->getParameters())
                if (parameter->isAutomatable())
                    automatable.push_back (parameter);

            constexpr int groupSize = 40;
            const auto total = (int) automatable.size();

            for (int start = 0; start < total; start += groupSize)
            {
                juce::PopupMenu group;

                for (int i = start; i < std::min (total, start + groupSize); ++i)
                    group.addItem (automatable[(size_t) i]->getName (60), [choose, id = PluginHost::idOf (*automatable[(size_t) i])] { choose (id, false); });

                if (total <= groupSize)
                    menu.addSubMenu ("All knobs", group);
                else
                    menu.addSubMenu ("Knobs " + juce::String (start + 1) + "-" + juce::String (std::min (total, start + groupSize)), group);
            }

            menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&automate));
        }

        void refresh()
        {
            if (bypass.getToggleState() == isOn())
            {
                bypass.setToggleState (! isOn(), juce::dontSendNotification);
                repaint();
            }

            if (auto* plugin = host.getPlugin(); plugin != nullptr && programs.isVisible()
                                                     && programs.getSelectedId() != plugin->getCurrentProgram() + 1)
                programs.setSelectedId (plugin->getCurrentProgram() + 1, juce::dontSendNotification);

            if (audioIn.isVisible())
                audioIn.setButtonText (audioInText (host) + juce::String::fromUTF8 (" \xe2\x96\xbe"));

            const auto latency = host.getLatencySamples();
            const auto rate = host.getSampleRate() > 0 ? host.getSampleRate() : 44100.0;
            info.setText (host.getDescription().pluginFormatName
                              + (latency > 0 ? juce::String::fromUTF8 ("  \xc2\xb7  latency ") + juce::String (1000.0 * latency / rate, 1) + " ms (compensated)"
                                             : juce::String::fromUTF8 ("  \xc2\xb7  no latency")),
                          juce::dontSendNotification);
        }

        std::shared_ptr<void> owner; // tiene vivo il plugin finché la finestra è aperta
        std::atomic<bool>* on;
        int slotId;
        PluginHost& host;
        std::unique_ptr<juce::AudioProcessorEditor> editor;
        juce::TextButton bypass { "Bypass" };
        juce::ComboBox programs;
        juce::TextButton automate { juce::String::fromUTF8 ("Automate \xe2\x96\xbe") };
        juce::TextButton audioIn;
        juce::Label info;
    };

    class Window final : public juce::DocumentWindow,
                         private juce::Timer
    {
    public:
        Window (std::shared_ptr<void> owner, std::atomic<bool>* on, int slotId, PluginHost& host, const juce::String& where)
            : juce::DocumentWindow (host.getName() + juce::String::fromUTF8 ("  \xc2\xb7  ") + where, SolColours::panel, closeButton)
        {
            setUsingNativeTitleBar (true);
            content = new Content (std::move (owner), on, slotId, host);
            setContentOwned (content, true);
            setResizable (content->editorResizable(), false);

            if (content->editorResizable())
            {
                const auto limits = content->editorLimits();
                setResizeLimits (limits.getX(), limits.getY(), limits.getWidth(), limits.getHeight());
            }

            centreWithSize (getWidth(), getHeight());
            setVisible (true);
            startTimerHz (2);
        }

        ~Window() override
        {
            stopTimer();
            clearContentComponent(); // il pannello e la striscia via prima di lasciare il plugin
        }

        int getSlotId() const { return content->getSlotId(); }
        const PluginHost& getHost() const { return content->getHost(); }

        void closeButtonPressed() override { closeFor (getHost()); }

    private:
        void timerCallback() override
        {
            if (content->ownerGone())
            {
                stopTimer();
                juce::MessageManager::callAsync ([host = &getHost()] { closeFor (*host); });
            }
        }

        Content* content = nullptr;
    };

    std::vector<std::unique_ptr<Window>>& windows()
    {
        static std::vector<std::unique_ptr<Window>> open;
        return open;
    }
}

namespace
{
    void open (PluginHost& host, std::shared_ptr<void> owner, std::atomic<bool>* on, int slotId, const juce::String& where)
    {
        if (host.isMissing())
            return;

        for (auto& window : windows())
            if (&window->getHost() == &host)
            {
                window->toFront (true);
                return;
            }

        windows().push_back (std::make_unique<Window> (std::move (owner), on, slotId, host, where));
    }
}

juce::PopupMenu audioInMenu (PluginHost& host, std::function<void()> changed)
{
    juce::PopupMenu menu;

    if (! host.hasAudioInput())
    {
        menu.addItem ("This plugin has no audio input", false, false, nullptr);
        return menu;
    }

    const auto request = host.inputRequest();
    const auto choose = [hostPtr = &host, changed] (Sidechain::Kind kind, int index)
    {
        hostPtr->setInputSource (kind, index);

        if (changed != nullptr)
            changed();
    };

    menu.addSectionHeader ("Audio into the plugin's input");
    menu.addItem ("None", true, request.kind == Sidechain::Kind::none, [choose] { choose (Sidechain::Kind::none, -1); });

    for (const auto& choice : inputChoices (host))
        menu.addItem (choice.name, true, request.kind == choice.kind && request.index == choice.index,
                      [choose, choice] { choose (choice.kind, choice.index); });

    menu.addSectionHeader ("Where its sound is taken");
    const std::array<std::pair<Sidechain::Tap, const char*>, 3> taps {{
        { Sidechain::Tap::preEffects, "Before its effects" }, { Sidechain::Tap::postEffects, "After its effects" },
        { Sidechain::Tap::postFader, "After its fader" }
    }};

    for (const auto& [tap, name] : taps)
        menu.addItem (name, true, request.tap == tap, [hostPtr = &host, changed, tap = tap]
        {
            hostPtr->setInputTap (tap);

            if (changed != nullptr)
                changed();
        });

    return menu;
}

juce::String audioInText (const PluginHost& host)
{
    const auto request = host.inputRequest();

    if (request.kind != Sidechain::Kind::none)
        for (const auto& choice : inputChoices (host))
            if (choice.kind == request.kind && choice.index == request.index)
                return "Audio in: " + choice.name;

    return "Audio in: none";
}

void show (std::shared_ptr<EffectChain::Slot> slot, const juce::String& where)
{
    if (auto* host = slot != nullptr ? dynamic_cast<PluginHost*> (slot->processor.get()) : nullptr)
        open (*host, slot, &slot->on, slot->id, where);
}

void show (PluginHost& host, std::shared_ptr<void> owner, const juce::String& where)
{
    open (host, std::move (owner), nullptr, -1, where);
}

void closeFor (int slotId)
{
    auto& list = windows();
    list.erase (std::remove_if (list.begin(), list.end(), [slotId] (const auto& w) { return slotId >= 0 && w->getSlotId() == slotId; }), list.end());
}

void closeFor (const PluginHost& host)
{
    auto& list = windows();
    list.erase (std::remove_if (list.begin(), list.end(), [&host] (const auto& w) { return &w->getHost() == &host; }), list.end());
}

void closeAll()
{
    windows().clear();
}
}
