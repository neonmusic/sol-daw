#include "SolChat.h"
#include "AppSettings.h"

namespace SolChat
{
    namespace
    {
        constexpr auto songOpen = "<brano>";

        juce::var object()
        {
            return juce::var (new juce::DynamicObject());
        }

        juce::var textBlock (const juce::String& text)
        {
            auto block = object();
            block.getDynamicObject()->setProperty ("type", "text");
            block.getDynamicObject()->setProperty ("text", text);
            return block;
        }

        juce::var copyOf (const juce::var& value)
        {
            return juce::JSON::parse (juce::JSON::toString (value, true));
        }

        // L'ultima descrizione del brano mandata, cercando dalla fine
        juce::String lastDescriptionIn (const juce::Array<juce::var>& messages)
        {
            for (int m = messages.size(); --m >= 0;)
            {
                if (messages[m].getProperty ("role", {}).toString() != "user")
                    continue;

                if (const auto* content = messages[m].getProperty ("content", {}).getArray())
                    for (const auto& block : *content)
                        if (const auto text = block.getProperty ("text", {}).toString(); text.startsWith (songOpen))
                            return text;
            }

            return {};
        }

        juce::String descriptionBlockText (const juce::String& description)
        {
            return juce::String (songOpen) + "\n" + description.trim() + "\n</brano>";
        }
    }

    //==============================================================================

    void Conversation::restore (const juce::String& json)
    {
        messages.clear();

        const auto parsed = juce::JSON::parse (json);

        if (const auto* array = parsed.getArray())
            for (const auto& message : *array)
                if (message.isObject())
                    messages.add (message);

        lastDescription = lastDescriptionIn (messages);
    }

    juce::String Conversation::toJson() const
    {
        return messages.isEmpty() ? juce::String() : juce::JSON::toString (juce::var (messages), true);
    }

    namespace
    {
        // Il messaggio di Francesco ancora da mandare in fondo alla storia (solo decisioni sulle proposte), oppure null
        juce::DynamicObject* trailingUserMessage (juce::Array<juce::var>& messages)
        {
            return ! messages.isEmpty() && messages.getLast().getProperty ("role", {}).toString() == "user"
                 ? messages.getReference (messages.size() - 1).getDynamicObject() : nullptr;
        }

        juce::Array<juce::var>* contentOf (juce::DynamicObject* message)
        {
            return message != nullptr ? message->getProperty ("content").getArray() : nullptr;
        }

        // Come si legge per Francesco la decisione mandata a Sol (vuoto = non si mostra)
        const char* decisionText (const juce::String& result)
        {
            // (anche le parole italiane delle conversazioni salvate prima dell'inglese)
            if (result.startsWith ("Accepted") || result.startsWith ("Accettata"))  return "You accepted the proposal: it's in the song now.";
            if (result.startsWith ("Rejected") || result.startsWith ("Rifiutata"))  return "You rejected the proposal.";
            if (result.startsWith ("Redo") || result.startsWith ("Da rifare"))      return "You asked the AI to redo it.";
            if (result.startsWith ("Invalid") || result.startsWith ("Non valida"))  return "The AI's proposal wasn't right: it's redoing it.";
            return "";
        }
    }

    void Conversation::addQuestion (const juce::String& question, const juce::String& songDescription)
    {
        juce::Array<juce::var> content;
        const auto description = descriptionBlockText (songDescription);

        if (songDescription.isNotEmpty() && description != lastDescription)
        {
            content.add (textBlock (description));
            lastDescription = description;
        }

        content.add (textBlock (question.trim()));

        // Dopo le decisioni sulle proposte la domanda va nello stesso messaggio (Francesco parla una volta sola)
        if (auto* pending = contentOf (trailingUserMessage (messages)))
        {
            pending->addArray (content);
            return;
        }

        auto message = object();
        message.getDynamicObject()->setProperty ("role", "user");
        message.getDynamicObject()->setProperty ("content", content);
        messages.add (message);
    }

