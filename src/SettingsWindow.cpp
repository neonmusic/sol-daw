#include "SettingsWindow.h"
#include "FileDialogs.h"
#include "IntroSound.h"
#include "Manual.h"
#include "ManualWindow.h"
#include "PluginLibrary.h"
#include "SolColours.h"
#include "SolChat.h"

namespace SettingsWindow
{
namespace
{
    constexpr auto lastPageKey = "settingsPage";
    constexpr int labelWidth = 110;
    constexpr int rowHeight = 26;
    constexpr int rowGap = 8;

    // Etichetta grigia a sinistra di ogni riga
    void setUpLabel (juce::Label& label, const juce::String& text, juce::Component& parent)
    {
        label.setText (text, juce::dontSendNotification);
        label.setColour (juce::Label::textColourId, SolColours::textDim);
        label.setFont (juce::FontOptions (13.0f));
        parent.addAndMakeVisible (label);
    }

    void setUpButton (juce::Button& button, juce::Component& parent)
    {
        button.setWantsKeyboardFocus (false);
        parent.addAndMakeVisible (button);
    }

    juce::String money (double dollars)
    {
        return "$ " + juce::String (dollars, 2);
    }

    //==============================================================================
    // Audio

    class AudioPage final : public juce::Component,
                            private juce::ChangeListener,
                            private juce::Timer
    {
    public:
        explicit AudioPage (const Context& contextToUse) : context (contextToUse)
        {
            setUpLabel (outputLabel, "Output", *this);
            setUpLabel (inputLabel, "Input", *this);
            setUpLabel (rateLabel, "Sample rate", *this);
            setUpLabel (bufferLabel, "Buffer", *this);
            setUpLabel (inputsLabel, "Inputs", *this);
            setUpLabel (masterLabel, "Master on", *this);

            for (auto* box : { &outputBox, &inputBox, &rateBox, &bufferBox })
            {
                box->setWantsKeyboardFocus (false);
                addAndMakeVisible (*box);
            }

            outputBox.setTooltip ("The audio interface the sound comes out of (for example the UMC404HD)");
            inputBox.setTooltip ("The interface the sound comes in from, to record audio tracks");
            bufferBox.setTooltip ("Smaller: the keyboard responds sooner, but the computer works harder. "
                                  "If you hear clicks, raise it.");

            outputBox.onChange = [this] { apply ([this] (Setup& s) { s.outputDeviceName = outputBox.getText(); }); };
            inputBox.onChange = [this]
            {
                apply ([this] (Setup& s) { s.inputDeviceName = inputBox.getSelectedId() == noneId ? juce::String() : inputBox.getText(); });
                passThroughPipeWireIfBusy();
            };
            rateBox.onChange = [this]
            {
                if (juce::isPositiveAndBelow (rateBox.getSelectedItemIndex(), rates.size()))
                    apply ([this] (Setup& s) { s.sampleRate = rates[rateBox.getSelectedItemIndex()]; });
            };
            bufferBox.onChange = [this]
            {
                if (juce::isPositiveAndBelow (bufferBox.getSelectedItemIndex(), bufferSizes.size()))
                    apply ([this] (Setup& s) { s.bufferSize = bufferSizes[bufferBox.getSelectedItemIndex()]; });
            };

            testButton.setTooltip ("A short beep on the Master outputs");
            testButton.onClick = [this] { context.deviceManager.playTestSound(); };
            setUpButton (testButton, *this);

            statusLabel.setColour (juce::Label::textColourId, SolColours::textDim);
            addAndMakeVisible (statusLabel);
            noInputsLabel.setText ("Choose an input interface to turn the inputs on", juce::dontSendNotification);
            noInputsLabel.setColour (juce::Label::textColourId, SolColours::textDim);
            addChildComponent (noInputsLabel);
            errorLabel.setColour (juce::Label::textColourId, SolColours::accentLight);
            addAndMakeVisible (errorLabel);

            context.deviceManager.addChangeListener (this);
            refresh();
            passThroughPipeWireIfBusy(); // una scelta di prima, ora occupata
            startTimerHz (2);
        }

        ~AudioPage() override
        {
            context.deviceManager.removeChangeListener (this);
        }

        void resized() override
        {
            auto area = getLocalBounds().reduced (16, 14);
            auto row = [&area] { auto r = area.removeFromTop (rowHeight); area.removeFromTop (rowGap); return r; };

            for (auto [label, box] : { std::pair { &outputLabel, &outputBox }, std::pair { &inputLabel, &inputBox },
                                       std::pair { &rateLabel, &rateBox }, std::pair { &bufferLabel, &bufferBox } })
            {
                auto r = row();
                label->setBounds (r.removeFromLeft (labelWidth));
                box->setBounds (r);
            }

            auto inputs = row();
            inputsLabel.setBounds (inputs.removeFromLeft (labelWidth));
            noInputsLabel.setBounds (inputs);

            for (auto* button : inputButtons)
            {
                button->setBounds (inputs.removeFromLeft (34));
                inputs.removeFromLeft (4);
            }

            auto master = row();
            masterLabel.setBounds (master.removeFromLeft (labelWidth));

            for (auto* button : masterButtons)
            {
                button->setBounds (master.removeFromLeft (48));
                master.removeFromLeft (4);
            }

            area.removeFromTop (4);
            auto test = row();
            test.removeFromLeft (labelWidth);
            testButton.setBounds (test.removeFromLeft (130));
            test.removeFromLeft (10);
            statusLabel.setBounds (test);

            errorLabel.setBounds (area.removeFromTop (40));
        }

    private:
        using Setup = juce::AudioDeviceManager::AudioDeviceSetup;
        static constexpr int noneId = 1;
        static constexpr auto pipeWireName = "PipeWire Sound Server";

        void changeListenerCallback (juce::ChangeBroadcaster*) override { refresh(); }

        void timerCallback() override
        {
            auto& manager = context.deviceManager;
            auto* device = manager.getCurrentAudioDevice();

            if (device == nullptr)
            {
                statusLabel.setText ("No audio interface open", juce::dontSendNotification);
                return;
            }

            juce::String text ("Load " + juce::String (juce::roundToInt (manager.getCpuUsage() * 100.0)) + " %");

            if (const auto dropouts = device->getXRunCount(); dropouts >= 0)
                text << juce::String::fromUTF8 ("  \xc2\xb7  Dropouts ") << dropouts;

            statusLabel.setText (text, juce::dontSendNotification);
        }

        // Cambia una cosa della scheda; se non va, lo dice sotto
        void apply (const std::function<void (Setup&)>& change)
        {
            auto setup = context.deviceManager.getAudioDeviceSetup();
            change (setup);
            const auto error = context.deviceManager.setAudioDeviceSetup (setup, true);
            errorLabel.setText (error.isEmpty() ? juce::String() : "Can't open the interface: " + error, juce::dontSendNotification);

            if (error.isEmpty() && context.onAudioChosen != nullptr)
                context.onAudioChosen();

            refresh();
        }

        // Su Linux PipeWire tiene già le schede: aperta direttamente, una scheda occupata si apre senza ingressi.
        // Allora si passa da PipeWire, che fa arrivare il suono della scheda scelta come ingresso nel sistema.
        void passThroughPipeWireIfBusy()
        {
            auto& manager = context.deviceManager;
            auto* type = manager.getCurrentDeviceTypeObject();
            auto* device = manager.getCurrentAudioDevice();
            const auto chosen = manager.getAudioDeviceSetup().inputDeviceName;

            if (type == nullptr || device == nullptr || chosen.isEmpty() || chosen == pipeWireName
                || ! device->getInputChannelNames().isEmpty() || ! type->getDeviceNames (true).contains (pipeWireName))
                return;

            apply ([] (Setup& s)
            {
                s.inputDeviceName = pipeWireName;
                s.useDefaultInputChannels = false;
                s.inputChannels.clear();
                s.inputChannels.setRange (0, 2, true); // 1 e 2 accesi; gli altri con i pulsanti
            });

            if (errorLabel.getText().isEmpty())
                errorLabel.setText (juce::String::fromUTF8 ("\"") + chosen.upToFirstOccurrenceOf (",", false, false)
                                        + "\" is already held by the system (PipeWire): the sound goes through there. "
                                          "You choose the interface in the Linux Sound settings, under Input.",
                                    juce::dontSendNotification);
        }

        void refresh()
        {
            auto& manager = context.deviceManager;
            auto* type = manager.getCurrentDeviceTypeObject();
            auto* device = manager.getCurrentAudioDevice();
            const auto setup = manager.getAudioDeviceSetup();

            outputBox.clear (juce::dontSendNotification);
            inputBox.clear (juce::dontSendNotification);

            if (type != nullptr)
            {
                outputBox.addItemList (type->getDeviceNames (false), 1);
                inputBox.addItem ("None", noneId);
                inputBox.addItemList (type->getDeviceNames (true), noneId + 1);
            }

            outputBox.setText (setup.outputDeviceName, juce::dontSendNotification);
            inputBox.setText (setup.inputDeviceName.isEmpty() ? juce::String ("None") : setup.inputDeviceName, juce::dontSendNotification);

            rateBox.clear (juce::dontSendNotification);
            bufferBox.clear (juce::dontSendNotification);
            rates.clear();
            bufferSizes.clear();

            if (device != nullptr)
            {
                const auto rate = device->getCurrentSampleRate();

                for (auto available : device->getAvailableSampleRates())
                {
                    rates.add (available);
                    rateBox.addItem (juce::String (juce::roundToInt (available)) + " Hz", rates.size());

                    if (juce::approximatelyEqual (available, rate))
                        rateBox.setSelectedId (rates.size(), juce::dontSendNotification);
                }

                // Le misure comode (potenze di 2); se la scheda non ne ha, tutte quelle che offre
                for (auto size : device->getAvailableBufferSizes())
                    if (juce::isPowerOfTwo (size) && size >= 32 && size <= 4096)
                        bufferSizes.add (size);

                if (bufferSizes.isEmpty())
                    bufferSizes = device->getAvailableBufferSizes();

                if (! bufferSizes.contains (device->getCurrentBufferSizeSamples()))
                {
                    bufferSizes.add (device->getCurrentBufferSizeSamples());
                    std::sort (bufferSizes.begin(), bufferSizes.end());
                }

                for (int i = 0; i < bufferSizes.size(); ++i)
                {
                    bufferBox.addItem (AppSettings::describeBuffer (bufferSizes[i], rate), i + 1);

                    if (bufferSizes[i] == device->getCurrentBufferSizeSamples())
                        bufferBox.setSelectedId (i + 1, juce::dontSendNotification);
                }
            }

            rebuildChannelButtons (device);
            noInputsLabel.setVisible (inputButtons.isEmpty());
            resized();
            timerCallback();
        }

        // Un pulsante per ogni ingresso della scheda (al massimo 8) e uno per ogni coppia di uscite (al massimo 4)
        void rebuildChannelButtons (juce::AudioIODevice* device)
        {
            inputButtons.clear();
            masterButtons.clear();

            if (device == nullptr)
                return;

            const auto activeInputs = device->getActiveInputChannels();
            const auto numInputs = std::min (8, device->getInputChannelNames().size());

            for (int i = 0; i < numInputs; ++i)
            {
                auto* button = inputButtons.add (new juce::TextButton (juce::String (i + 1)));
                button->setClickingTogglesState (true);
                button->setToggleState (activeInputs[i], juce::dontSendNotification);
                button->setTooltip ("Input " + juce::String (i + 1) + ": on, it can be used by audio tracks");
                button->onClick = [this, i, button]
                {
                    const auto on = button->getToggleState();
                    apply ([i, on] (Setup& s)
                    {
                        s.useDefaultInputChannels = false;
                        s.inputChannels.setBit (i, on);
                    });
                };
                setUpButton (*button, *this);
            }

            const auto activeOutputs = device->getActiveOutputChannels();
            const auto numPairs = std::min (4, device->getOutputChannelNames().size() / 2);

            for (int pair = 0; pair < numPairs; ++pair)
            {
                auto* button = masterButtons.add (new juce::TextButton (juce::String (pair * 2 + 1) + "-" + juce::String (pair * 2 + 2)));
                button->setToggleState (activeOutputs[pair * 2], juce::dontSendNotification);
                button->setTooltip ("The song comes out of outputs " + button->getButtonText() + " of the interface");
                button->onClick = [this, pair]
                {
                    apply ([pair] (Setup& s)
                    {
                        s.useDefaultOutputChannels = false;
                        s.outputChannels.clear();
                        s.outputChannels.setRange (pair * 2, 2, true);
                    });
                };
                setUpButton (*button, *this);
            }
        }

        Context context;
        juce::Label outputLabel, inputLabel, rateLabel, bufferLabel, inputsLabel, masterLabel, statusLabel, errorLabel, noInputsLabel;
        juce::ComboBox outputBox, inputBox, rateBox, bufferBox;
        juce::TextButton testButton { "Test sound" };
        juce::OwnedArray<juce::TextButton> inputButtons, masterButtons;
        juce::Array<double> rates;
        juce::Array<int> bufferSizes;
    };

