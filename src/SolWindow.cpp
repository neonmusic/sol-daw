#include "SolWindow.h"
#include "AppSettings.h"
#include "SolClient.h"
#include "Manual.h"
#include "ManualWindow.h"
#include "SolColours.h"

namespace
{
    constexpr auto windowStateKey = "solWindow";
    const juce::Colour pink { 0xffff9a9e };

    // "Cosa vede Sol": il testo esatto, da leggere (e copiare, se serve)
    class WhatSolSees final : public juce::Component
    {
    public:
        explicit WhatSolSees (const juce::String& description)
        {
            note.setText ("This is everything Sol DAW tells Anthropic about your song when you talk to Sol. "
                          "No audio: only these words and numbers.",
                          juce::dontSendNotification);
            note.setColour (juce::Label::textColourId, SolColours::textDim);
            note.setFont (juce::FontOptions (13.0f));
            addAndMakeVisible (note);

            text.setMultiLine (true);
            text.setReadOnly (true);
            text.setScrollbarsShown (true);
            text.setCaretVisible (false);
            text.setFont (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 13.0f, juce::Font::plain));
            text.setText (description, false);
            addAndMakeVisible (text);

            setSize (720, 600);
        }

        void paint (juce::Graphics& g) override { g.fillAll (SolColours::panel); }

        void resized() override
        {
            auto area = getLocalBounds().reduced (10);
            note.setBounds (area.removeFromTop (36));
            area.removeFromTop (4);
            text.setBounds (area);
        }