    void Conversation::addToolResult (const juce::String& toolUseId, const juce::String& text, bool isError)
    {
        auto result = object();
        result.getDynamicObject()->setProperty ("type", "tool_result");
        result.getDynamicObject()->setProperty ("tool_use_id", toolUseId);
        result.getDynamicObject()->setProperty ("content", text);

        if (isError)
            result.getDynamicObject()->setProperty ("is_error", true);

        if (auto* pending = contentOf (trailingUserMessage (messages)))
        {
            pending->add (result);
            return;
        }

        auto message = object();
        message.getDynamicObject()->setProperty ("role", "user");
        message.getDynamicObject()->setProperty ("content", juce::Array<juce::var> { result });
        messages.add (message);
    }

    void Conversation::addAnswer (const juce::var& assistantMessage)
    {
        messages.add (copyOf (assistantMessage));
    }

    // Si toglie la domanda (e la descrizione); le decisioni sulle proposte restano, Sol le deve sapere
    void Conversation::dropUnansweredQuestion()
    {
        auto* message = trailingUserMessage (messages);

        if (auto* content = contentOf (message))
        {
            for (int i = content->size(); --i >= 0;)
                if (content->getReference (i).getProperty ("type", {}).toString() == "text")
                    content->remove (i);

            if (content->isEmpty())
                messages.removeLast();

            lastDescription = lastDescriptionIn (messages);
        }
    }

    bool Conversation::isWaitingForAnswer() const
    {
        if (messages.isEmpty() || messages.getLast().getProperty ("role", {}).toString() != "user")
            return false;

        if (const auto* content = messages.getLast().getProperty ("content", {}).getArray())
            for (const auto& block : *content)
                if (block.getProperty ("type", {}).toString() == "text")
                    return true;

        return false;
    }

    juce::StringArray Conversation::openToolUses() const
    {
        juce::StringArray open;

        // L'ultima risposta di Sol, e quello che Francesco ha già deciso dopo
        auto answerIndex = messages.size() - 1;

        if (answerIndex >= 0 && messages[answerIndex].getProperty ("role", {}).toString() == "user")
            --answerIndex;

        if (answerIndex < 0 || messages[answerIndex].getProperty ("role", {}).toString() != "assistant")
            return open;

        if (const auto* content = messages[answerIndex].getProperty ("content", {}).getArray())
            for (const auto& block : *content)
                if (block.getProperty ("type", {}).toString() == "tool_use")
                    open.add (block.getProperty ("id", {}).toString());

        if (answerIndex + 1 < messages.size())
            if (const auto* decided = messages[answerIndex + 1].getProperty ("content", {}).getArray())
                for (const auto& block : *decided)
                    open.removeString (block.getProperty ("tool_use_id", {}).toString());

        return open;
    }

    std::optional<Conversation::ToolUse> Conversation::openProposal() const
    {
        const auto open = openToolUses();

        if (open.isEmpty())
            return std::nullopt;

        for (int m = messages.size(); --m >= 0;)
            if (const auto* content = messages[m].getProperty ("content", {}).getArray())
                for (const auto& block : *content)
                    if (block.getProperty ("id", {}).toString() == open[0])
                        return ToolUse { open[0], block.getProperty ("input", {}) };

        return std::nullopt;
    }

