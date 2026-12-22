#pragma once

#include <juce_events/juce_events.h>
#include "SolChat.h"

// La domanda all'AI, via internet (HTTPS) al servizio scelto con la sua chiave, su un thread a parte: la finestra non si
// blocca mentre l'AI pensa. Il testo arriva man mano (onText), poi la risposta intera (onDone), tutti e due
// sul thread della finestra. "Ferma" interrompe. La rete passa da un Transport: quello vero usa juce::URL,
// i test ne usano uno finto che risponde da solo, così provare non costa niente.
class SolClient
{
public:
    struct Result
    {
        bool ok = false;           // la risposta è arrivata tutta
        juce::var message;         // il messaggio di Sol, per la storia
        juce::String text;         // il testo di Sol
        juce::String stopReason;   // "end_turn", "max_tokens", "refusal"...
        juce::String error;        // spiegato a Franco (vuoto se va tutto bene)
        bool stopped = false;      // l'ha fermato Franco
        SolChat::Usage usage;
    };

    // Manda il corpo con le intestazioni e passa una riga alla volta della risposta. Dà il codice HTTP
    // (0 = nessuna connessione); se non è 200, in errorBody c'è il testo dell'errore.
    using Transport = std::function<int (const juce::String& url, const juce::String& body, const juce::StringPairArray& headers,
                                         const std::function<void (const juce::String& line)>& onLine,
                                         const std::function<bool()>& shouldStop, juce::String& errorBody)>;

    static Transport internet();

    explicit SolClient (Transport transportToUse = internet());
    ~SolClient();

    void ask (const SolChat::Service& service, const juce::var& body,
              std::function<void (const juce::String& textSoFar)> onText, std::function<void (const Result&)> onDone);
    void stop();
    bool isBusy() const { return busy; }

    // Tutto il lavoro, senza thread (lo usa ask, e lo usano i test)
    static Result run (const Transport& transport, const SolChat::Service& service, const juce::var& body,
                       const std::function<void (const juce::String&)>& onText, const std::function<bool()>& shouldStop);

private:
    Transport transport;
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);
    std::shared_ptr<std::atomic<bool>> stopRequest;
    bool busy = false;
};