    //==============================================================================
    // MIDI

    class MidiPage final : public juce::Component,
                           private juce::MidiInputCallback,
                           private juce::Timer
    {
    public:
        explicit MidiPage (const Context& contextToUse) : context (contextToUse)
        {
            hint.setText ("The enabled keyboard plays the armed track (the one with the red dot). "
                          "The small light blinks when notes arrive.", juce::dontSendNotification);
            hint.setColour (juce::Label::textColourId, SolColours::textDim);
            hint.setFont (juce::FontOptions (13.0f));
            hint.setMinimumHorizontalScale (1.0f); // va a capo invece di schiacciarsi
            hint.setJustificationType (juce::Justification::topLeft);
            addAndMakeVisible (hint);

            context.deviceManager.addMidiInputDeviceCallback ({}, this);
            rebuild();
            startTimerHz (15);
        }

        ~MidiPage() override
        {
            context.deviceManager.removeMidiInputDeviceCallback ({}, this);
        }

        void paint (juce::Graphics& g) override
        {
            const auto now = juce::Time::getMillisecondCounter();
            const juce::ScopedLock lock (activityLock);

            for (const auto& row : rows)
            {
                const auto dot = row.toggle->getBounds().withWidth (rowHeight).translated (-rowHeight, 0).toFloat().reduced (8.0f);
                const auto last = lastActivity.find (row.info.identifier);
                const auto lit = last != lastActivity.end() && now - last->second < 150;

                g.setColour (lit ? SolColours::accentLight : row.toggle->getToggleState() ? SolColours::accentDark : SolColours::outline);
                g.fillEllipse (dot);
            }

            if (rows.empty())
            {
                g.setColour (SolColours::textDim);
                g.setFont (juce::FontOptions (13.0f));
                g.drawText ("No MIDI keyboard connected", getLocalBounds().reduced (16, 14).removeFromTop (rowHeight),
                            juce::Justification::centredLeft);
            }
        }

        void resized() override
        {
            auto area = getLocalBounds().reduced (16, 14);

            if (rows.empty())
                area.removeFromTop (rowHeight + rowGap);

            for (auto& row : rows)
            {
                auto r = area.removeFromTop (rowHeight);
                area.removeFromTop (4);
                r.removeFromLeft (rowHeight); // la lucina
                row.toggle->setBounds (r);
            }

            area.removeFromTop (12);
            hint.setBounds (area.removeFromTop (48));
        }

    private:
        struct Row
        {
            juce::MidiDeviceInfo info;
            std::unique_ptr<juce::ToggleButton> toggle;
        };

        // Dal thread MIDI: solo l'ora dell'ultima nota per ogni tastiera
        void handleIncomingMidiMessage (juce::MidiInput* source, const juce::MidiMessage& message) override
        {
            if (source == nullptr || message.isActiveSense() || message.isMidiClock())
                return;

            const juce::ScopedLock lock (activityLock);
            lastActivity[source->getIdentifier()] = juce::Time::getMillisecondCounter();
        }

        void timerCallback() override
        {
            // Una volta al secondo: tastiere collegate o scollegate
            if (++ticks % 15 == 0 && juce::MidiInput::getAvailableDevices() != shownDevices)
                rebuild();

            repaint();
        }

        void rebuild()
        {
            rows.clear();
            shownDevices = juce::MidiInput::getAvailableDevices();

            for (const auto& info : shownDevices)
            {
                Row row { info, std::make_unique<juce::ToggleButton> (info.name) };
                row.toggle->setToggleState (context.deviceManager.isMidiInputDeviceEnabled (info.identifier), juce::dontSendNotification);
                row.toggle->onClick = [this, id = info.identifier, toggle = row.toggle.get()]
                {
                    context.deviceManager.setMidiInputDeviceEnabled (id, toggle->getToggleState());
                };
                setUpButton (*row.toggle, *this);
                rows.push_back (std::move (row));
            }

            resized();
            repaint();
        }

        Context context;
        std::vector<Row> rows;
        juce::Array<juce::MidiDeviceInfo> shownDevices;
        juce::Label hint;
        int ticks = 0;

        juce::CriticalSection activityLock;
        std::map<juce::String, juce::uint32> lastActivity;
    };