    std::vector<Bubble> Conversation::bubbles() const
    {
        std::vector<Bubble> result;

        for (const auto& message : messages)
        {
            const auto fromFranco = message.getProperty ("role", {}).toString() == "user";
            const auto* content = message.getProperty ("content", {}).getArray();

            if (content == nullptr)
                continue;

            juce::String text;

            for (const auto& block : *content)
            {
                const auto type = block.getProperty ("type", {}).toString();

                if (type == "tool_result")
                {
                    if (const auto decision = juce::String::fromUTF8 (decisionText (block.getProperty ("content", {}).toString())); decision.isNotEmpty())
                        result.push_back ({ true, decision, true });

                    continue;
                }

                if (type == "tool_use")
                {
                    if (text.trim().isNotEmpty())
                        result.push_back ({ fromFranco, text.trim() });

                    text.clear();
                    const auto input = block.getProperty ("input", {});
                    const auto title = input.hasProperty ("title") ? input.getProperty ("title", {}) : input.getProperty ("titolo", "untitled");
                    const auto bars = input.hasProperty ("bars") ? input.getProperty ("bars", 0) : input.getProperty ("battute", 0);
                    result.push_back ({ false, "Proposal: \"" + title.toString() + "\", " + juce::String ((int) bars) + " bars", true });
                    continue;
                }

                if (type != "text")
                    continue;

                const auto blockText = block.getProperty ("text", {}).toString();

                if (fromFranco)
                    text = blockText.startsWith (songOpen) ? text : blockText; // la domanda è l'ultimo testo
                else
                    text << blockText;
            }

            if (text.trim().isNotEmpty())
                result.push_back ({ fromFranco, text.trim() });
        }

        return result;
    }

    //==============================================================================

    //==============================================================================
    // Il servizio AI

    namespace
    {
        constexpr auto formatKey = "aiFormat";

        juce::String addressKey (Format format) { return "aiAddress" + juce::String ((int) format); }
        juce::String modelKey (Format format)   { return "aiModel" + juce::String ((int) format); }

        // Il messaggio senza i blocchi del pensiero (solo Anthropic li capisce, con la sua firma)
        juce::var withoutThinking (const juce::var& message)
        {
            auto copy = copyOf (message);

            if (const auto* content = message.getProperty ("content", {}).getArray())
            {
                juce::Array<juce::var> kept;

                for (const auto& block : *content)
                    if (const auto type = block.getProperty ("type", {}).toString(); type != "thinking" && type != "redacted_thinking")
                        kept.add (copyOf (block));

                copy.getDynamicObject()->setProperty ("content", kept);
            }

            return copy;
        }

        // Il testo dei blocchi "text" (o la stringa, se il contenuto è una stringa)
        juce::String textOf (const juce::var& content)
        {
            if (content.isString())
                return content.toString();

            juce::StringArray parts;

            if (const auto* blocks = content.getArray())
                for (const auto& block : *blocks)
                    if (block.getProperty ("type", {}).toString() == "text")
                        parts.add (block.getProperty ("text", {}).toString());

            return parts.joinIntoString ("\n\n");
        }

        juce::var message (const juce::String& role, const juce::var& content)
        {
            auto m = object();
            m.getDynamicObject()->setProperty ("role", role);
            m.getDynamicObject()->setProperty ("content", content);
            return m;
        }

        // La storia di Anthropic nel formato OpenAI: i risultati degli strumenti diventano messaggi "tool" (subito dopo
        // la risposta che li ha chiesti), gli usi degli strumenti diventano tool_calls, il pensiero si lascia
        juce::Array<juce::var> openAiMessages (const juce::Array<juce::var>& history, const juce::String& system)
        {
            juce::Array<juce::var> out;
            out.add (message ("system", system));

            for (const auto& m : history)
            {
                const auto role = m.getProperty ("role", {}).toString();
                const auto content = m.getProperty ("content", {});

                if (role == "assistant")
                {
                    juce::Array<juce::var> calls;

                    if (const auto* blocks = content.getArray())
                        for (const auto& block : *blocks)
                            if (block.getProperty ("type", {}).toString() == "tool_use")
                            {
                                auto function = object();
                                function.getDynamicObject()->setProperty ("name", block.getProperty ("name", {}));
                                function.getDynamicObject()->setProperty ("arguments", juce::JSON::toString (block.getProperty ("input", {}), true));
                                auto call = object();
                                call.getDynamicObject()->setProperty ("id", block.getProperty ("id", {}));
                                call.getDynamicObject()->setProperty ("type", "function");
                                call.getDynamicObject()->setProperty ("function", function);
                                calls.add (call);
                            }

                    const auto text = textOf (content);
                    auto answer = message ("assistant", text.isEmpty() && ! calls.isEmpty() ? juce::var() : juce::var (text));

                    if (! calls.isEmpty())
                        answer.getDynamicObject()->setProperty ("tool_calls", calls);

                    out.add (answer);
                    continue;
                }

                if (const auto* blocks = content.getArray())
                    for (const auto& block : *blocks)
                        if (block.getProperty ("type", {}).toString() == "tool_result")
                        {
                            auto result = message ("tool", textOf (block.getProperty ("content", {})));
                            result.getDynamicObject()->setProperty ("tool_call_id", block.getProperty ("tool_use_id", {}));
                            out.add (result);
                        }

                if (const auto text = textOf (content); text.isNotEmpty())
                    out.add (message ("user", text));
            }

            return out;
        }

