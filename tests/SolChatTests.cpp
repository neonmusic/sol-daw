// Test della conversazione con Sol, senza internet e senza spendere: la storia (la descrizione del brano
// solo quando cambia, le domande senza risposta tolte, salvata e ripresa), il corpo della richiesta,
// la lettura della risposta a pezzi (testo, pensiero con la firma, spesa), gli errori spiegati e il giro
// completo con una "rete" finta che risponde da sola.

#include "../src/AppSettings.h"
#include "../src/SolBridge.h"
#include "../src/SolClient.h"
#include "TestCheck.h"

namespace
{
    // Una risposta di Sol come la manda Anthropic: prima pensa, poi scrive "Ciao Franco!"
    const juce::StringArray goodStream {
        "event: message_start",
        R"(data: {"type":"message_start","message":{"id":"msg_1","type":"message","role":"assistant","content":[],"usage":{"input_tokens":120,"cache_creation_input_tokens":9000,"cache_read_input_tokens":0,"output_tokens":1}}})",
        "",
        R"(data: {"type":"content_block_start","index":0,"content_block":{"type":"thinking","thinking":"","signature":""}})",
        R"(data: {"type":"content_block_delta","index":0,"delta":{"type":"thinking_delta","thinking":""}})",
        R"(data: {"type":"content_block_delta","index":0,"delta":{"type":"signature_delta","signature":"firma123"}})",
        R"(data: {"type":"content_block_stop","index":0})",
        R"(data: {"type":"content_block_start","index":1,"content_block":{"type":"text","text":""}})",
        R"(data: {"type":"content_block_delta","index":1,"delta":{"type":"text_delta","text":"Ciao "}})",
        "event: ping",
        R"(data: {"type":"ping"})",
        R"(data: {"type":"content_block_delta","index":1,"delta":{"type":"text_delta","text":"Franco!"}})",
        R"(data: {"type":"content_block_stop","index":1})",
        R"(data: {"type":"message_delta","delta":{"stop_reason":"end_turn"},"usage":{"output_tokens":500}})",
        R"(data: {"type":"message_stop"})"
    };

    SolClient::Transport fakeInternet (int status, juce::StringArray lines, juce::String errorText = {},
                                       juce::StringPairArray* seenHeaders = nullptr, juce::String* seenBody = nullptr)
    {
        return [=] (const juce::String&, const juce::String& body, const juce::StringPairArray& headers,
                    const std::function<void (const juce::String&)>& onLine, const std::function<bool()>& shouldStop,
                    juce::String& errorBody)
        {
            if (seenHeaders != nullptr) *seenHeaders = headers;
            if (seenBody != nullptr)    *seenBody = body;

            if (status != 200)
            {
                errorBody = errorText;
                return status;
            }

            for (const auto& line : lines)
            {
                if (shouldStop())
                    break;

                onLine (line);
            }

            return status;
        };
    }
}