    //==============================================================================
    // AI: il servizio (Anthropic, formato OpenAI, formato Claude a un altro indirizzo), l'indirizzo, il modello, la chiave

    class AiPage final : public juce::Component
    {
    public:
        explicit AiPage (const Context& contextToUse) : context (contextToUse)
        {
            setUpLabel (serviceLabel, "Service", *this);
            setUpLabel (addressLabel, "Address", *this);
            setUpLabel (modelLabel, "Model", *this);
            setUpLabel (keyLabel, "Key", *this);
            setUpLabel (spendLabel, "Spending", *this);

            serviceBox.addItemList (SolChat::formatNames(), 1);
            serviceBox.setTooltip ("Who answers: Anthropic (Claude), a service that speaks the OpenAI format (ChatGPT, Grok, Mistral, "
                                   "DeepSeek, OpenRouter, Ollama on this computer) or one that speaks the Claude format at another address");
            serviceBox.onChange = [this]
            {
                // Il servizio nuovo con i suoi campi (ognuno ricorda indirizzo, modello e chiave)
                const auto next = SolChat::loadService (user(), (SolChat::Format) juce::jlimit (0, 2, serviceBox.getSelectedId() - 1));
                SolChat::saveService (user(), next);
                context.settings.saveIfNeeded();
                showService (next);
            };
            addAndMakeVisible (serviceBox);

            addressEditor.setTextToShowWhenEmpty ("https://...  (the address of the service)", SolColours::textDim);
            addressEditor.setTooltip ("The address of the service, ending in /v1 (the ready ones are in the menu on the right)");
            addressEditor.onTextChange = [this] { save(); };
            addAndMakeVisible (addressEditor);

            presetButton.setTooltip ("Ready addresses: OpenAI, xAI (Grok), Mistral, DeepSeek, OpenRouter, Ollama");
            presetButton.onClick = [this] { showPresets(); };
            setUpButton (presetButton, *this);

            modelBox.setEditableText (true);
            modelBox.setTooltip ("The model that answers. \"Refresh list\" asks the service which ones you can use; you can also type the name");
            modelBox.onChange = [this] { save(); };
            addAndMakeVisible (modelBox);

            refreshButton.setTooltip ("Asks the service for the list of its models (it costs nothing)");
            refreshButton.onClick = [this] { askModels (false); };
            setUpButton (refreshButton, *this);

            keyEditor.setPasswordCharacter ((juce::juce_wchar) 0x2022);
            keyEditor.onTextChange = [this] { save(); showStatus ({}, SolColours::textDim); };
            addAndMakeVisible (keyEditor);

            showButton.setTooltip ("Show or hide the key");
            showButton.setClickingTogglesState (true);
            showButton.onClick = [this]
            {
                keyEditor.setPasswordCharacter (showButton.getToggleState() ? 0 : (juce::juce_wchar) 0x2022);
                showButton.setButtonText (showButton.getToggleState() ? "Hide" : "Show");
            };
            setUpButton (showButton, *this);

            getKeyButton.onClick = [this]
            {
                if (const auto page = SolChat::keysPageFor (current()); page.isNotEmpty())
                    juce::URL (page).launchInDefaultBrowser();
                else
                    showStatus ("Look for \"API keys\" on the site of your service", SolColours::accentLight);
            };
            setUpButton (getKeyButton, *this);

            testButton.setTooltip ("Asks the service whether the key works (it costs nothing)");
            testButton.onClick = [this] { askModels (true); };
            setUpButton (testButton, *this);

            addAndMakeVisible (statusLabel);
            addAndMakeVisible (spendValue);

            note.setColour (juce::Label::textColourId, SolColours::textDim);
            note.setJustificationType (juce::Justification::topLeft);
            addAndMakeVisible (note);

            showService (SolChat::loadService (user()));
        }