        // Lo strumento di Anthropic come "function" di OpenAI
        juce::var openAiTool (const juce::var& tool)
        {
            auto function = object();
            function.getDynamicObject()->setProperty ("name", tool.getProperty ("name", {}));
            function.getDynamicObject()->setProperty ("description", tool.getProperty ("description", {}));
            function.getDynamicObject()->setProperty ("parameters", copyOf (tool.getProperty ("input_schema", {})));
            auto wrapped = object();
            wrapped.getDynamicObject()->setProperty ("type", "function");
            wrapped.getDynamicObject()->setProperty ("function", function);
            return wrapped;
        }
    }

    const juce::StringArray& formatNames()
    {
        static const juce::StringArray names { "Anthropic (Claude)", "OpenAI format (ChatGPT, Grok, Mistral, OpenRouter, Ollama...)",
                                               "Claude format, at another address" };
        return names;
    }

    const std::vector<Preset>& openAiPresets()
    {
        static const std::vector<Preset> presets {
            { "OpenAI (ChatGPT)", "https://api.openai.com/v1", "https://platform.openai.com/api-keys" },
            { "xAI (Grok)", "https://api.x.ai/v1", "https://console.x.ai" },
            { "Mistral", "https://api.mistral.ai/v1", "https://console.mistral.ai/api-keys" },
            { "DeepSeek", "https://api.deepseek.com/v1", "https://platform.deepseek.com/api_keys" },
            { "OpenRouter (many AIs, one key)", "https://openrouter.ai/api/v1", "https://openrouter.ai/keys" },
            { "Ollama (free, on this computer, no key)", "http://localhost:11434/v1", "https://ollama.com/download" } };
        return presets;
    }

    juce::String Service::apiBase() const
    {
        if (format == Format::anthropic)
            return "https://api.anthropic.com/v1";

        auto base = address.trim();

        while (base.endsWithChar ('/'))
            base = base.dropLastCharacters (1);

        return base;
    }

    juce::String Service::chatUrl() const
    {
        return apiBase() + (format == Format::openai ? "/chat/completions" : "/messages");
    }

    juce::String Service::modelsUrl() const
    {
        return apiBase() + "/models";
    }

    juce::String Service::modelId() const
    {
        const auto chosen = model.trim();
        return chosen.isNotEmpty() || format != Format::anthropic ? chosen : juce::String (AppSettings::modelId);
    }

    juce::StringPairArray Service::headers() const
    {
        juce::StringPairArray h;
        h.set ("Content-Type", "application/json");

        if (format == Format::openai)
        {
            if (key.isNotEmpty())
                h.set ("Authorization", "Bearer " + key);

            return h;
        }

        h.set ("x-api-key", key);

        if (format == Format::anthropic)
        {
            h.set ("anthropic-version", apiVersion);

            if (modelId() == AppSettings::modelId)
                h.set ("anthropic-beta", fallbackBeta);
        }
        else
        {
            h.set ("anthropic-version", "2023-06-01");
            h.set ("Authorization", "Bearer " + key);
        }

        return h;
    }