    private:
        juce::Label note;
        juce::TextEditor text;
    };

    // La chat: le domande di Franco a destra, le risposte di Sol a sinistra con la barretta rossa.
    // Tasto destro su un messaggio: copia il testo.
    class ChatView final : public juce::Component
    {
    public:
        struct Line
        {
            bool fromFranco = false;
            juce::String text;
            bool isNote = false; // un avviso (errore, "Sol ci pensa..."): in grigio o in rosso, senza bolla piena
            bool isError = false;
        };

        juce::String aiName { "AI" }; // il nome sopra le risposte: il modello che risponde

        void setLines (std::vector<Line> newLines)
        {
            lines = std::move (newLines);
            layOut();
        }

        void setWidthAndLayOut (int width)
        {
            if (width != getWidth())
            {
                setSize (width, getHeight());
                layOut();
            }
        }

        void paint (juce::Graphics& g) override
        {
            for (const auto& item : placed)
            {
                const auto& line = item.line;

                if (line.fromFranco)
                {
                    g.setColour (SolColours::raisedLight);
                    g.fillRoundedRectangle (item.box, 8.0f);
                }
                else if (! line.isNote)
                {
                    g.setColour (SolColours::raised);
                    g.fillRect (item.box);
                    g.setColour (SolColours::accent);
                    g.fillRect (item.box.withWidth (3.0f));
                }

                auto inside = item.box.reduced (padding, 6.0f);

                if (! line.fromFranco && ! line.isNote)
                {
                    g.setColour (pink);
                    g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
                    g.drawText (aiName, inside.removeFromTop (nameHeight), juce::Justification::centredLeft);
                }

                item.layout.draw (g, inside);
            }
        }

        void mouseDown (const juce::MouseEvent& event) override
        {
            if (! event.mods.isPopupMenu())
                return;

            for (const auto& item : placed)
            {
                if (item.box.contains (event.position))
                {
                    juce::PopupMenu menu;
                    menu.addItem ("Copy the text", [text = item.line.text] { juce::SystemClipboard::copyTextToClipboard (text); });
                    menu.showMenuAsync (juce::PopupMenu::Options());
                    return;
                }
            }
        }

    private:
        static constexpr float padding = 11.0f, nameHeight = 18.0f, gap = 10.0f;

        struct Placed
        {
            Line line;
            juce::Rectangle<float> box;
            juce::TextLayout layout;
        };

        void layOut()
        {
            placed.clear();
            const auto width = (float) getWidth();
            auto y = 10.0f;

            for (const auto& line : lines)
            {
                const auto maxBox = std::max (120.0f, width * (line.fromFranco ? 0.78f : 0.88f));
                juce::AttributedString text;
                text.setWordWrap (juce::AttributedString::byWord);
                text.append (line.text, juce::FontOptions (13.5f, line.isNote ? juce::Font::italic : juce::Font::plain),
                             line.isError ? SolColours::accentLight : line.isNote ? SolColours::textDim : SolColours::text);

                Placed item;
                item.line = line;
                item.layout.createLayout (text, maxBox - padding * 2.0f);

                auto textWidth = 0.0f;

                for (int i = 0; i < item.layout.getNumLines(); ++i)
                    textWidth = std::max (textWidth, item.layout.getLine (i).getLineBoundsX().getEnd());

                const auto showsName = ! line.fromFranco && ! line.isNote;
                const auto boxWidth = std::min (maxBox, std::max (textWidth, showsName ? 30.0f : 0.0f) + padding * 2.0f + 2.0f);
                const auto boxHeight = item.layout.getHeight() + (showsName ? nameHeight : 0.0f) + 12.0f;
                item.box = { line.fromFranco ? width - 10.0f - boxWidth : 10.0f, y, boxWidth, boxHeight };
                y += boxHeight + gap;
                placed.push_back (std::move (item));
            }

            setSize (getWidth(), (int) std::ceil (y));
            repaint();
        }

        std::vector<Line> lines;
        std::vector<Placed> placed;
    };

    // La proposta di Sol: titolo, dove va, le note in piccolo, e sotto, centrati, Ascolta · Accetta · Rifai · Rifiuta
    class ProposalBox final : public juce::Component
    {
    public:
        std::function<void()> onListen, onAccept, onRedo, onReject;

        ProposalBox()
        {
            listenButton.setTooltip ("Plays the proposal together with your song (it doesn't go into the song)");
            acceptButton.setTooltip ("Puts the proposal into the song, on a new track");
            redoButton.setTooltip ("The AI makes another version");
            rejectButton.setTooltip ("Throws the proposal away");
            acceptButton.setColour (juce::TextButton::buttonColourId, SolColours::accent);
            acceptButton.setColour (juce::TextButton::textColourOffId, juce::Colours::white);

            listenButton.onClick = [this] { if (onListen != nullptr) onListen(); };
            acceptButton.onClick = [this] { if (onAccept != nullptr) onAccept(); };
            redoButton.onClick   = [this] { if (onRedo != nullptr) onRedo(); };
            rejectButton.onClick = [this] { if (onReject != nullptr) onReject(); };

            for (auto* button : { &listenButton, &acceptButton, &redoButton, &rejectButton })
            {
                button->setWantsKeyboardFocus (false);
                addAndMakeVisible (*button);
            }
        }

        void setProposal (const SolBridge::Proposal& newProposal)
        {
            proposal = newProposal;
            repaint();
        }

        void setListening (bool isListening)
        {
            listenButton.setButtonText (isListening ? juce::String::fromUTF8 ("\xe2\x96\xa0 Stop") : juce::String::fromUTF8 ("\xe2\x96\xb6 Listen"));
        }

        void paint (juce::Graphics& g) override
        {
            const auto box = getLocalBounds().toFloat().reduced (10.0f, 4.0f);
            g.setColour (juce::Colour (0xff121418));
            g.fillRoundedRectangle (box, 6.0f);
            g.setColour (SolColours::accent);
            g.drawRoundedRectangle (box.reduced (0.5f), 6.0f, 1.0f);

            auto inside = box.reduced (12.0f, 8.0f);
            auto top = inside.removeFromTop (14.0f);
            g.setColour (pink);
            g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
            g.drawText ("SOL'S PROPOSAL", top, juce::Justification::centredLeft);
            g.setColour (SolColours::textDim);
            g.setFont (juce::FontOptions (11.0f));
            g.drawText (juce::String::fromUTF8 ("goes on a new track: \"AI \xe2\x80\x93 ") + proposal.title + "\"", top, juce::Justification::centredRight, true);

            g.setColour (juce::Colours::white);
            g.setFont (juce::FontOptions (14.0f, juce::Font::bold));
            g.drawText (proposal.title + juce::String::fromUTF8 ("  \xc2\xb7  ") + juce::String (proposal.bars)
                            + (proposal.bars == 1 ? " bar" : " bars") + " from bar " + juce::String (proposal.startBar)
                            + juce::String::fromUTF8 ("  \xc2\xb7  ") + SolBridge::instrumentName (proposal.instrument),
                        inside.removeFromTop (22.0f), juce::Justification::centredLeft, true);

            inside.removeFromTop (4.0f);
            paintNotes (g, inside.removeFromTop (rollHeight));
        }

        void resized() override
        {
            constexpr int buttonWidth = 92, gap = 8;
            const auto total = buttonWidth * 4 + gap * 3;
            auto row = juce::Rectangle<int> ((getWidth() - total) / 2, getHeight() - 38, total, 26);

            for (auto* button : { &listenButton, &acceptButton, &redoButton, &rejectButton })
            {
                button->setBounds (row.removeFromLeft (buttonWidth));
                row.removeFromLeft (gap);
            }
        }

        static constexpr int preferredHeight = 168;

    private:
        static constexpr float rollHeight = 62.0f;

        // Le note come nel piano roll, in piccolo: le battute con una linea, più forte = rosso più acceso
        void paintNotes (juce::Graphics& g, juce::Rectangle<float> area)
        {
            g.setColour (SolColours::raised);
            g.fillRect (area);

            if (proposal.notes.empty())
                return;

            auto lowest = 127, highest = 0;

            for (const auto& note : proposal.notes)
            {
                lowest = std::min (lowest, note.pitch);
                highest = std::max (highest, note.pitch);
            }

            const auto rows = (float) std::max (8, highest - lowest + 3);
            const auto length = proposal.lengthBeats();
            const auto rowHeight = area.getHeight() / rows;

            g.setColour (SolColours::outline);

            for (int bar = 1; bar < proposal.bars; ++bar)
                g.fillRect (area.getX() + (float) (bar * Transport::beatsPerBar / length) * area.getWidth(), area.getY(), 1.0f, area.getHeight());

            for (const auto& note : proposal.notes)
            {
                const auto x = area.getX() + (float) (note.start / length) * area.getWidth();
                const auto width = std::max (2.0f, (float) (note.length / length) * area.getWidth() - 1.0f);
                const auto y = area.getBottom() - ((float) (note.pitch - lowest) + 2.0f) * rowHeight;
                g.setColour (SolColours::forVelocity (note.velocity));
                g.fillRect (x, y, width, std::max (2.0f, rowHeight - 1.0f));
            }
        }

        SolBridge::Proposal proposal;
        juce::TextButton listenButton { juce::String::fromUTF8 ("\xe2\x96\xb6 Listen") }, acceptButton { "Accept" },
                         redoButton { "Redo" }, rejectButton { "Reject" };
    };

    class SolPanel final : public juce::Component,
                           private juce::Timer
    {
    public:
        SolPanel (AudioEngine& engineToUse, juce::ApplicationProperties& appSettings, std::function<SolBridge::Context()> contextGetter,
                  std::function<juce::String (const SolBridge::Proposal&)> acceptProposal)
            : engine (engineToUse), settings (appSettings), getContext (std::move (contextGetter)), accept (std::move (acceptProposal))
        {
            proposalBox.onListen = [this] { toggleListening(); };
            proposalBox.onAccept = [this] { decide (Decision::accept); };
            proposalBox.onRedo   = [this] { decide (Decision::redo); };
            proposalBox.onReject = [this] { decide (Decision::reject); };
            addChildComponent (proposalBox);

            artistLabel.setText ("Artist", juce::dontSendNotification);
            artistLabel.setColour (juce::Label::textColourId, SolColours::textDim);
            addAndMakeVisible (artistLabel);

            artist.setTextToShowWhenEmpty ("for example Aphex Twin", SolColours::textDim);
            artist.setTooltip ("The artist whose style you're after: the AI keeps it in mind (it's saved in the song)");
            artist.setJustification (juce::Justification::centredLeft);
            artist.setIndents (6, 0);
            artist.onTextChange = [this] { engine.solArtist = artist.getText().substring (0, 100); };
            artist.onReturnKey = [this] { input.grabKeyboardFocus(); };
            addAndMakeVisible (artist);

            seesButton.setTooltip ("The exact text Sol DAW sends to the AI service when you talk to the AI");
            seesButton.onClick = [this] { showWhatSolSees(); };
            addAndMakeVisible (seesButton);

            chatViewport.setViewedComponent (&chat, false);
            chatViewport.setScrollBarsShown (true, false);
            chatViewport.setScrollBarThickness (10);
            addAndMakeVisible (chatViewport);

            input.setMultiLine (true, true);
            input.setReturnKeyStartsNewLine (false);
            input.setTextToShowWhenEmpty ("Write to the AI...  (Enter to send)", SolColours::textDim);
            input.setIndents (8, 6);
            input.onReturnKey = [this] { send(); };
            addAndMakeVisible (input);

            askButton.onClick = [this] { if (waiting) client.stop(); else send(); };
            addAndMakeVisible (askButton);

            spendLabel.setColour (juce::Label::textColourId, SolColours::textDim);
            spendLabel.setFont (juce::FontOptions (12.0f));
            spendLabel.setTooltip ("What the AI has cost for this song, with Anthropic (the month's total is in Settings, AI page)");
            addAndMakeVisible (spendLabel);

            resetButton.setTooltip ("The AI forgets this conversation and you start over (the song stays as it is)");
            resetButton.onClick = [this] { askToReset(); };
            addAndMakeVisible (resetButton);

            loadFromSong();
            setSize (520, 640);
            startTimerHz (8);
        }

        void paint (juce::Graphics& g) override
        {
            g.fillAll (SolColours::panel);
            g.setColour (SolColours::outline);
            g.fillRect (0, headerHeight, getWidth(), 1);
            g.fillRect (0, chatViewport.getBottom(), getWidth(), 1);
        }

        void resized() override
        {
            auto area = getLocalBounds();
            auto header = area.removeFromTop (headerHeight).reduced (10, 7);
            artistLabel.setBounds (header.removeFromLeft (52));
            seesButton.setBounds (header.removeFromRight (120));
            header.removeFromRight (10);
            artist.setBounds (header);

            auto status = area.removeFromBottom (26).reduced (10, 2);
            resetButton.setBounds (status.removeFromRight (100));
            spendLabel.setBounds (status);

            auto inputRow = area.removeFromBottom (64).reduced (10, 8);
            askButton.setBounds (inputRow.removeFromRight (80).withSizeKeepingCentre (80, 30));
            inputRow.removeFromRight (6);
            input.setBounds (inputRow);

            if (proposal.has_value())
                proposalBox.setBounds (area.removeFromBottom (ProposalBox::preferredHeight));

            chatViewport.setBounds (area);
            chat.setWidthAndLayOut (chatViewport.getWidth() - chatViewport.getScrollBarThickness());
            scrollToEnd();
        }

    private:
        static constexpr int headerHeight = 40;

        // Carattere e manuale si preparano una volta: identici a ogni domanda, Anthropic li ricorda
        static const juce::String& character() { static const auto text = SolBridge::character(); return text; }
        static const juce::String& manual()    { static const auto text = SolBridge::manualText(); return text; }
        static const juce::String& shortManual() { static const auto text = SolBridge::shortManualText(); return text; }

        void timerCallback() override
        {
            // Un altro brano aperto: la sua conversazione e il suo artista
            if (engine.songNumber != seenSongNumber)
                loadFromSong();

            if (! artist.hasKeyboardFocus (true) && artist.getText() != engine.solArtist)
                artist.setText (engine.solArtist, false);

            // Il brano si è fermato (Spazio): l'ascolto finisce
            if (listening && ! engine.transport.isPlaying())
                stopListening();

            // I puntini di "Sol ci pensa..."
            if (waiting && streamingText.isEmpty() && ++dots % 3 == 0)
                refresh();
        }

        void loadFromSong()
        {
            client.stop();
            waiting = false;
            seenSongNumber = engine.songNumber;
            stopListening();
            conversation.restore (engine.solConversation);
            artist.setText (engine.solArtist, false);
            showServiceName (SolChat::loadService (*settings.getUserSettings()));
            note = {};
            showOpenProposal (false);
            refresh();
        }

        void saveToSong()
        {
            engine.solConversation = conversation.toJson();
        }

        void send()
        {
            const auto question = input.getText().trim();

            if (question.isEmpty() || waiting)
                return;

            const auto service = readyService();

            if (! service.has_value())
            {
                refresh();
                return;
            }

            note = {};

            // Una proposta lasciata lì: Sol deve sapere che Francesco è passato ad altro
            if (proposal.has_value())
            {
                stopListening();
                conversation.addToolResult (proposalId, "Left: Francesco didn't decide and wrote you something else.");
                proposal.reset();
            }

            conversation.addQuestion (question, SolBridge::describe (engine, getContext()));
            input.clear();
            retries = 0;
            startRequest (*service, question);
        }

        // Il modello che risponde: sopra le risposte e nel titolo della finestra ("AI · Claude Opus 5.5")
        void showServiceName (const SolChat::Service& service)
        {
            chat.aiName = service.modelName().isNotEmpty() ? service.modelName() : juce::String ("AI");

            if (auto* window = findParentComponentOfClass<juce::DocumentWindow>())
                window->setName ("AI" + juce::String::fromUTF8 (" \xc2\xb7 ") + chat.aiName);
        }

        // Il servizio scelto in Impostazioni → AI; vuoto (con l'avviso sotto la chat) se manca la chiave o il modello.
        // Ollama, sul computer, non vuole la chiave
        std::optional<SolChat::Service> readyService()
        {
            const auto service = SolChat::loadService (*settings.getUserSettings());

            if (service.key.isEmpty() && service.providerName() != "Ollama")
            {
                note = { false, "The key for " + service.providerName() + " is missing: put it in Settings, AI page (Ctrl+,).", true, true };
                return std::nullopt;
            }

            if (service.modelId().isEmpty())
            {
                note = { false, "Choose a model for " + service.providerName() + " in Settings, AI page (Ctrl+,).", true, true };
                return std::nullopt;
            }

            return service;
        }

        // Manda la conversazione com'è (dopo una domanda, o subito per Rifai e per una proposta da correggere)
        void startRequest (const SolChat::Service& service, const juce::String& question)
        {
            saveToSong();
            waiting = true;
            streamingText.clear();
            askedService = service;
            showServiceName (service);
            refresh();

            // A Ollama (piccola, sul computer) la versione corta del manuale: solo i capitoli
            client.ask (service, SolChat::requestBody (service, conversation, character(), service.isLocal() ? shortManual() : manual(),
                                                       SolBridge::proposalTool()),
                        [this] (const juce::String& text) { streamingText = text; refresh(); },
                        [this, question] (const SolClient::Result& result) { finished (result, question); });
        }

        // Le proposte dell'ultima risposta: la prima si mostra, le altre si lasciano (una alla volta)
        void showOpenProposal (bool mayRetry)
        {
            proposal.reset();
            const auto open = conversation.openToolUses();

            for (int i = 1; i < open.size(); ++i)
                conversation.addToolResult (open[i], "Left: one proposal at a time, this one wasn't shown.");

            const auto tool = conversation.openProposal();

            if (! tool.has_value())
                return;

            juce::String error;

            if (auto parsed = SolBridge::parseProposal (tool->input, error))
            {
                proposal = parsed;
                proposalId = tool->id;
                proposalBox.setProposal (*parsed);
                return;
            }

            // Non va: Sol la corregge da sola, una volta
            conversation.addToolResult (tool->id, "Invalid: " + error + ". Fix it and propose it again.", true);

            if (mayRetry && retries++ < 1)
            {
                if (const auto service = readyService())
                {
                    juce::MessageManager::callAsync ([safeThis = juce::Component::SafePointer<SolPanel> (this), ready = *service]
                    {
                        if (safeThis != nullptr && ! safeThis->waiting)
                            safeThis->startRequest (ready, {});
                    });
                    return;
                }
            }

            note = { false, "The AI's proposal wasn't right (" + error + "): ask it to redo it.", true, true };
        }

        enum class Decision { accept, redo, reject };

        void decide (Decision decision)
        {
            if (! proposal.has_value() || waiting)
                return;

            stopListening();
            const auto shown = *proposal;
            proposal.reset();

            if (decision == Decision::accept)
            {
                const auto trackName = accept != nullptr ? accept (shown) : juce::String();
                conversation.addToolResult (proposalId, "Accepted: Francesco put it into the song, on the new track \"" + trackName + "\".");
            }
            else if (decision == Decision::reject)
            {
                conversation.addToolResult (proposalId, "Rejected: Francesco doesn't want it.");
            }
            else
            {
                conversation.addToolResult (proposalId, "Redo: Francesco wants another version, different from this one.");
                if (const auto service = readyService())
                {
                    retries = 0;
                    startRequest (*service, {});
                    resized();
                    return;
                }
            }

            saveToSong();
            refresh();
            resized();
        }

        void toggleListening()
        {
            if (listening)
            {
                stopListening();
                return;
            }

            if (! proposal.has_value())
                return;

            const auto sound = SolBridge::soundFor (engine, proposal->instrument);
            engine.setSolPreview (proposal->instrument, sound.get(), SolBridge::clipOf (*proposal));
            engine.transport.play (proposal->startBeat());
            listening = true;
            proposalBox.setListening (true);
        }

        void stopListening()
        {
            if (listening)
                engine.transport.stop();

            listening = false;
            engine.clearSolPreview();
            proposalBox.setListening (false);
        }

        void finished (const SolClient::Result& result, const juce::String& question)
        {
            waiting = false;

            // La spesa in dollari si sa solo con Anthropic e Opus 5.5 (gli altri servizi hanno i loro prezzi)
            if (const auto dollars = askedService.knowsPrices() ? result.usage.dollars() : 0.0; dollars > 0.0)
            {
                engine.solSpentDollars += dollars;

                if (auto* user = settings.getUserSettings())
                    AppSettings::addSolSpend (*user, dollars);

                settings.saveIfNeeded();
            }

            if (result.ok && result.stopReason != "refusal")
            {
                conversation.addAnswer (result.message);

                if (result.stopReason == "max_tokens")
                    note = { false, "The answer was too long and got cut off.", true, false };

                showOpenProposal (true);
            }
            else
            {
                // La domanda torna nella casella, per rifarla (le decisioni sulle proposte restano)
                conversation.dropUnansweredQuestion();

                if (question.isNotEmpty())
                    input.setText (question, false);

                note = { false, result.ok ? "The AI can't answer this question: " + askedService.providerName() + " stopped it. Try asking it another way."
                                : result.stopped ? juce::String ("You stopped the AI: the question is back down here, if you want to ask it again.")
                                                 : result.error,
                         true, ! result.stopped };
            }

            saveToSong();
            refresh();
            resized();
        }

        void askToReset()
        {
            if (conversation.isEmpty())
                return;

            juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                              .withIconType (juce::MessageBoxIconType::QuestionIcon)
                                              .withTitle ("Start over?")
                                              .withMessage ("The AI forgets this conversation. The song stays as it is.")
                                              .withButton ("Start over", 1)
                                              .withButton ("Cancel", 0)
                                              .withAssociatedComponent (this),
                                          [safeThis = juce::Component::SafePointer<SolPanel> (this)] (int result)
            {
                if (safeThis == nullptr || result != 1)
                    return;

                safeThis->client.stop();
                safeThis->waiting = false;
                safeThis->stopListening();
                safeThis->proposal.reset();
                safeThis->conversation.restore ({});
                safeThis->note = {};
                safeThis->saveToSong();
                safeThis->refresh();
                safeThis->resized();
            });
        }

        void refresh()
        {
            std::vector<ChatView::Line> lines;

            if (conversation.isEmpty() && ! waiting)
                lines.push_back ({ false, "Hi Francesco! Ask me anything about your song: a chord progression, "
                                          "a bassline, why the mix is muddy, how to use something in Sol DAW. "
                                          "Here's how I see your song: press \"What the AI sees\"." });

            for (const auto& bubble : conversation.bubbles())
                lines.push_back ({ bubble.fromFranco, bubble.text, bubble.isNote, false });

            if (waiting)
                lines.push_back (streamingText.isNotEmpty() ? ChatView::Line { false, streamingText }
                                                            : ChatView::Line { false, chat.aiName + " is thinking" + juce::String::repeatedString (".", 1 + (dots / 3) % 3), true, false });

            if (note.text.isNotEmpty())
                lines.push_back (note);

            chat.setLines (std::move (lines));
            scrollToEnd();

            proposalBox.setVisible (proposal.has_value());
            askButton.setButtonText (waiting ? "Stop" : "Ask");
            spendLabel.setText ("this song: " + AppSettings::describeSpend (engine.solSpentDollars), juce::dontSendNotification);
            resetButton.setEnabled (! conversation.isEmpty());
        }

        void scrollToEnd()
        {
            chatViewport.setViewPosition (0, std::max (0, chat.getHeight() - chatViewport.getHeight()));
        }

        void showWhatSolSees()
        {
            juce::DialogWindow::LaunchOptions options;
            options.content.setOwned (new WhatSolSees (SolBridge::describe (engine, getContext())));
            options.dialogTitle = "What the AI sees";
            options.dialogBackgroundColour = SolColours::panel;
            options.componentToCentreAround = this;
            options.escapeKeyTriggersCloseButton = true;
            options.useNativeTitleBar = true;
            options.resizable = true;
            options.launchAsync();
        }

        AudioEngine& engine;
        juce::ApplicationProperties& settings;
        std::function<SolBridge::Context()> getContext;
        std::function<juce::String (const SolBridge::Proposal&)> accept; // mette la proposta nel brano, dà il nome della traccia

        SolChat::Conversation conversation;
        std::optional<SolBridge::Proposal> proposal; // la proposta mostrata
        juce::String proposalId;
        bool listening = false;
        int retries = 0;
        ProposalBox proposalBox;
        SolClient client;
        SolChat::Service askedService; // a chi è andata l'ultima domanda
        bool waiting = false;
        juce::String streamingText;
        ChatView::Line note; // l'ultimo avviso sotto la chat (vuoto = nessuno)
        int seenSongNumber = -1, dots = 0;

        juce::Label artistLabel, spendLabel;
        juce::TextEditor artist, input;
        juce::TextButton seesButton { "What the AI sees" }, askButton { "Ask" }, resetButton { "Start over" };
        juce::Viewport chatViewport;
        ChatView chat;
    };
}