        void resized() override
        {
            auto area = getLocalBounds().reduced (16, 14);
            auto row = [&area] { auto r = area.removeFromTop (rowHeight); area.removeFromTop (rowGap); return r; };

            auto service = row();
            serviceLabel.setBounds (service.removeFromLeft (labelWidth));
            serviceBox.setBounds (service);

            auto address = row();
            addressLabel.setBounds (address.removeFromLeft (labelWidth));
            presetButton.setBounds (address.removeFromRight (78));
            address.removeFromRight (6);
            addressEditor.setBounds (address);

            auto model = row();
            modelLabel.setBounds (model.removeFromLeft (labelWidth));
            refreshButton.setBounds (model.removeFromRight (110));
            model.removeFromRight (6);
            modelBox.setBounds (model);

            auto key = row();
            keyLabel.setBounds (key.removeFromLeft (labelWidth));
            showButton.setBounds (key.removeFromRight (78));
            key.removeFromRight (6);
            keyEditor.setBounds (key);

            auto buttons = row();
            buttons.removeFromLeft (labelWidth);
            getKeyButton.setBounds (buttons.removeFromLeft (110));
            buttons.removeFromLeft (6);
            testButton.setBounds (buttons.removeFromLeft (110));
            buttons.removeFromLeft (10);
            statusLabel.setBounds (buttons);

            auto spend = row();
            spendLabel.setBounds (spend.removeFromLeft (labelWidth));
            spendValue.setBounds (spend);

            note.setBounds (area.removeFromTop (64).withTrimmedLeft (labelWidth));
        }

    private:
        juce::PropertySet& user() { return *context.settings.getUserSettings(); }

        SolChat::Service current() const
        {
            SolChat::Service service;
            service.format = shownFormat;
            service.address = addressEditor.getText();
            service.model = modelBox.getText();
            service.key = keyEditor.getText();
            return service;
        }

        // I campi del servizio scelto; per Anthropic l'indirizzo è il suo (non si scrive)
        void showService (const SolChat::Service& service)
        {
            showing = true;
            shownFormat = service.format;
            const auto anthropic = service.format == SolChat::Format::anthropic;
            serviceBox.setSelectedId ((int) service.format + 1, juce::dontSendNotification);
            addressEditor.setText (anthropic ? juce::String ("https://api.anthropic.com/v1  (Anthropic)") : service.address, false);
            addressEditor.setEnabled (! anthropic);
            presetButton.setEnabled (service.format == SolChat::Format::openai);

            modelBox.clear (juce::dontSendNotification);
            modelBox.addItemList (savedModels (service.format), 1);
            modelBox.setText (service.modelId(), juce::dontSendNotification);

            keyEditor.setText (service.key, false);
            showStatus ({}, SolColours::textDim);
            showSpendAndNote (service);
            showing = false;
        }

        void showSpendAndNote (const SolChat::Service& service)
        {
            const auto anthropic = service.format == SolChat::Format::anthropic;
            keyEditor.setTextToShowWhenEmpty (anthropic ? juce::String ("sk-ant-...  (paste it here)")
                                                        : juce::String ("paste the key here  (Ollama doesn't need one)"), SolColours::textDim);
            getKeyButton.setTooltip ("Opens the page where you create the key, in the browser");

            spendValue.setText (service.knowsPrices()
                                    ? "this month " + money (AppSettings::solSpendThisMonth (user())) + juce::String::fromUTF8 ("  \xc2\xb7  ")
                                          + "in total " + money (AppSettings::solSpendTotal (user())) + "  (in dollars, as Anthropic counts them)"
                                    : juce::String ("counted only with Anthropic and Claude Opus 5.5: look on the site of your service"),
                                juce::dontSendNotification);

            note.setText ("The key stays only on this computer, in a file only your user can read. When the AI works, "
                          + service.providerName() + " receives the description of the song (notes, tracks, names), not the audio."
                          + (anthropic ? juce::String() : juce::String (" Proposals of notes need a model that can use tools.")),
                          juce::dontSendNotification);
        }

        void save()
        {
            if (showing)
                return;

            auto service = current();

            if (service.format == SolChat::Format::anthropic)
                service.address.clear();

            SolChat::saveService (user(), service);
            context.settings.saveIfNeeded();
            showSpendAndNote (service);
        }

        juce::StringArray savedModels (SolChat::Format format)
        {
            return juce::StringArray::fromTokens (user().getValue ("aiModels" + juce::String ((int) format)), "\n", {});
        }

        void showPresets()
        {
            juce::PopupMenu menu;

            for (const auto& preset : SolChat::openAiPresets())
                menu.addItem (preset.name + "  -  " + preset.address, [this, address = preset.address]
                {
                    addressEditor.setText (address, false);
                    modelBox.setText ({}, juce::dontSendNotification);
                    user().removeValue ("aiModels" + juce::String ((int) SolChat::Format::openai));
                    save();
                    askModels (false);
                });

            menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&presetButton));
        }

        void showStatus (const juce::String& text, juce::Colour colour)
        {
            statusLabel.setColour (juce::Label::textColourId, colour);
            statusLabel.setText (text, juce::dontSendNotification);
        }