    juce::String Service::modelName() const
    {
        return modelId() == AppSettings::modelId ? juce::String (AppSettings::modelName) : modelId();
    }

    juce::String Service::providerName() const
    {
        if (format == Format::anthropic)
            return "Anthropic";

        const auto host = juce::URL (apiBase()).getDomain();

        for (const auto& [part, name] : { std::pair<const char*, const char*> { "openai.com", "OpenAI" }, { "x.ai", "xAI" },
                                          { "mistral.ai", "Mistral" }, { "deepseek.com", "DeepSeek" }, { "openrouter.ai", "OpenRouter" },
                                          { "localhost", "Ollama" }, { "127.0.0.1", "Ollama" } })
            if (host.contains (part))
                return name;

        return host.isNotEmpty() ? host : juce::String ("the AI service");
    }

    bool Service::knowsPrices() const
    {
        return format == Format::anthropic && modelId() == AppSettings::modelId;
    }

    bool Service::isLocal() const
    {
        return format == Format::openai && providerName() == "Ollama";
    }

    juce::String keysPageFor (const Service& service)
    {
        if (service.format == Format::anthropic)
            return AppSettings::keysPage;

        for (const auto& preset : openAiPresets())
            if (preset.address == service.apiBase())
                return preset.keysPage;

        return {};
    }

    juce::File keyFileFor (Format format)
    {
        switch (format)
        {
            case Format::openai:         return AppSettings::keyFile().getSiblingFile ("openai-format.key");
            case Format::anthropicOther: return AppSettings::keyFile().getSiblingFile ("claude-format.key");
            case Format::anthropic:      break;
        }

        return AppSettings::keyFile();
    }

    Service loadService (const juce::PropertySet& settings, Format format)
    {
        Service service;
        service.format = format;
        service.address = settings.getValue (addressKey (format), format == Format::openai ? openAiPresets().front().address : juce::String());
        service.model = settings.getValue (modelKey (format));
        service.key = AppSettings::readKey (keyFileFor (format));
        return service;
    }

    Service loadService (const juce::PropertySet& settings)
    {
        return loadService (settings, (Format) juce::jlimit (0, 2, settings.getIntValue (formatKey, 0)));
    }

    void saveService (juce::PropertySet& settings, const Service& service)
    {
        settings.setValue (formatKey, (int) service.format);
        settings.setValue (addressKey (service.format), service.address.trim());
        settings.setValue (modelKey (service.format), service.model.trim());
        AppSettings::writeKey (keyFileFor (service.format), service.key.trim());
    }

    juce::StringArray parseModelList (const juce::String& json)
    {
        juce::StringArray ids;
        const auto parsed = juce::JSON::parse (json); // deve vivere finché si legge l'elenco

        if (const auto* data = parsed.getProperty ("data", {}).getArray())
            for (const auto& entry : *data)
                if (const auto id = entry.getProperty ("id", {}).toString(); id.isNotEmpty())
                    ids.addIfNotAlreadyThere (id);

        return ids;
    }

    juce::var requestBody (const Service& service, const Conversation& conversation, const juce::String& character,
                           const juce::String& manual, const juce::var& tool)
    {
        if (service.format == Format::anthropic)
        {
            auto body = requestBody (conversation, character, manual, tool);
            body.getDynamicObject()->setProperty ("model", service.modelId());

            if (service.modelId() != AppSettings::modelId)
                body.getDynamicObject()->removeProperty ("fallbacks"); // il ripiego è solo per Opus 5.5

            return body;
        }

        juce::Array<juce::var> history;

        for (const auto& m : conversation.getMessages())
            history.add (withoutThinking (m));

        auto body = object();
        auto* fields = body.getDynamicObject();
        fields->setProperty ("model", service.modelId());
        fields->setProperty ("stream", true);

        if (service.format == Format::openai)
        {
            fields->setProperty ("messages", openAiMessages (history, character + "\n\n" + manual));

            if (tool.isObject())
                fields->setProperty ("tools", juce::Array<juce::var> { openAiTool (tool) });

            return body;
        }

        // Claude a un altro indirizzo: il formato di Anthropic, ma solo le cose di base
        fields->setProperty ("max_tokens", maxTokens);
        fields->setProperty ("system", juce::Array<juce::var> { textBlock (character), textBlock (manual) });
        fields->setProperty ("messages", history);

        if (tool.isObject())
        {
            auto plain = copyOf (tool);
            plain.getDynamicObject()->removeProperty ("eager_input_streaming");
            fields->setProperty ("tools", juce::Array<juce::var> { plain });
        }

        return body;
    }