SolWindow::SolWindow (AudioEngine& engine, juce::ApplicationProperties& appSettings, std::function<SolBridge::Context()> getContext,
                      std::function<juce::String (const SolBridge::Proposal&)> acceptProposal)
    : juce::DocumentWindow ("AI", SolColours::panel, juce::DocumentWindow::closeButton), settings (appSettings)
{
    setUsingNativeTitleBar (true);
    setContentOwned (new SolPanel (engine, settings, std::move (getContext), std::move (acceptProposal)), true);
    setResizable (true, false);
    setResizeLimits (420, 420, 2000, 1600);

    const auto saved = settings.getUserSettings()->getValue (windowStateKey);

    if (saved.isEmpty() || ! restoreWindowStateFromString (saved))
        centreWithSize (520, 640);

    setVisible (true);
}

SolWindow::~SolWindow()
{
    saveWindowState();
}

void SolWindow::saveWindowState()
{
    settings.getUserSettings()->setValue (windowStateKey, getWindowStateAsString());
    settings.saveIfNeeded();
}

void SolWindow::closeButtonPressed()
{
    saveWindowState();
    setVisible (false);
}

bool SolWindow::keyPressed (const juce::KeyPress& key)
{
    if (key == juce::KeyPress (juce::KeyPress::F1Key))
    {
        ManualWindow::show (*this, Manual::chapterFor (Manual::Place::sol));
        return true;
    }

    if (key == juce::KeyPress (juce::KeyPress::F2Key))
    {
        closeButtonPressed();
        return true;
    }

    return false;
}