        static juce::String describe (int status, const juce::String& provider)
        {
            switch (status)
            {
                case 200: return "It works";
                case 0:   return provider == "Ollama" ? "No answer: is Ollama running?" : "No answer: check the internet connection and the address";
                case 401: return "Invalid key: check that you copied all of it";
                case 403: return "This key doesn't have permission";
                case 404: return "This address doesn't answer like an AI service";
                case 429: return "Too many requests: try again in a minute";
                default:  break;
            }

            return status >= 500 ? provider + " has a problem (error " + juce::String (status) + "): try again shortly"
                                 : "Unexpected answer (error " + juce::String (status) + ")";
        }

        // Su un thread a parte (la finestra non si blocca): chiede l'elenco dei modelli, che non costa niente. È anche
        // la prova della chiave (test: scrive "It works")
        void askModels (bool test)
        {
            const auto service = current();

            if (service.key.trim().isEmpty() && service.providerName() != "Ollama")
            {
                showStatus ("Type the key first", SolColours::accentLight);
                return;
            }

            showStatus ("Asking...", SolColours::textDim);
            testButton.setEnabled (false);
            refreshButton.setEnabled (false);

            juce::Thread::launch ([service, test, safeThis = juce::Component::SafePointer<AiPage> (this)]
            {
                juce::String headerText;
                const auto headers = service.headers();

                for (const auto& name : headers.getAllKeys())
                    if (name != "Content-Type" && name != "anthropic-beta")
                        headerText << name << ": " << headers[name] << "\r\n";

                int status = 0;
                juce::String reply;
                const auto options = juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                                         .withExtraHeaders (headerText)
                                         .withConnectionTimeoutMs (10000)
                                         .withStatusCode (&status);

                if (auto stream = juce::URL (service.modelsUrl() + (service.format == SolChat::Format::anthropic ? "?limit=100" : ""))
                                      .createInputStream (options))
                    reply = stream->readEntireStreamAsString();

                const auto models = status == 200 ? SolChat::parseModelList (reply) : juce::StringArray();

                juce::MessageManager::callAsync ([safeThis, status, models, test, provider = service.providerName(), format = service.format]
                {
                    if (safeThis == nullptr)
                        return;

                    safeThis->testButton.setEnabled (true);
                    safeThis->refreshButton.setEnabled (true);

                    if (status == 200 && ! models.isEmpty())
                    {
                        safeThis->user().setValue ("aiModels" + juce::String ((int) format), models.joinIntoString ("\n"));
                        const auto chosen = safeThis->modelBox.getText();
                        safeThis->modelBox.clear (juce::dontSendNotification);
                        safeThis->modelBox.addItemList (models, 1);
                        safeThis->modelBox.setText (chosen.isNotEmpty() ? chosen : models[0], juce::dontSendNotification);
                        safeThis->save();
                    }

                    const auto text = describe (status, provider)
                                    + (status == 200 && ! test ? juce::String::fromUTF8 (" \xc2\xb7 ") + juce::String (models.size()) + " models" : juce::String());
                    safeThis->showStatus ((status == 200 ? juce::String::fromUTF8 ("\xe2\x9c\x93 ") : juce::String()) + text,
                                          status == 200 ? juce::Colour (0xff5dcaa5) : SolColours::accentLight);
                });
            });
        }