    juce::var requestBody (const Conversation& conversation, const juce::String& character, const juce::String& manual,
                           const juce::var& tool)
    {
        auto body = object();
        auto* fields = body.getDynamicObject();
        fields->setProperty ("model", AppSettings::modelId);
        fields->setProperty ("max_tokens", maxTokens);
        fields->setProperty ("stream", true);
        fields->setProperty ("fallbacks", "default");

        auto thinking = object();
        thinking.getDynamicObject()->setProperty ("type", "adaptive");
        fields->setProperty ("thinking", thinking);

        auto outputConfig = object();
        outputConfig.getDynamicObject()->setProperty ("effort", "medium");
        fields->setProperty ("output_config", outputConfig);

        if (tool.isObject())
            fields->setProperty ("tools", juce::Array<juce::var> { tool });

        // Carattere e manuale non cambiano mai: il segno dopo il manuale dice ad Anthropic di ricordarli
        auto cache = object();
        cache.getDynamicObject()->setProperty ("type", "ephemeral");
        auto manualBlock = textBlock (manual);
        manualBlock.getDynamicObject()->setProperty ("cache_control", cache);
        fields->setProperty ("system", juce::Array<juce::var> { textBlock (character), manualBlock });

        // E anche la storia, fino all'ultima domanda
        fields->setProperty ("cache_control", copyOf (cache));
        fields->setProperty ("messages", conversation.getMessages());
        return body;
    }

    double Usage::dollars() const
    {
        return (inputTokens * 4.0 + outputTokens * 20.0 + cacheReadTokens * 0.20 + cacheWriteTokens * 5.0) / 1.0e6;
    }

    //==============================================================================

    void StreamParser::feedLine (const juce::String& line)
    {
        if (! line.startsWith ("data:"))
            return; // "event: ..." e le righe vuote: il tipo sta anche dentro i dati

        const auto payload = line.substring (5).trim();

        if (format == Format::openai && payload == "[DONE]")
        {
            finishOpenAi();
            return;
        }

        const auto data = juce::JSON::parse (payload);

        if (data.isObject())
        {
            if (format == Format::openai)
                handleOpenAi (data);
            else
                handle (data);
        }
    }

