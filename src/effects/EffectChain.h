#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "Sidechain.h"

// Una catena di effetti (di una traccia, di un gruppo o di un ritorno): il suono passa negli effetti in ordine.
// La finestra la cambia; il thread audio usa una copia che non cambia mai, sostituita a ogni modifica (come le
// note). Ogni effetto ha un numero che non cambia (l'automazione lo usa: "fx<numero>:parametro").
class EffectChain
{
public:
    struct Slot
    {
        int id = 0;
        juce::String type; // "utility", "eq"... (Effects::create)
        std::shared_ptr<juce::AudioProcessor> processor;
        std::atomic<bool> on { true };
        Sidechain::User* sidechain = nullptr; // l'effetto si fa comandare da un altro canale (il Compressor)
        Sidechain::NotesUser* notes = nullptr; // l'effetto suona con le note di una traccia MIDI (il Vocoder, il Resonator)
    };

    using SlotList = std::vector<std::shared_ptr<Slot>>;

    // Il tempo del brano per gli effetti che lo chiedono (il Pre-delay a tempo del Reverb, i plugin): lo mette il
    // motore, vale per tutte le catene
    static inline juce::AudioPlayHead* playHead = nullptr;

    // --- Thread della finestra ---
    const SlotList& getSlots() const { return slots; }
    Slot* find (int id) const;

    // Un effetto nuovo, già pronto a suonare (in fondo, o al posto position); nullptr se il tipo non esiste.
    // id: quello salvato nel brano (-1: uno nuovo)
    Slot* add (const juce::String& type, int position = -1, int id = -1);
    void remove (int id);
    void move (int id, int position);
    void clear();
    bool isEmpty() const { return slots.empty(); }

    void prepare (double sampleRate, int blockSize); // anche gli effetti che arriveranno
    void reset();                                    // code e memorie a zero (prima di un'esportazione)

    // --- Thread audio ---
    // source: dove gli effetti con il sidechain trovano il suono del canale che li comanda; notes: dove gli effetti
    // che suonano trovano le note della traccia MIDI che chiedono; ownNotes: le note della traccia della catena (se è MIDI)
    void process (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& noMidi, const Sidechain::Source* source = nullptr,
                  const Sidechain::NotesSource* notes = nullptr, const juce::MidiBuffer* ownNotes = nullptr) const;

    // Il ritardo della catena: la somma di quello degli effetti accesi (il Limiter, il Lookahead del Gate...)
    int latencySamples() const
    {
        const auto list = std::atomic_load (&published);
        auto total = 0;

        for (const auto& slot : *list)
            if (slot->on.load())
                total += std::max (0, slot->processor->getLatencySamples());

        return total;
    }

    // Le richieste di sidechain degli effetti accesi (il motore tiene da parte quei suoni)
    template <typename Callback>
    void forEachRequest (Callback&& callback) const
    {
        const auto list = std::atomic_load (&published);

        for (const auto& slot : *list)
            if (slot->sidechain != nullptr && slot->on.load())
                if (const auto request = slot->sidechain->request(); request.kind != Sidechain::Kind::none)
                    callback (request);
    }

private:
    void publish();

    SlotList slots;
    std::shared_ptr<const SlotList> published = std::make_shared<const SlotList>();
    std::vector<std::shared_ptr<const SlotList>> retired;
    double currentSampleRate = 44100.0;
    int currentBlockSize = 512;
    mutable juce::MidiBuffer noteScratch; // le note passate all'effetto (una copia: l'effetto non tocca quelle della traccia)
};