void runSolChatTests()
{
    std::cout << "Sol: la storia della conversazione\n";
    {
        SolChat::Conversation chat;
        chat.addQuestion ("Mi fai un basso?", "Tempo: 120 BPM");
        check (chat.isWaitingForAnswer(), "dopo la domanda si aspetta la risposta");

        const auto first = chat.getMessages()[0].getProperty ("content", {});
        check (first.size() == 2 && first[0].getProperty ("text", {}).toString().startsWith ("<brano>")
                   && first[1].getProperty ("text", {}).toString() == "Mi fai un basso?",
               "la prima domanda porta con sé la descrizione del brano");

        SolChat::StreamParser parser;

        for (const auto& line : goodStream)
            parser.feedLine (line);

        chat.addAnswer (parser.getMessage());
        chat.addQuestion ("Più scuro", "Tempo: 120 BPM");
        check (chat.getMessages()[2].getProperty ("content", {}).size() == 1, "se il brano non è cambiato la descrizione non si ripete");

        chat.dropUnansweredQuestion();
        check (chat.getMessages().size() == 2 && ! chat.isWaitingForAnswer(), "una domanda senza risposta si toglie");

        chat.addQuestion ("E adesso?", "Tempo: 126 BPM");
        check (chat.getMessages()[2].getProperty ("content", {}).size() == 2, "se il brano è cambiato la descrizione nuova va con la domanda");

        const auto bubbles = chat.bubbles();
        check (bubbles.size() == 3 && bubbles[0].fromFranco && bubbles[0].text == "Mi fai un basso?"
                   && ! bubbles[1].fromFranco && bubbles[1].text == "Ciao Franco!" && bubbles[2].text == "E adesso?",
               "la chat mostra le domande e le risposte, non la descrizione né il pensiero");

        SolChat::Conversation again;
        again.restore (chat.toJson());
        check (again.getMessages().size() == 3 && again.bubbles().size() == 3, "la conversazione si salva e si riprende");

        again.dropUnansweredQuestion();
        again.addQuestion ("Ancora", "Tempo: 120 BPM");
        check (again.getMessages().getLast().getProperty ("content", {}).size() == 1,
               "ripresa, si ricorda l'ultima descrizione mandata");

        SolChat::Conversation broken;
        broken.restore ("non json");
        check (broken.isEmpty(), "una storia rovinata diventa una conversazione nuova");
    }

    std::cout << "Sol: le proposte nella conversazione\n";
    {
        // Sol scrive due parole e poi propone un basso con lo strumento, a pezzi
        const juce::StringArray proposalStream {
            R"(data: {"type":"message_start","message":{"usage":{"input_tokens":50,"output_tokens":1}}})",
            R"(data: {"type":"content_block_start","index":0,"content_block":{"type":"text","text":""}})",
            R"(data: {"type":"content_block_delta","index":0,"delta":{"type":"text_delta","text":"Ecco un basso."}})",
            R"(data: {"type":"content_block_stop","index":0})",
            R"(data: {"type":"content_block_start","index":1,"content_block":{"type":"tool_use","id":"toolu_1","name":"proponi_note","input":{}}})",
            R"(data: {"type":"content_block_delta","index":1,"delta":{"type":"input_json_delta","partial_json":"{\"titolo\": \"Basso\", \"strumento\": \"synth\", "}})",
            R"(data: {"type":"content_block_delta","index":1,"delta":{"type":"input_json_delta","partial_json":"\"battute\": 2, \"note\": [{\"nota\": \"A1\", \"inizio\": 0, \"durata\": 1}]}"}})",
            R"(data: {"type":"content_block_stop","index":1})",
            R"(data: {"type":"message_delta","delta":{"stop_reason":"tool_use"},"usage":{"output_tokens":80}})",
            R"(data: {"type":"message_stop"})"
        };

        SolChat::StreamParser parser;

        for (const auto& line : proposalStream)
            parser.feedLine (line);

        const auto content = parser.getMessage().getProperty ("content", {});
        check (parser.getStopReason() == "tool_use" && content.size() == 2
                   && content[1].getProperty ("input", {}).getProperty ("titolo", {}).toString() == "Basso"
                   && content[1].getProperty ("input", {}).getProperty ("note", {}).size() == 1,
               "la proposta arriva a pezzi e si rimette insieme");

        SolChat::Conversation chat;
        chat.addQuestion ("Un basso?", "Tempo: 120 BPM");
        chat.addAnswer (parser.getMessage());
        const auto open = chat.openProposal();
        check (open.has_value() && open->id == "toolu_1" && open->input.getProperty ("battute", 0).equals (2),
               "la proposta aspetta la decisione di Francesco");

        chat.addToolResult ("toolu_1", "Accettata: Francesco l'ha messa nel brano.");
        check (! chat.openProposal().has_value() && ! chat.isWaitingForAnswer(), "accettata: niente più in sospeso, e non parte da sola");

        chat.addQuestion ("E ora la batteria", "Tempo: 120 BPM");
        const auto last = chat.getMessages().getLast().getProperty ("content", {});
        check (chat.getMessages().size() == 3 && last.size() == 2 && last[0].getProperty ("type", {}).toString() == "tool_result"
                   && last[1].getProperty ("text", {}).toString() == "E ora la batteria",
               "la decisione parte insieme alla domanda dopo, in un solo messaggio");

        chat.dropUnansweredQuestion();
        check (chat.getMessages().size() == 3 && chat.getMessages().getLast().getProperty ("content", {}).size() == 1,
               "togliendo la domanda la decisione resta");

        const auto bubbles = chat.bubbles();
        check (bubbles.size() == 4 && bubbles[1].text == "Ecco un basso." && bubbles[2].isNote && bubbles[2].text.contains ("Basso")
                   && bubbles[3].isNote && bubbles[3].text.contains ("accepted"),
               "nella chat: il testo di Sol, la proposta e la decisione");

        SolChat::Conversation reopened;
        reopened.restore (chat.toJson());
        check (! reopened.openProposal().has_value(), "riaprendo il brano una proposta decisa resta decisa");

        SolChat::Conversation pending;
        pending.addQuestion ("Un basso?", "x");
        pending.addAnswer (parser.getMessage());
        SolChat::Conversation pendingAgain;
        pendingAgain.restore (pending.toJson());
        check (pendingAgain.openProposal().has_value(), "riaprendo il brano una proposta in sospeso torna");

        const auto body = SolChat::requestBody (chat, "c", "m", SolBridge::proposalTool());
        const auto tool = body.getProperty ("tools", {})[0];
        check (tool.getProperty ("name", {}).toString() == "proponi_note" && (bool) tool.getProperty ("eager_input_streaming", false)
                   && tool.getProperty ("input_schema", {}).isObject(),
               "lo strumento per proporre va nella richiesta");
    }

    std::cout << "Sol: la richiesta e la risposta\n";
    {
        SolChat::Conversation chat;
        chat.addQuestion ("Ciao", "Tempo: 120 BPM");
        const auto body = SolChat::requestBody (chat, "Sei Sol.", "Il manuale.");
        check (body.getProperty ("model", {}).toString() == "claude-opus-5-5" && (bool) body.getProperty ("stream", false)
                   && body.getProperty ("fallbacks", {}).toString() == "default"
                   && body.getProperty ("thinking", {}).getProperty ("type", {}).toString() == "adaptive",
               "Opus 5.5, a pezzi, con il pensiero e la riserva se rifiuta");

        const auto system = body.getProperty ("system", {});
        check (system.size() == 2 && system[0].getProperty ("text", {}).toString() == "Sei Sol."
                   && system[1].getProperty ("cache_control", {}).getProperty ("type", {}).toString() == "ephemeral"
                   && body.getProperty ("messages", {}).size() == 1,
               "carattere e manuale in cima, con il segno per ricordarli");

        SolChat::StreamParser parser;
        juce::StringArray shown;
        parser.onText = [&shown] (const juce::String& text) { shown.add (text); };

        for (const auto& line : goodStream)
            parser.feedLine (line);

        check (parser.isFinished() && parser.getText() == "Ciao Franco!" && parser.getStopReason() == "end_turn",
               "il testo arriva tutto, con il motivo della fine");
        check (shown == juce::StringArray ("Ciao ", "Ciao Franco!"), "il testo si mostra man mano");

        const auto content = parser.getMessage().getProperty ("content", {});
        check (content.size() == 2 && content[0].getProperty ("type", {}).toString() == "thinking"
                   && content[0].getProperty ("signature", {}).toString() == "firma123"
                   && content[1].getProperty ("text", {}).toString() == "Ciao Franco!",
               "il messaggio per la storia tiene il pensiero con la sua firma");

        const auto& usage = parser.getUsage();
        check (usage.inputTokens == 120 && usage.cacheWriteTokens == 9000 && usage.outputTokens == 500
                   && std::abs (usage.dollars() - (120 * 4.0 + 9000 * 5.0 + 500 * 20.0) / 1.0e6) < 1.0e-9,
               "la spesa: 5,5 cent per questa risposta");

        SolChat::StreamParser overloaded;
        overloaded.feedLine (R"(data: {"type":"error","error":{"type":"overloaded_error","message":"Overloaded"}})");
        check (overloaded.isFinished() && overloaded.getError().contains ("overloaded"), "un errore a metà si spiega");
    }

    std::cout << "Sol: gli errori\n";
    {
        check (SolChat::explainError (0, {}).contains ("internet"), "niente rete");
        check (SolChat::explainError (401, R"({"type":"error","error":{"type":"authentication_error","message":"invalid x-api-key"}})").contains ("key"),
               "chiave sbagliata");
        check (SolChat::explainError (400, R"({"type":"error","error":{"type":"invalid_request_error","message":"Your credit balance is too low"}})").contains ("credit"),
               "credito finito");
        check (SolChat::explainError (429, {}).contains ("minute") && SolChat::explainError (529, {}).contains ("overloaded")
                   && SolChat::explainError (500, {}).contains ("problem"),
               "troppe richieste, sovraccarico, guasto");
    }

    std::cout << "Sol: carattere, manuale e spesa\n";
    {
        check (SolBridge::character().contains ("You are the music teacher") && ! SolBridge::character().contains ("You are SOL")
                   && SolBridge::character().contains ("<brano>"),
               "il carattere dell'AI è dentro l'app (senza più il nome Sol) e spiega il blocco del brano");
        check (SolBridge::manualText().contains ("=== The Tracker") && SolBridge::manualText().contains ("Ctrl+R"),
               "Sol riceve tutto il manuale, con i tasti");

        juce::PropertySet spend;
        AppSettings::addSolSpend (spend, 0.05, "2026-11");
        AppSettings::addSolSpend (spend, 0.02, "2026-11");
        check (std::abs (AppSettings::solSpendThisMonth (spend, "2026-11") - 0.07) < 1.0e-9, "la spesa del mese si somma");
        check (juce::exactlyEqual (AppSettings::solSpendThisMonth (spend, "2026-12"), 0.0), "un mese nuovo parte da zero");
        AppSettings::addSolSpend (spend, 0.10, "2026-12");
        check (std::abs (AppSettings::solSpendThisMonth (spend, "2026-12") - 0.10) < 1.0e-9
                   && std::abs (AppSettings::solSpendTotal (spend) - 0.17) < 1.0e-9,
               "il totale tiene tutti i mesi");
        check (AppSettings::describeSpend (0.055) == "5.5 cent" && AppSettings::describeSpend (1.234) == "$ 1.23", "la spesa in parole");

        ProjectData project;
        project.solConversation = R"([{"role":"user","content":[{"type":"text","text":"Ciao <Sol> & \"amici\""}]}])";
        project.solSpentDollars = 0.42;
        const auto loaded = ProjectFile::fromXml (*ProjectFile::toXml (project));
        check (loaded.has_value() && loaded->solConversation == project.solConversation && std::abs (loaded->solSpentDollars - 0.42) < 1.0e-9,
               "la conversazione e la spesa si salvano nel brano, anche con i caratteri strani");
    }

    std::cout << "Sol: il giro completo, con una rete finta\n";
    {
        SolChat::Conversation chat;
        chat.addQuestion ("Ciao", "Tempo: 120 BPM");
        const auto body = SolChat::requestBody (chat, "Sei Sol.", "Il manuale.");
        const auto never = [] { return false; };

        juce::StringPairArray headers;
        juce::String sentBody;
        SolChat::Service anthropic;
        anthropic.key = "sk-ant-prova";
        const auto good = SolClient::run (fakeInternet (200, goodStream, {}, &headers, &sentBody), anthropic, body, {}, never);
        check (good.ok && good.text == "Ciao Franco!" && good.error.isEmpty() && good.message.isObject(), "risposta buona");
        check (headers["x-api-key"] == "sk-ant-prova" && headers["anthropic-version"] == "2026-10-21"
                   && headers["anthropic-beta"] == "server-side-fallback-2026-07-01",
               "la chiave e le intestazioni giuste");
        check (juce::JSON::parse (sentBody).getProperty ("model", {}).toString() == "claude-opus-5-5", "il corpo parte come JSON");

        const auto denied = SolClient::run (fakeInternet (401, {}, R"({"error":{"type":"authentication_error","message":"invalid"}})"),
                                            anthropic, body, {}, never);
        check (! denied.ok && denied.error.contains ("key"), "chiave rifiutata: si dice perché");

        auto cut = goodStream;
        cut.removeRange (8, 100);
        const auto interrupted = SolClient::run (fakeInternet (200, cut), anthropic, body, {}, never);
        check (! interrupted.ok && interrupted.error.contains ("stopped halfway"), "risposta interrotta a metà");

        auto calls = 0;
        const auto stopped = SolClient::run (fakeInternet (200, goodStream), anthropic, body, {}, [&calls] { return ++calls > 5; });
        check (stopped.stopped && ! stopped.ok, "Ferma interrompe la risposta");
    }

    std::cout << "AI: il servizio scelto (Anthropic, formato OpenAI, formato Claude a un altro indirizzo)\n";
    {
        SolChat::Service anthropic;
        anthropic.key = "sk-ant-x";
        const auto ah = anthropic.headers();
        check (anthropic.chatUrl() == "https://api.anthropic.com/v1/messages" && anthropic.modelId() == "claude-opus-5-5"
                   && anthropic.modelName() == "Claude Opus 5.5" && anthropic.knowsPrices() && ah["x-api-key"] == "sk-ant-x"
                   && ah["anthropic-beta"].isNotEmpty() && anthropic.providerName() == "Anthropic",
               "Anthropic: il suo indirizzo, Claude Opus 5.5, la chiave nelle intestazioni, la spesa in dollari");

        SolChat::Service sonnet = anthropic;
        sonnet.model = "claude-sonnet-5-5";
        check (! sonnet.knowsPrices() && sonnet.headers()["anthropic-beta"].isEmpty() && sonnet.modelName() == "claude-sonnet-5-5",
               "Anthropic con un altro modello: niente ripiego di Opus, la spesa non si conta");

        SolChat::Service openai;
        openai.format = SolChat::Format::openai;
        openai.address = "https://api.openai.com/v1/";
        openai.model = "gpt-test";
        openai.key = "sk-proj";
        const auto oh = openai.headers();
        check (openai.chatUrl() == "https://api.openai.com/v1/chat/completions" && openai.modelsUrl() == "https://api.openai.com/v1/models"
                   && oh["Authorization"] == "Bearer sk-proj" && oh["x-api-key"].isEmpty() && openai.providerName() == "OpenAI"
                   && ! openai.knowsPrices(),
               "formato OpenAI: /chat/completions, la chiave come Bearer, il nome del servizio dall'indirizzo");

        SolChat::Service ollama;
        ollama.format = SolChat::Format::openai;
        ollama.address = "http://localhost:11434/v1";
        check (ollama.providerName() == "Ollama" && ollama.headers()["Authorization"].isEmpty() && ollama.modelId().isEmpty()
                   && ollama.isLocal() && ! openai.isLocal() && ! anthropic.isLocal(),
               "Ollama sul computer: senza chiave; senza modello scelto non si parte");

        const auto shortManual = SolBridge::shortManualText();
        check (shortManual.length() < 4000 && SolBridge::manualText().length() > 50000 && shortManual.contains ("Sol Synth")
                   && shortManual.contains ("AI, the teacher") && shortManual.contains ("which chapter"),
               "per Ollama il manuale corto: solo i capitoli (" + juce::String (shortManual.length()) + " lettere invece di "
                   + juce::String (SolBridge::manualText().length()) + ")");

        SolChat::Service other;
        other.format = SolChat::Format::anthropicOther;
        other.address = "https://esempio.test/anthropic";
        other.key = "k";
        check (other.chatUrl() == "https://esempio.test/anthropic/messages" && other.headers()["anthropic-version"] == "2023-06-01"
                   && other.headers()["anthropic-beta"].isEmpty() && other.headers()["x-api-key"] == "k",
               "formato Claude a un altro indirizzo: /messages, la versione di base, niente cose solo di Anthropic");

        check (SolChat::parseModelList (R"({"data":[{"id":"gpt-a","object":"model"},{"id":"gpt-b"},{"id":"gpt-a"}]})") == juce::StringArray { "gpt-a", "gpt-b" }
                   && SolChat::parseModelList ("non json").isEmpty() && SolChat::openAiPresets().size() == 6
                   && SolChat::formatNames().size() == 3,
               "l'elenco dei modelli si legge dalla risposta; gli indirizzi pronti e i tre formati");

        check (SolChat::explainError (404, R"({"error":{"message":"model not found"}})", "OpenAI").contains ("model")
                   && SolChat::explainError (0, {}, "Ollama").contains ("Ollama running")
                   && SolChat::explainError (401, {}, "OpenAI").contains ("AI page"),
               "gli errori col nome del servizio (modello sbagliato, Ollama spento, chiave)");
    }

    std::cout << "AI: la conversazione tradotta nel formato OpenAI, andata e ritorno\n";
    {
        // Una domanda, una risposta di Claude con pensiero, testo e proposta, la decisione, un'altra domanda
        SolChat::Conversation chat;
        chat.addQuestion ("Fammi un basso", "Tempo: 120 BPM");
        chat.addAnswer (juce::JSON::parse (R"({"role":"assistant","content":[{"type":"thinking","thinking":"hmm","signature":"s"},)"
                                           R"({"type":"text","text":"Ecco un basso."},)"
                                           R"({"type":"tool_use","id":"toolu_1","name":"proponi_note","input":{"title":"Basso"}}]})"));
        chat.addToolResult ("toolu_1", "Accepted: on the new track.");
        chat.addQuestion ("Grazie", "Tempo: 120 BPM");

        SolChat::Service openai;
        openai.format = SolChat::Format::openai;
        openai.address = "https://api.openai.com/v1";
        openai.model = "gpt-test";
        const auto body = SolChat::requestBody (openai, chat, "Il carattere.", "Il manuale.", SolBridge::proposalTool());
        const auto* messages = body.getProperty ("messages", {}).getArray();
        const auto* tools = body.getProperty ("tools", {}).getArray();
        auto roles = juce::StringArray();

        if (messages != nullptr)
            for (const auto& m : *messages)
                roles.add (m.getProperty ("role", {}).toString());

        const auto assistant = messages != nullptr && messages->size() > 2 ? (*messages)[2] : juce::var();
        const auto call = assistant.getProperty ("tool_calls", {})[0];
        const auto tool = messages != nullptr && messages->size() > 3 ? (*messages)[3] : juce::var();
        check (roles == juce::StringArray { "system", "user", "assistant", "tool", "user" }
                   && (*messages)[0].getProperty ("content", {}).toString() == "Il carattere.\n\nIl manuale."
                   && (*messages)[1].getProperty ("content", {}).toString().contains ("Fammi un basso")
                   && assistant.getProperty ("content", {}).toString() == "Ecco un basso."
                   && call.getProperty ("id", {}).toString() == "toolu_1"
                   && call.getProperty ("function", {}).getProperty ("name", {}).toString() == "proponi_note"
                   && juce::JSON::parse (call.getProperty ("function", {}).getProperty ("arguments", {}).toString()).getProperty ("title", {}).toString() == "Basso"
                   && tool.getProperty ("tool_call_id", {}).toString() == "toolu_1" && tool.getProperty ("content", {}).toString().startsWith ("Accepted")
                   && ! juce::JSON::toString (body).contains ("hmm"),
               "la storia diventa system, user, assistant (con tool_calls), tool, user; il pensiero di Claude resta fuori");
        check (tools != nullptr && tools->size() == 1 && (*tools)[0].getProperty ("type", {}).toString() == "function"
                   && (*tools)[0].getProperty ("function", {}).getProperty ("parameters", {}).isObject()
                   && ! body.hasProperty ("max_tokens") && ! body.hasProperty ("thinking") && (bool) body.getProperty ("stream", false)
                   && body.getProperty ("model", {}).toString() == "gpt-test",
               "lo strumento delle proposte diventa una function; niente thinking né max_tokens");

        SolChat::Service other;
        other.format = SolChat::Format::anthropicOther;
        other.address = "https://esempio.test";
        other.model = "claude-compatibile";
        const auto plain = SolChat::requestBody (other, chat, "c", "m", SolBridge::proposalTool());
        const auto text = juce::JSON::toString (plain);
        check (! text.contains ("\"thinking\"") && ! text.contains ("cache_control") && ! text.contains ("fallbacks")
                   && ! text.contains ("eager_input_streaming") && text.contains ("tool_use") && text.contains ("tool_result")
                   && plain.getProperty ("model", {}).toString() == "claude-compatibile",
               "formato Claude a un altro indirizzo: la storia uguale ma senza pensiero, cache e ripiego");

        // La risposta nel formato OpenAI: il testo a pezzi, poi una proposta con gli argomenti a pezzi
        SolChat::StreamParser parser (SolChat::Format::openai);
        juce::String shown;
        parser.onText = [&shown] (const juce::String& t) { shown = t; };

        for (const auto* line : { R"(data: {"choices":[{"index":0,"delta":{"role":"assistant","content":""},"finish_reason":null}]})",
                                  R"(data: {"choices":[{"index":0,"delta":{"content":"Ciao "},"finish_reason":null}]})",
                                  R"(data: {"choices":[{"index":0,"delta":{"content":"Franco!"},"finish_reason":null}]})",
                                  R"(data: {"choices":[{"index":0,"delta":{"tool_calls":[{"index":0,"id":"call_9","type":"function","function":{"name":"proponi_note","arguments":"{\"tit"}}]},"finish_reason":null}]})",
                                  R"(data: {"choices":[{"index":0,"delta":{"tool_calls":[{"index":0,"function":{"arguments":"le\":\"Basso\"}"}}]},"finish_reason":null}]})",
                                  R"(data: {"choices":[{"index":0,"delta":{},"finish_reason":"tool_calls"}]})",
                                  "data: [DONE]" })
            parser.feedLine (line);

        const auto answer = parser.getMessage();
        const auto* blocks = answer.getProperty ("content", {}).getArray();
        check (parser.isFinished() && parser.getText() == "Ciao Franco!" && shown == "Ciao Franco!" && parser.getStopReason() == "tool_use"
                   && blocks != nullptr && blocks->size() == 2 && (*blocks)[1].getProperty ("type", {}).toString() == "tool_use"
                   && (*blocks)[1].getProperty ("id", {}).toString() == "call_9"
                   && (*blocks)[1].getProperty ("input", {}).getProperty ("title", {}).toString() == "Basso",
               "la risposta di OpenAI torna nel formato della storia: il testo e la proposta, con i suoi argomenti interi");

        SolChat::Conversation after;
        after.addQuestion ("Un basso?", "Tempo");
        after.addAnswer (answer);
        check (after.openProposal().has_value() && after.openProposal()->id == "call_9",
               "la proposta arrivata da OpenAI si mostra come quelle di Claude");

        // Il giro completo con la rete finta: l'indirizzo giusto, e un errore spiegato col nome del servizio
        juce::String seenUrl;
        const SolClient::Transport fake = [&seenUrl] (const juce::String& url, const juce::String&, const juce::StringPairArray&,
                                                      const std::function<void (const juce::String&)>& onLine, const std::function<bool()>&,
                                                      juce::String&)
        {
            seenUrl = url;
            onLine (R"(data: {"choices":[{"index":0,"delta":{"content":"Ok"},"finish_reason":"stop"}]})");
            onLine ("data: [DONE]");
            return 200;
        };
        const auto never = [] { return false; };
        const auto done = SolClient::run (fake, openai, body, {}, never);
        const SolClient::Transport refused = [] (const juce::String&, const juce::String&, const juce::StringPairArray&,
                                                 const std::function<void (const juce::String&)>&, const std::function<bool()>&,
                                                 juce::String& errorBody)
        {
            errorBody = R"({"error":{"message":"The model `gpt-test` does not exist"}})";
            return 404;
        };
        const auto missing = SolClient::run (refused, openai, body, {}, never);
        check (done.ok && done.text == "Ok" && done.stopReason == "end_turn" && seenUrl == "https://api.openai.com/v1/chat/completions"
                   && ! missing.ok && missing.error.contains ("OpenAI") && missing.error.contains ("model"),
               "il giro completo nel formato OpenAI, e l'errore col nome del servizio");
    }
}