    // {"choices":[{"delta":{"content":"...","tool_calls":[{"index":0,"id":"...","function":{"name":"...","arguments":"..."}}]},
    // "finish_reason":null}]}: il testo nel blocco 0, ogni strumento nel blocco 1 + il suo indice
    void StreamParser::handleOpenAi (const juce::var& data)
    {
        if (const auto details = data.getProperty ("error", {}); details.isObject())
        {
            error = "The AI service says: " + details.getProperty ("message", "error").toString();
            finished = true;
            return;
        }

        if (const auto used = data.getProperty ("usage", {}); used.isObject())
        {
            usage.inputTokens = (int) used.getProperty ("prompt_tokens", usage.inputTokens);
            usage.outputTokens = (int) used.getProperty ("completion_tokens", usage.outputTokens);
        }

        const auto* choices = data.getProperty ("choices", {}).getArray();

        if (choices == nullptr || choices->isEmpty())
            return;

        const auto& choice = choices->getReference (0);
        const auto delta = choice.getProperty ("delta", {});
        const auto ensure = [this] (int index, const juce::String& type)
        {
            while (blocks.size() <= index)
                blocks.add ({});

            partialJson.resize ((size_t) blocks.size());

            if (! blocks[index].isObject())
            {
                auto block = juce::var (new juce::DynamicObject());
                block.getDynamicObject()->setProperty ("type", type);
                blocks.set (index, block);
            }

            return blocks.getReference (index).getDynamicObject();
        };

        if (const auto text = delta.getProperty ("content", {}); text.isString() && text.toString().isNotEmpty())
        {
            auto* block = ensure (0, "text");
            block->setProperty ("text", block->getProperty ("text").toString() + text.toString());

            if (onText != nullptr)
                onText (getText());
        }

        if (const auto* calls = delta.getProperty ("tool_calls", {}).getArray())
            for (const auto& call : *calls)
            {
                const auto index = 1 + (int) call.getProperty ("index", 0);
                auto* block = ensure (index, "tool_use");

                if (const auto id = call.getProperty ("id", {}).toString(); id.isNotEmpty())
                    block->setProperty ("id", id);

                const auto function = call.getProperty ("function", {});

                if (const auto name = function.getProperty ("name", {}).toString(); name.isNotEmpty())
                    block->setProperty ("name", name);

                partialJson[(size_t) index] += function.getProperty ("arguments", {}).toString();
            }

        if (const auto reason = choice.getProperty ("finish_reason", {}).toString(); reason.isNotEmpty() && reason != "null")
        {
            stopReason = reason == "tool_calls" ? "tool_use" : reason == "length" ? "max_tokens"
                       : reason == "content_filter" ? "refusal" : "end_turn";
            finishOpenAi();
        }
    }

    void StreamParser::finishOpenAi()
    {
        for (int i = 0; i < blocks.size(); ++i)
            if (auto* block = blocks.getReference (i).getDynamicObject(); block != nullptr && block->getProperty ("type").toString() == "tool_use")
            {
                const auto json = partialJson[(size_t) i].trim();
                block->setProperty ("input", json.isNotEmpty() ? juce::JSON::parse (json) : juce::var (new juce::DynamicObject()));

                if (block->getProperty ("id").toString().isEmpty())
                    block->setProperty ("id", "call_" + juce::String (i));
            }

        if (stopReason.isEmpty())
            stopReason = "end_turn";

        finished = true;
    }

