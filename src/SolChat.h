#pragma once

#include <juce_core/juce_core.h>
#include <optional>

// La conversazione con l'AI (di partenza Claude Opus 5.5, API Messages di Anthropic), senza rete: la rete la fa SolClient.
// - La storia è la lista dei messaggi come la vuole l'API, con le risposte di Sol tenute com'erano (anche i
//   blocchi del pensiero): si aggiunge sempre in fondo, mai si cambia quello che c'è, così Anthropic
//   riconosce il pezzo già visto (costa meno) e il pensiero di Sol resta valido.
// - Ogni domanda di Franco porta con sé "Cosa vede Sol" solo se il brano è cambiato dall'ultima volta.
// - Il carattere di Sol e il manuale di Sol DAW stanno all'inizio (system), sempre uguali: Anthropic li
//   ricorda tra una domanda e l'altra.
// - StreamParser legge la risposta che arriva a pezzi (SSE) e ricostruisce il messaggio di Sol.
namespace SolChat
{
    // --- Il servizio AI (Impostazioni → AI): chi risponde e in che "dialetto" ---
    // Anthropic (Claude), il formato di OpenAI (ChatGPT, Grok, Mistral, OpenRouter, DeepSeek, Ollama sul computer...)
    // o il formato di Claude a un altro indirizzo. La storia resta sempre nel formato di Anthropic: per il formato
    // OpenAI la domanda si traduce andando e la risposta tornando (requestBody, StreamParser)
    enum class Format { anthropic, openai, anthropicOther };

    struct Service
    {
        Format format = Format::anthropic;
        juce::String address; // "https://api.openai.com/v1" (per Anthropic si usa il suo)
        juce::String model;   // vuoto: quello di partenza (per Anthropic Claude Opus 5.5)
        juce::String key;

        juce::String apiBase() const;            // l'indirizzo, senza "/" in fondo
        juce::String chatUrl() const;            // .../messages oppure .../chat/completions
        juce::String modelsUrl() const;          // .../models (l'elenco dei modelli, gratis)
        juce::String modelId() const;            // il modello da chiedere
        juce::StringPairArray headers() const;   // la chiave e il resto
        juce::String modelName() const;          // "Claude Opus 5.5", o il modello com'è scritto
        juce::String providerName() const;       // "Anthropic", "OpenAI", "xAI", "Ollama"... (dall'indirizzo)
        bool knowsPrices() const;                // la spesa in dollari si sa solo con Anthropic e Opus 5.5
        bool isLocal() const;                    // Ollama sul computer: un'AI piccola, le si manda la versione corta
    };

    const juce::StringArray& formatNames(); // per il menu, nell'ordine di Format

    // Gli indirizzi pronti per il formato OpenAI, con la pagina dove si fa la chiave (Ollama non ne vuole)
    struct Preset
    {
        juce::String name, address, keysPage;
    };

    const std::vector<Preset>& openAiPresets();
    juce::String keysPageFor (const Service& service);

    // Una chiave per formato, ognuna nel suo file (permessi 600) in ~/.config/SolDaw
    juce::File keyFileFor (Format format);

    // Il servizio scelto (con la sua chiave) e salvarlo; indirizzo e modello si ricordano per ogni formato
    Service loadService (const juce::PropertySet& settings);
    Service loadService (const juce::PropertySet& settings, Format format);
    void saveService (juce::PropertySet& settings, const Service& service);

    // I modelli dalla risposta di .../models (Anthropic e OpenAI la danno uguale: data[].id)
    juce::StringArray parseModelList (const juce::String& json);

    constexpr auto apiUrl = "https://api.anthropic.com/v1/messages";
    constexpr auto apiVersion = "2026-10-21";
    constexpr auto fallbackBeta = "server-side-fallback-2026-07-01"; // se Opus 5.5 rifiuta, Anthropic riprova con un altro modello
    constexpr int maxTokens = 32000;

    // Una riga della chat da mostrare
    struct Bubble
    {
        bool fromFranco = false;
        juce::String text;
        bool isNote = false; // una proposta o una decisione, non un messaggio: si mostra piccola
    };

