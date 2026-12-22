#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <functional>

// Il sidechain: un effetto (il Compressor) che si fa comandare dal suono di un altro canale (una traccia, un gruppo
// o un ritorno), preso in un punto: prima degli effetti, dopo gli effetti o dopo il fader. Il motore tiene da parte
// il suono dei canali che servono a qualcuno e lo passa alla catena; l'effetto lo riceve nei canali 2 e 3 del
// buffer (come i plugin con l'ingresso sidechain).
namespace Sidechain
{
    enum class Kind { none, track, group, returnTrack };
    enum class Tap { preEffects, postEffects, postFader };

    struct Request
    {
        Kind kind = Kind::none;
        int index = -1;   // il numero della traccia, o il gruppo (da 0), o il ritorno (da 0)
        Tap tap = Tap::postEffects;
    };

    // Chi si fa comandare (thread audio: request() legge solo valori atomici)
    class User
    {
    public:
        virtual ~User() = default;
        virtual Request request() const = 0;
    };

    // Chi dà il suono: il buffer del canale nel punto chiesto (nullptr se il canale non c'è)
    class Source
    {
    public:
        virtual ~Source() = default;
        virtual const juce::AudioBuffer<float>* find (const Request& request) const = 0;
    };

    // Un canale che può comandare, per la tendina "Audio from"
    struct Choice
    {
        Kind kind = Kind::none;
        int index = -1;
        juce::String name; // "Kick", "Group: Drum", "Return A: Reverb"
    };

    // La lista dei canali (la riempie chi conosce il motore, all'avvio). asking: l'effetto che chiede, il suo
    // canale non c'è (non si comanda da solo). Vuota nei test
    inline std::function<std::vector<Choice> (const void* asking)> listChoices;

    // --- Le note ---
    // Un effetto che suona (il Vocoder, il Resonator) chiede le note di una traccia MIDI: notesTrack() dà il numero della traccia,
    // thisTrackNotes (la traccia dove sta, se è MIDI) o noNotes. Il motore gliele passa nel processBlock
    constexpr int noNotes = -1, thisTrackNotes = -2;

    class NotesUser
    {
    public:
        virtual ~NotesUser() = default;
        virtual int notesTrack() const = 0; // thread audio: legge solo valori atomici
    };

    // Chi dà le note: quelle di questo blocco della traccia chiesta (nullptr se non c'è o non è MIDI)
    class NotesSource
    {
    public:
        virtual ~NotesSource() = default;
        virtual const juce::MidiBuffer* notesOf (int trackId) const = 0;
    };

    // Le tracce MIDI, per la tendina "Notes from" (la traccia dell'effetto, se è MIDI, ha index thisTrackNotes)
    inline std::function<std::vector<Choice> (const void* asking)> listNoteChoices;

    // Come si salva la sorgente nel brano: "track:5", "group:2", "return:0", "" (nessuna)
    inline juce::String toText (Kind kind, int index)
    {
        switch (kind)
        {
            case Kind::track:       return "track:" + juce::String (index);
            case Kind::group:       return "group:" + juce::String (index);
            case Kind::returnTrack: return "return:" + juce::String (index);
            case Kind::none:        break;
        }

        return {};
    }

    inline std::pair<Kind, int> fromText (const juce::String& text)
    {
        const auto index = text.fromFirstOccurrenceOf (":", false, false).getIntValue();

        if (text.startsWith ("track:"))  return { Kind::track, index };
        if (text.startsWith ("group:"))  return { Kind::group, index };
        if (text.startsWith ("return:")) return { Kind::returnTrack, index };
        return { Kind::none, -1 };
    }
}