        Context context;
        bool showing = false; // mentre si riempiono i campi non si salva
        SolChat::Format shownFormat = SolChat::Format::anthropic;
        juce::Label serviceLabel, addressLabel, modelLabel, keyLabel, spendLabel, statusLabel, spendValue, note;
        juce::ComboBox serviceBox, modelBox;
        juce::TextEditor addressEditor, keyEditor;
        juce::TextButton presetButton { juce::String::fromUTF8 ("Ready \xe2\x96\xbe") }, refreshButton { "Refresh list" },
                         showButton { "Show" }, getKeyButton { "Get a key" }, testButton { "Test the key" };
    };

    //==============================================================================
    // Generale

    class GeneralPage final : public juce::Component
    {
    public:
        explicit GeneralPage (const Context& contextToUse)
            : context (contextToUse), general (AppSettings::readGeneral (*context.settings.getUserSettings()))
        {
            setUpLabel (folderLabel, "Songs folder", *this);
            setUpLabel (autosaveLabel, "Auto-save", *this);

            folderValue.setColour (juce::Label::textColourId, SolColours::text);
            addAndMakeVisible (folderValue);

            changeFolderButton.onClick = [this] { chooseFolder(); };
            setUpButton (changeFolderButton, *this);
            defaultFolderButton.setTooltip ("Back to Music/Sol DAW");
            defaultFolderButton.onClick = [this] { general.songsFolder = juce::File(); apply(); };
            setUpButton (defaultFolderButton, *this);

            for (auto minutes : AppSettings::autosaveChoices)
                autosaveBox.addItem (minutes == 1 ? juce::String ("every minute") : "every " + juce::String (minutes) + " minutes", minutes);

            autosaveBox.setTooltip ("A safety copy of the unsaved song: if Sol DAW closes because of an error, you get it back when it restarts");
            autosaveBox.setSelectedId (general.autosaveMinutes, juce::dontSendNotification);
            autosaveBox.onChange = [this] { general.autosaveMinutes = autosaveBox.getSelectedId(); apply(); };
            autosaveBox.setWantsKeyboardFocus (false);
            addAndMakeVisible (autosaveBox);

            openLastToggle.setToggleState (general.openLastProject, juce::dontSendNotification);
            openLastToggle.onClick = [this] { general.openLastProject = openLastToggle.getToggleState(); apply(); };
            setUpButton (openLastToggle, *this);

            // L'introduzione: si spegne tutta, o solo il suono (e la voce, dove c'è)
            setUpLabel (introLabel, "Intro", *this);
            introToggle.setToggleState (general.showIntro, juce::dontSendNotification);
            introToggle.onClick = [this] { general.showIntro = introToggle.getToggleState(); apply(); };
            setUpButton (introToggle, *this);
            introSoundToggle.setToggleState (general.introSound, juce::dontSendNotification);
            introSoundToggle.onClick = [this] { general.introSound = introSoundToggle.getToggleState(); apply(); };
            setUpButton (introSoundToggle, *this);
            introVoiceToggle.setToggleState (general.introVoice, juce::dontSendNotification);
            introVoiceToggle.onClick = [this] { general.introVoice = introVoiceToggle.getToggleState(); apply(); };
            setUpButton (introVoiceToggle, *this);
            introVoiceToggle.setVisible (IntroSound::hasVoice());

            showFolder();
        }

        void resized() override
        {
            auto area = getLocalBounds().reduced (16, 14);
            auto row = [&area] { auto r = area.removeFromTop (rowHeight); area.removeFromTop (rowGap); return r; };

            auto folder = row();
            folderLabel.setBounds (folder.removeFromLeft (labelWidth + 20));
            folderValue.setBounds (folder);

            auto buttons = row();
            buttons.removeFromLeft (labelWidth + 20);
            changeFolderButton.setBounds (buttons.removeFromLeft (100));
            buttons.removeFromLeft (6);
            defaultFolderButton.setBounds (buttons.removeFromLeft (110));

            area.removeFromTop (6);
            auto autosave = area.removeFromTop (34);
            autosaveLabel.setBounds (autosave.removeFromLeft (labelWidth + 20));
            autosaveBox.setBounds (autosave.removeFromLeft (180).withSizeKeepingCentre (180, rowHeight));
            area.removeFromTop (rowGap);

            auto openLast = row();
            openLast.removeFromLeft (labelWidth + 20);
            openLastToggle.setBounds (openLast);

            area.removeFromTop (6);
            auto intro = row();
            introLabel.setBounds (intro.removeFromLeft (labelWidth + 20));
            introToggle.setBounds (intro.removeFromLeft (190));
            introSoundToggle.setBounds (intro.removeFromLeft (90));
            introVoiceToggle.setBounds (intro.removeFromLeft (90));
        }

    private:
        void showFolder()
        {
            const auto folder = general.songsFolder != juce::File() ? general.songsFolder
                                                                   : juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("Sol DAW");
            folderValue.setText (folder.getFullPathName().replace (juce::File::getSpecialLocation (juce::File::userHomeDirectory).getFullPathName(), "~"),
                                 juce::dontSendNotification);
            folderValue.setTooltip (folder.getFullPathName());
            defaultFolderButton.setEnabled (general.songsFolder != juce::File());
        }

        void apply()
        {
            AppSettings::writeGeneral (*context.settings.getUserSettings(), general);
            showFolder();

            if (context.onGeneralChanged != nullptr)
                context.onGeneralChanged (general);
        }

        void chooseFolder()
        {
            chooser = FileDialogs::make ("Choose the songs folder",
                                         general.songsFolder != juce::File() ? general.songsFolder
                                                                            : juce::File::getSpecialLocation (juce::File::userMusicDirectory),
                                         {}, this);
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                                  [safeThis = juce::Component::SafePointer<GeneralPage> (this)] (const juce::FileChooser& c)
            {
                if (safeThis != nullptr && c.getResult().isDirectory())
                {
                    safeThis->general.songsFolder = c.getResult();
                    safeThis->apply();
                }
            });
        }

        Context context;
        AppSettings::General general;
        juce::Label folderLabel, folderValue, autosaveLabel;
        juce::TextButton changeFolderButton { "Change..." }, defaultFolderButton { "Default" };
        juce::ComboBox autosaveBox;
        juce::ToggleButton openLastToggle { "Reopen the last song at startup" };
        juce::Label introLabel;
        juce::ToggleButton introToggle { "Show the intro at startup" }, introSoundToggle { "Sound" }, introVoiceToggle { "Voice" };
        std::unique_ptr<juce::FileChooser> chooser;
    };

    //==============================================================================
    // Plugins: le cartelle dove cercare, la ricerca (ogni plugin in un processo a parte), la lista trovata

    class PluginsPage final : public juce::Component,
                              private juce::ChangeListener
    {
    public:
        PluginsPage()
        {
            setUpLabel (foldersLabel, "Folders to look in", *this);

            folderList.setModel (&folderModel);
            plugins.setModel (&pluginModel);

            for (auto* list : { &folderList, &plugins })
            {
                list->setRowHeight (20);
                list->setColour (juce::ListBox::backgroundColourId, SolColours::window);
                list->setColour (juce::ListBox::outlineColourId, SolColours::outline);
                list->setOutlineThickness (1);
                list->setWantsKeyboardFocus (false);
                addAndMakeVisible (*list);
            }

            addFolderButton.onClick = [this] { chooseFolder(); };
            removeFolderButton.onClick = [this] { removeFolder (folderList.getSelectedRow()); };
            usualFoldersButton.setTooltip ("Back to the folders where VST3 and LV2 plugins are usually installed");
            usualFoldersButton.onClick = [this] { library->useDefaultFolders(); };
            scanButton.setTooltip ("Look in the folders for new or changed plugins. Each plugin is tried on its own: "
                                   "one that crashes is skipped, Sol DAW stays open.");
            scanButton.onClick = [this]
            {
                if (library->isScanning())
                    library->stopScan();
                else
                    library->startScan();
            };

            for (auto* button : { &addFolderButton, &removeFolderButton, &usualFoldersButton, &scanButton })
                setUpButton (*button, *this);

            statusLabel.setFont (juce::FontOptions (13.0f));
            addAndMakeVisible (statusLabel);

            emptyLabel.setText ("No plugins yet: press Scan for plugins", juce::dontSendNotification);
            emptyLabel.setColour (juce::Label::textColourId, SolColours::textDim);
            emptyLabel.setJustificationType (juce::Justification::centred);
            emptyLabel.setInterceptsMouseClicks (false, false);
            addChildComponent (emptyLabel);

            hint.setText ("Right-click a plugin: Hide from menus, Scan again, Show in folder", juce::dontSendNotification);
            hint.setColour (juce::Label::textColourId, SolColours::textDim);
            hint.setFont (juce::FontOptions (12.0f));
            addAndMakeVisible (hint);

            library->addChangeListener (this);
            refresh();
        }

        ~PluginsPage() override
        {
            library->removeChangeListener (this);
        }

        void paint (juce::Graphics& g) override
        {
            // I titoli delle colonne, sopra la lista
            g.setColour (SolColours::textDim);
            g.setFont (juce::FontOptions (12.0f));
            const auto header = plugins.getBounds().withHeight (18).translated (0, -18);
            const char* titles[] { "Name", "Maker", "Format", "Kind", "State" };

            for (int i = 0; i < 5; ++i)
                g.drawText (titles[i], columnOf (i, header).withTrimmedLeft (6), juce::Justification::centredLeft);
        }

        void resized() override
        {
            auto area = getLocalBounds().reduced (16, 14);
            foldersLabel.setBounds (area.removeFromTop (20));
            folderList.setBounds (area.removeFromTop (4 * 20 + 2));
            area.removeFromTop (6);

            auto buttons = area.removeFromTop (rowHeight);
            addFolderButton.setBounds (buttons.removeFromLeft (100));
            buttons.removeFromLeft (6);
            removeFolderButton.setBounds (buttons.removeFromLeft (110));
            buttons.removeFromLeft (6);
            usualFoldersButton.setBounds (buttons.removeFromLeft (110));
            area.removeFromTop (rowGap + 4);

            auto scan = area.removeFromTop (rowHeight);
            scanButton.setBounds (scan.removeFromLeft (140));
            scan.removeFromLeft (10);
            statusLabel.setBounds (scan);
            area.removeFromTop (rowGap);

            hint.setBounds (area.removeFromBottom (18));
            area.removeFromBottom (2);
            area.removeFromTop (18); // i titoli delle colonne
            plugins.setBounds (area);
            emptyLabel.setBounds (area);
        }

    private:
        // Le colonne: nome, marca, formato, tipo, stato
        static juce::Rectangle<int> columnOf (int column, juce::Rectangle<int> row)
        {
            const float widths[] { 0.32f, 0.22f, 0.10f, 0.14f, 0.22f };
            const auto total = row.getWidth();

            for (int i = 0; i < column; ++i)
                row.removeFromLeft (juce::roundToInt (widths[i] * (float) total));

            return column == 4 ? row : row.withWidth (juce::roundToInt (widths[column] * (float) total));
        }

        static juce::String shortPath (const juce::String& path)
        {
            const auto home = juce::File::getSpecialLocation (juce::File::userHomeDirectory).getFullPathName();
            return path.startsWith (home) ? "~" + path.substring (home.length()) : path;
        }

        struct Row
        {
            juce::PluginDescription type;
            std::optional<PluginLibrary::Failure> failure; // c'è = scartato
        };

        //==============================================================================
        struct FolderModel final : public juce::ListBoxModel
        {
            explicit FolderModel (PluginsPage& pageToUse) : page (pageToUse) {}

            int getNumRows() override { return page.shownFolders.size(); }

            void paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool selected) override
            {
                if (selected)
                    g.fillAll (SolColours::raisedLight);

                g.setColour (SolColours::text);
                g.setFont (juce::FontOptions (13.0f));
                g.drawText (shortPath (page.shownFolders[row]), 8, 0, width - 16, height, juce::Justification::centredLeft, true);
            }

            void listBoxItemClicked (int row, const juce::MouseEvent& e) override
            {
                if (e.mods.isPopupMenu())
                    page.showFolderMenu (row);
            }

            void backgroundClicked (const juce::MouseEvent& e) override
            {
                if (e.mods.isPopupMenu())
                    page.showFolderMenu (-1);
            }

            void selectedRowsChanged (int lastRowSelected) override
            {
                page.removeFolderButton.setEnabled (lastRowSelected >= 0);
            }

            PluginsPage& page;
        };

        struct PluginModel final : public juce::ListBoxModel
        {
            explicit PluginModel (PluginsPage& pageToUse) : page (pageToUse) {}

            int getNumRows() override { return (int) page.rows.size(); }

            void paintListBoxItem (int index, juce::Graphics& g, int width, int height, bool selected) override
            {
                if (! juce::isPositiveAndBelow (index, (int) page.rows.size()))
                    return;

                const auto& row = page.rows[(size_t) index];
                const auto hidden = ! row.failure.has_value() && page.library->isHidden (row.type);

                if (selected)
                    g.fillAll (SolColours::raisedLight);

                const juce::Rectangle<int> area (0, 0, width, height);
                g.setFont (juce::FontOptions (13.0f));

                const juce::String cells[]
                {
                    row.failure ? PluginLibrary::nameOf (*row.failure) : row.type.name,
                    row.failure ? juce::String ("Unknown") : row.type.manufacturerName,
                    row.failure ? row.failure->format : row.type.pluginFormatName,
                    row.failure ? juce::String ("?") : row.type.isInstrument ? juce::String ("Instrument") : juce::String ("Effect"),
                    row.failure ? row.failure->reason : hidden ? juce::String ("Hidden") : juce::String ("Ready")
                };

                for (int i = 0; i < 5; ++i)
                {
                    g.setColour (i == 4 && row.failure ? SolColours::accentLight
                                 : hidden || i == 1 ? SolColours::textDim
                                                    : SolColours::text);
                    g.drawText (cells[i], columnOf (i, area).withTrimmedLeft (6).withTrimmedRight (4),
                                juce::Justification::centredLeft, true);
                }
            }

            void listBoxItemClicked (int row, const juce::MouseEvent& e) override
            {
                if (e.mods.isPopupMenu())
                    page.showPluginMenu (row);
            }

            void backgroundClicked (const juce::MouseEvent& e) override
            {
                if (e.mods.isPopupMenu())
                    page.showPluginMenu (-1);
            }

            juce::String getTooltipForRow (int index) override
            {
                if (! juce::isPositiveAndBelow (index, (int) page.rows.size()))
                    return {};

                const auto& row = page.rows[(size_t) index];
                return row.failure ? row.failure->identifier : row.type.fileOrIdentifier;
            }

            PluginsPage& page;
        };

        //==============================================================================
        void changeListenerCallback (juce::ChangeBroadcaster*) override { refresh(); }

        void refresh()
        {
            shownFolders = library->folders();
            folderList.updateContent();
            folderList.repaint();
            usualFoldersButton.setEnabled (! library->usesDefaultFolders());
            removeFolderButton.setEnabled (folderList.getSelectedRow() >= 0);

            rows.clear();

            for (const auto& type : library->known().getTypes())
                rows.push_back ({ type, std::nullopt });

            std::sort (rows.begin(), rows.end(), [] (const Row& a, const Row& b)
                       { return a.type.name.compareNatural (b.type.name, false) < 0; });

            for (const auto& failure : library->failures())
                rows.push_back ({ {}, failure });

            plugins.updateContent();
            plugins.repaint();
            emptyLabel.setVisible (rows.empty() && ! library->isScanning());

            const auto progress = library->scanProgress();
            scanButton.setButtonText (library->isScanning() ? "Stop scan" : "Scan for plugins");
            statusLabel.setText (progress.isNotEmpty() ? progress : library->describe(), juce::dontSendNotification);
            statusLabel.setColour (juce::Label::textColourId, progress.isNotEmpty() ? SolColours::violet : SolColours::textDim);
        }

        void chooseFolder()
        {
            chooser = FileDialogs::make ("Choose a folder with plugins",
                                         juce::File::getSpecialLocation (juce::File::userHomeDirectory), {}, this);
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                                  [safeThis = juce::Component::SafePointer<PluginsPage> (this)] (const juce::FileChooser& c)
            {
                if (safeThis == nullptr || ! c.getResult().isDirectory())
                    return;

                auto folders = safeThis->library->folders(); // le solite più quella nuova
                folders.addIfNotAlreadyThere (c.getResult().getFullPathName());
                safeThis->library->setFolders (folders);
            });
        }

        void removeFolder (int row)
        {
            if (! juce::isPositiveAndBelow (row, shownFolders.size()))
                return;

            auto folders = shownFolders;
            folders.remove (row);
            library->setFolders (folders);
            folderList.deselectAllRows();
        }

        void showFolderMenu (int row)
        {
            if (row >= 0)
                folderList.selectRow (row);

            juce::PopupMenu menu;
            menu.addItem ("Add folder...", [this] { chooseFolder(); });
            menu.addItem ("Remove this folder", row >= 0, false, [this, row] { removeFolder (row); });
            menu.addItem ("Show in the file manager", row >= 0, false, [this, row]
            {
                if (juce::isPositiveAndBelow (row, shownFolders.size()))
                    juce::File (shownFolders[row]).startAsProcess();
            });
            menu.addSeparator();
            menu.addItem ("Back to the usual folders", ! library->usesDefaultFolders(), false, [this] { library->useDefaultFolders(); });
            menu.showMenuAsync (juce::PopupMenu::Options());
        }

        void showPluginMenu (int index)
        {
            juce::PopupMenu menu;

            if (juce::isPositiveAndBelow (index, (int) rows.size()))
            {
                plugins.selectRow (index);
                const auto row = rows[(size_t) index];
                const auto format = row.failure ? row.failure->format : row.type.pluginFormatName;
                const auto id = row.failure ? row.failure->identifier : row.type.fileOrIdentifier;

                if (! row.failure)
                {
                    const auto hidden = library->isHidden (row.type);
                    menu.addItem (hidden ? "Show in menus" : "Hide from menus", [this, row, hidden] { library->setHidden (row.type, ! hidden); });
                }

                menu.addItem ("Scan again", ! library->isScanning(), false, [this, format, id] { library->rescanOne (format, id); });

                const juce::File file (juce::File::isAbsolutePath (id) ? id : juce::String());
                menu.addItem ("Show in folder", file.exists(), false, [file] { file.revealToUser(); });
                menu.addSeparator();
            }

            menu.addItem ("Scan for plugins", ! library->isScanning(), false, [this] { library->startScan(); });
            menu.addItem ("Scan everything again (also the skipped ones)", ! library->isScanning(), false,
                          [this] { library->startScan (true); });
            menu.showMenuAsync (juce::PopupMenu::Options());
        }

        juce::SharedResourcePointer<PluginLibrary> library;
        FolderModel folderModel { *this };
        PluginModel pluginModel { *this };
        juce::StringArray shownFolders;
        std::vector<Row> rows;

        juce::Label foldersLabel, statusLabel, emptyLabel, hint;
        juce::ListBox folderList, plugins;
        juce::TextButton addFolderButton { "Add folder..." }, removeFolderButton { "Remove folder" },
                         usualFoldersButton { "Usual folders" }, scanButton { "Scan for plugins" };
        std::unique_ptr<juce::FileChooser> chooser;
    };

    //==============================================================================
    // La finestra: le pagine a sinistra, la pagina scelta a destra

    class SettingsContent final : public juce::Component
    {
    public:
        SettingsContent (const Context& contextToUse, Page firstPage) : context (contextToUse)
        {
            const std::array<const char*, 5> names { "Audio", "MIDI", "AI", "General", "Plugins" };

            for (size_t i = 0; i < pageButtons.size(); ++i)
            {
                pageButtons[i].setButtonText (names[i]);
                pageButtons[i].setRadioGroupId (1);
                pageButtons[i].onClick = [this, i] { showPage ((Page) i); };
                setUpButton (pageButtons[i], *this);
            }

            setSize (680, 440);
            showPage (firstPage);
        }

        void showPage (Page page)
        {
            current = page;
            pageButtons[(size_t) page].setToggleState (true, juce::dontSendNotification);

            switch (page)
            {
                case Page::audio:   content = std::make_unique<AudioPage> (context);   break;
                case Page::midi:    content = std::make_unique<MidiPage> (context);    break;
                case Page::sol:     content = std::make_unique<AiPage> (context);      break;
                case Page::general: content = std::make_unique<GeneralPage> (context); break;
                case Page::plugins: content = std::make_unique<PluginsPage>();         break;
            }

            addAndMakeVisible (*content);
            resized();

            context.settings.getUserSettings()->setValue (lastPageKey, (int) page);
            context.settings.saveIfNeeded();
        }

        void paint (juce::Graphics& g) override
        {
            g.fillAll (SolColours::panel);
            g.setColour (SolColours::window);
            g.fillRect (getLocalBounds().removeFromLeft (pagesWidth));
            g.setColour (SolColours::outline);
            g.fillRect (pagesWidth, 0, 1, getHeight());
        }

        void resized() override
        {
            auto area = getLocalBounds();
            auto pages = area.removeFromLeft (pagesWidth).reduced (8, 10);

            for (auto& button : pageButtons)
            {
                button.setBounds (pages.removeFromTop (30));
                pages.removeFromTop (4);
            }

            if (content != nullptr)
                content->setBounds (area.withTrimmedLeft (1));
        }

        bool keyPressed (const juce::KeyPress& key) override
        {
            if (key != juce::KeyPress (juce::KeyPress::F1Key))
                return false;

            ManualWindow::show (*this, Manual::chapterFor (Manual::Place::settings));
            return true;
        }

    private:
        static constexpr int pagesWidth = 120;

        Context context;
        Page current = Page::audio;
        std::array<juce::TextButton, 5> pageButtons;
        std::unique_ptr<juce::Component> content;
    };

    juce::Component::SafePointer<juce::DialogWindow> window;
}

void show (const Context& context, juce::Component& parent, std::optional<Page> page)
{
    const auto saved = context.settings.getUserSettings()->getIntValue (lastPageKey, 0);
    const auto wanted = page.value_or ((Page) juce::jlimit (0, 4, saved));

    if (window != nullptr)
    {
        if (auto* content = dynamic_cast<SettingsContent*> (window->getContentComponent()); content != nullptr && page.has_value())
            content->showPage (wanted);

        window->toFront (true);
        return;
    }

    juce::DialogWindow::LaunchOptions options;
    options.content.setOwned (new SettingsContent (context, wanted));
    options.dialogTitle = "Settings";
    options.dialogBackgroundColour = SolColours::panel;
    options.componentToCentreAround = &parent;
    options.escapeKeyTriggersCloseButton = true;
    options.useNativeTitleBar = true;
    options.resizable = false;
    window = options.launchAsync();
}

void close()
{
    if (window != nullptr)
        delete window.getComponent();
}
}