    class Conversation
    {
    public:
        // La storia salvata nel brano (JSON); vuota = conversazione nuova
        void restore (const juce::String& json);
        juce::String toJson() const;

        // La domanda di Franco (con la descrizione del brano, se è cambiata); dopo, aspetta la risposta
        void addQuestion (const juce::String& question, const juce::String& songDescription);

        // La risposta di Sol, com'è arrivata (role "assistant" e i suoi blocchi)
        void addAnswer (const juce::var& assistantMessage);

        // La decisione di Francesco su una proposta (strumento "proponi_note" di Sol). Va in fondo e parte con
        // la prossima domanda (o subito, per "Rifai"). Il testo comincia con Accettata, Rifiutata, Da rifare,
        // Non valida (con isError) o Lasciata: così la chat sa come mostrarla.
        void addToolResult (const juce::String& toolUseId, const juce::String& text, bool isError = false);

        // Gli usi degli strumenti nell'ultima risposta di Sol ancora senza decisione; il primo è la proposta
        struct ToolUse
        {
            juce::String id;
            juce::var input;
        };
        juce::StringArray openToolUses() const;
        std::optional<ToolUse> openProposal() const;

        // La domanda non ha avuto risposta (errore o rifiuto): si toglie, era l'ultima (le decisioni restano)
        void dropUnansweredQuestion();

        bool isWaitingForAnswer() const;
        bool isEmpty() const { return messages.isEmpty(); }
        const juce::Array<juce::var>& getMessages() const { return messages; }
        std::vector<Bubble> bubbles() const;

    private:
        juce::Array<juce::var> messages;
        juce::String lastDescription; // l'ultima "Cosa vede Sol" mandata
    };

    // Il corpo della richiesta: carattere e manuale in system (con il segno per ricordarli), la storia, e lo
    // strumento con cui Sol propone le note (se c'è)
    juce::var requestBody (const Conversation& conversation, const juce::String& character, const juce::String& manual,
                           const juce::var& tool = {});

    // Lo stesso per il servizio scelto: per il formato OpenAI la storia tradotta (system, user, assistant con
    // tool_calls, tool), per Claude a un altro indirizzo senza le cose solo di Anthropic (pensiero, cache, fallback)
    juce::var requestBody (const Service& service, const Conversation& conversation, const juce::String& character,
                           const juce::String& manual, const juce::var& tool = {});

    // Quanto costa una risposta, in dollari (prezzi di Opus 5.5: entrata 4, uscita 20, cache letta 0,20,
    // cache scritta 5 dollari per milione di token)
    struct Usage
    {
        int inputTokens = 0, outputTokens = 0, cacheReadTokens = 0, cacheWriteTokens = 0;
        double dollars() const;
    };

    // Legge la risposta che arriva a pezzi: una riga alla volta ("event: ...", "data: {...}", riga vuota)
    class StreamParser
    {
    public:
        explicit StreamParser (Format formatToRead = Format::anthropic) : format (formatToRead) {}
        void feedLine (const juce::String& line);

        std::function<void (const juce::String& textSoFar)> onText; // il testo di Sol finora (per mostrarlo man mano)

        bool isFinished() const { return finished; }
        juce::String getText() const;          // tutto il testo di Sol
        juce::var getMessage() const;          // il messaggio da mettere nella storia
        juce::String getStopReason() const { return stopReason; }
        const Usage& getUsage() const { return usage; }
        juce::String getError() const { return error; } // errore arrivato a metà (per esempio Anthropic sovraccarico)

    private:
        void handle (const juce::var& data);
        void handleOpenAi (const juce::var& data); // un pezzo nel formato OpenAI, rifatto come i blocchi di Anthropic
        void finishOpenAi ();                       // gli argomenti degli strumenti, ormai interi

        Format format;
        juce::Array<juce::var> blocks;
        std::vector<juce::String> partialJson; // per i blocchi che arrivano come JSON a pezzi
        juce::String stopReason, error;
        Usage usage;
        bool finished = false;
    };

    // Un errore spiegato a Franco, dal codice HTTP e dal testo del servizio (provider: "Anthropic", "OpenAI"...)
    juce::String explainError (int statusCode, const juce::String& responseBody, const juce::String& provider = "Anthropic");
}