    void StreamParser::handle (const juce::var& data)
    {
        const auto type = data.getProperty ("type", {}).toString();

        if (type == "message_start")
        {
            const auto used = data.getProperty ("message", {}).getProperty ("usage", {});
            usage.inputTokens = (int) used.getProperty ("input_tokens", 0);
            usage.cacheReadTokens = (int) used.getProperty ("cache_read_input_tokens", 0);
            usage.cacheWriteTokens = (int) used.getProperty ("cache_creation_input_tokens", 0);
            usage.outputTokens = (int) used.getProperty ("output_tokens", 0);
        }
        else if (type == "content_block_start")
        {
            const auto index = (int) data.getProperty ("index", 0);

            while (blocks.size() <= index)
                blocks.add ({});

            partialJson.resize ((size_t) blocks.size());
            blocks.set (index, juce::JSON::parse (juce::JSON::toString (data.getProperty ("content_block", {}), true)));
        }
        else if (type == "content_block_delta")
        {
            const auto index = (int) data.getProperty ("index", 0);
            const auto delta = data.getProperty ("delta", {});
            auto* block = juce::isPositiveAndBelow (index, blocks.size()) ? blocks.getReference (index).getDynamicObject() : nullptr;

            if (block == nullptr)
                return;

            const auto deltaType = delta.getProperty ("type", {}).toString();

            if (deltaType == "text_delta")
            {
                block->setProperty ("text", block->getProperty ("text").toString() + delta.getProperty ("text", {}).toString());

                if (onText != nullptr)
                    onText (getText());
            }
            else if (deltaType == "thinking_delta")
            {
                block->setProperty ("thinking", block->getProperty ("thinking").toString() + delta.getProperty ("thinking", {}).toString());
            }
            else if (deltaType == "signature_delta")
            {
                block->setProperty ("signature", delta.getProperty ("signature", {}));
            }
            else if (deltaType == "input_json_delta")
            {
                partialJson[(size_t) index] += delta.getProperty ("partial_json", {}).toString();
            }
        }
        else if (type == "content_block_stop")
        {
            const auto index = (int) data.getProperty ("index", 0);

            if (juce::isPositiveAndBelow (index, blocks.size()) && partialJson[(size_t) index].isNotEmpty())
                if (auto* block = blocks.getReference (index).getDynamicObject())
                    block->setProperty ("input", juce::JSON::parse (partialJson[(size_t) index]));
        }
        else if (type == "message_delta")
        {
            stopReason = data.getProperty ("delta", {}).getProperty ("stop_reason", stopReason).toString();
            const auto used = data.getProperty ("usage", {});

            if (used.hasProperty ("output_tokens"))
                usage.outputTokens = (int) used.getProperty ("output_tokens", 0);

            if (used.hasProperty ("input_tokens"))
                usage.inputTokens = (int) used.getProperty ("input_tokens", 0);
        }
        else if (type == "message_stop")
        {
            finished = true;
        }
        else if (type == "error")
        {
            const auto details = data.getProperty ("error", {});
            error = details.getProperty ("type", {}).toString() == "overloaded_error"
                  ? juce::String ("The AI service is overloaded right now: try again shortly.")
                  : "The AI service says: " + details.getProperty ("message", "error").toString();
            finished = true;
        }
    }

    juce::String StreamParser::getText() const
    {
        juce::String text;

        for (const auto& block : blocks)
            if (block.getProperty ("type", {}).toString() == "text")
                text << block.getProperty ("text", {}).toString();

        return text;
    }

    juce::var StreamParser::getMessage() const
    {
        juce::Array<juce::var> content;

        for (const auto& block : blocks)
            if (block.isObject() && ! (block.getProperty ("type", {}).toString() == "text" && block.getProperty ("text", {}).toString().isEmpty()))
                content.add (block);

        auto message = object();
        message.getDynamicObject()->setProperty ("role", "assistant");
        message.getDynamicObject()->setProperty ("content", content);
        return message;
    }

    //==============================================================================

    juce::String explainError (int statusCode, const juce::String& responseBody, const juce::String& provider)
    {
        const auto details = juce::JSON::parse (responseBody).getProperty ("error", {});
        const auto message = details.isObject() ? details.getProperty ("message", {}).toString() : details.toString();
        const auto type = details.getProperty ("type", {}).toString();

        if (statusCode == 0)
            return "I can't reach " + provider + ": check the internet connection"
                   + (provider == "Ollama" ? juce::String (" (is Ollama running?)") : juce::String()) + ".";

        if (statusCode == 401)
            return "The key doesn't work: check it in Settings, AI page.";

        if (statusCode == 403)
            return "The key doesn't have permission to use this model.";

        if (statusCode == 404 && provider != "Anthropic")
            return provider + " doesn't know this model or this address: check them in Settings, AI page"
                   + (message.isNotEmpty() ? " (" + message + ")" : juce::String()) + ".";

        if (message.containsIgnoreCase ("credit balance") || message.containsIgnoreCase ("quota") || statusCode == 402)
            return "The key has run out of credit: top it up on the " + provider + " site (Settings, AI page, Get a key).";

        if (statusCode == 429)
            return "Too many requests in a short time: try again in a minute.";

        if (statusCode == 529 || type == "overloaded_error")
            return provider + " is overloaded right now: try again shortly.";

        if (statusCode >= 500)
            return provider + " had a problem: try again shortly.";

        return provider + " says: " + (message.isNotEmpty() ? message : "error " + juce::String (statusCode));
    }
}
