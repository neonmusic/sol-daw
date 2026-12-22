#include "TrackerFx.h"

namespace TrackerFx
{
    namespace
    {
        constexpr double shortest = 1.0 / 256.0; // la nota più corta che si suona, in battiti
    }

    const std::vector<Group>& groups()
    {
        static const std::vector<Group> list {
            { "Notes (every instrument)", "RVC%A" },
            { "Drums and samples: this hit only", "BOYPFXQ" },
            { "Pitch (drums, samples and synths)", "UDGW" },
            { "Song", "T" }
        };
        return list;
    }

    const juce::String& noteCommands()
    {
        static const juce::String commands ("RVC%ABOYPFXQUDGW");
        return commands;
    }

    bool isNoteCommand (juce::juce_wchar letter)
    {
        return letter != 0 && noteCommands().containsChar (letter);
    }

    juce::juce_wchar normalise (juce::juce_wchar typed)
    {
        const auto upper = juce::CharacterFunctions::toUpperCase (typed);
        return isNoteCommand (upper) ? upper : 0;
    }

    int defaultValue (juce::juce_wchar command)
    {
        switch (command)
        {
            case 'R': return 4;
            case 'V': return 20;
            case 'C': return 50;
            case '%': return 50;
            case 'A': return 37;
            case 'B': return 0;
            case 'O': return 50;
            case 'U': return 12;
            case 'D': return 12;
            case 'Y': return 8;
            case 'P': return 20;
            case 'F': return 30;
            case 'X': return 50;
            case 'Q': return 4;
            case 'G': return 50;
            case 'W': return 46;
            case 'T': return 90;
            default:  return 0;
        }
    }

    juce::String text (juce::juce_wchar command, int value)
    {
        return juce::String::charToString (command) + juce::String (value).paddedLeft ('0', command == 'T' ? 3 : 2);
    }

    juce::String nameOf (juce::juce_wchar command)
    {
        switch (command)
        {
            case 'R': return "Repeat (retrigger)";
            case 'V': return "Volume fade";
            case 'C': return "Cut the note";
            case '%': return "Chance";
            case 'A': return "Arpeggio";
            case 'B': return "Backwards (reverse this hit)";
            case 'O': return "Offset (start from a point)";
            case 'U': return "Slide up";
            case 'D': return "Slide down";
            case 'Y': return "Rising roll";
            case 'P': return "Pan this hit";
            case 'F': return "Filter this hit";
            case 'X': return "Crush this hit";
            case 'Q': return "Gate (stutter)";
            case 'G': return "Glide from the note before";
            case 'W': return "Vibrato";
            case 'T': return "Song tempo from here";
            default:  return {};
        }
    }

    juce::String shortHelp (juce::juce_wchar command)
    {
        switch (command)
        {
            case 'R': return "4 hits inside the row";
            case 'V': return "goes slowly to volume 20 (00 silent, 99 full)";
            case 'C': return "stops at half the row";
            case '%': return "plays half of the times";
            case 'A': return "jumps quickly to +3 and +7 semitones";
            case 'B': return "this hit reversed";
            case 'O': return "starts from half of the sound";
            case 'Y': return "8 hits, each a semitone higher";
            case 'P': return "00 left, 50 centre, 99 right";
            case 'F': return "darker (99 = as it is)";
            case 'X': return "dirty, few bits (99 = very dirty)";
            case 'Q': return "on and off 4 times in the row";
            case 'U': return "goes up 12 semitones while it plays";
            case 'D': return "goes down 12 semitones while it plays";
            case 'G': return "from the note before, gets there at half";
            case 'W': return "vibrato: speed 4, depth 6";
            case 'T': return "from this row the song plays at 90 BPM";
            default:  return {};
        }
    }

    juce::String describe (juce::juce_wchar command, int value, const juce::String& what)
    {
        switch (command)
        {
            case 'R':
                return value <= 1 ? "Repeat: 1 hit, as if there were no command"
                                  : "Repeat: " + what + " plays " + juce::String (value) + " times inside this row";
            case 'V':
                return "Volume fade: while it plays, " + what + " goes slowly to volume " + juce::String (value) + " (00 silent, 99 full)";
            case 'C':
                return "Cut: " + what + " stops after " + juce::String (value) + "% of the row";
            case '%':
                return "Chance: " + what + " plays " + juce::String (value) + "% of the times (each loop picks again)";
            case 'A':
                return "Arpeggio: " + what + " jumps quickly between itself, +" + juce::String (value / 10) + " and +"
                       + juce::String (value % 10) + " semitones";
            case 'B':
                return "Backwards: " + what + " plays reversed (Sol Drum and Sol Sampler)";
            case 'O':
                return "Offset: " + what + " starts from " + juce::String (value) + "% of its sound (Sol Drum and Sol Sampler)";
            case 'U':
                return "Slide up: " + what + " goes up " + juce::String (value) + " semitones while it plays";
            case 'D':
                return "Slide down: " + what + " goes down " + juce::String (value) + " semitones while it plays";
            case 'Y':
                return "Rising roll: " + what + " plays " + juce::String (std::max (1, value)) + " times inside this row, each one a semitone higher";
            case 'P':
                return "Pan: " + what + (value < 45 ? " to the left" : value > 55 ? " to the right" : " in the centre") + " (00 left, 50 centre, 99 right)";
            case 'F':
                return "Filter: " + what + " gets darker (" + juce::String (value) + "; 00 very dark, 99 as it is)";
            case 'X':
                return "Crush: " + what + " gets dirty, few bits (" + juce::String (value) + "; 00 clean, 99 very dirty)";
            case 'Q':
                return "Gate: " + what + " switches on and off " + juce::String (value) + " times inside this row";
            case 'G':
                return "Glide: " + what + " starts from the note before in this column and gets there at " + juce::String (value) + "% of its length";
            case 'W':
                return "Vibrato: " + what + " wobbles, speed " + juce::String (value / 10) + ", depth " + juce::String (value % 10) + " (it comes in slowly)";
            case 'T':
                return "Tempo: from this row the song plays at " + juce::String (value) + " BPM (it's a point in the TEMPO lane)";
            default:
                return {};
        }
    }

    void play (const MidiNote& note, double limit, juce::uint32 seed, NoteList& out)
    {
        const auto row = std::max (shortest, note.fxRow);
        auto plain = note;
        plain.fx = 0;

        // La nota prima della colonna serve solo a G
        if (note.fx != 'G')
            plain.hit.bendFrom = 0.0f;

        switch (note.fx)
        {
            case 'R':
            {
                const auto hits = juce::jlimit (1, 99, note.fxValue);
                const auto slot = row / hits;

                for (int hit = 0; hit < hits; ++hit)
                {
                    auto copy = plain;
                    copy.start = note.start + hit * slot;

                    if (copy.start >= limit - 1.0e-9)
                        break;

                    // Colpi staccati; l'ultimo tiene la nota fin dove arrivava (un pad lungo resta lungo)
                    copy.length = std::max (shortest, slot * 0.5);

                    if (hit == hits - 1)
                        copy.length = std::max (copy.length, note.end() - copy.start);

                    copy.length = std::min (copy.length, limit - copy.start);
                    out.push_back (copy);
                }

                return;
            }

            case 'C':
                plain.length = std::max (shortest, std::min (note.length, row * juce::jlimit (0, 99, note.fxValue) / 100.0));
                out.push_back (plain);
                return;

            case '%':
                // Un numero da 0 a 99 sempre uguale per questa nota in questo giro (l'export e il bounce suonano uguale)
                seed ^= seed >> 16;
                seed *= 0x7feb352du;
                seed ^= seed >> 15;
                seed *= 0x846ca68bu;
                seed ^= seed >> 16;

                if ((int) (seed % 100u) < juce::jlimit (0, 99, note.fxValue))
                    out.push_back (plain);

                return;

            case 'A':
            {
                const std::array<int, 3> steps { 0, note.fxValue / 10, note.fxValue % 10 };
                const auto tick = row / 4.0; // quattro salti per riga
                auto index = 0;

                if (steps[1] == 0 && steps[2] == 0)
                {
                    out.push_back (plain);
                    return;
                }

                for (auto start = note.start; start < note.end() - 1.0e-9; start += tick, ++index)
                {
                    auto copy = plain;
                    copy.start = start;
                    copy.length = std::min (tick, note.end() - start);
                    copy.pitch = juce::jlimit (0, 127, note.pitch + steps[(size_t) (index % 3)]);
                    out.push_back (copy);
                }

                return;
            }

            case 'B': plain.hit.reverse = true; out.push_back (plain); return;
            case 'O': plain.hit.offset = juce::jlimit (0, 99, note.fxValue) / 100.0f; out.push_back (plain); return;
            case 'U': plain.hit.bendFrom = 0.0f; plain.hit.bendTo = (float) juce::jlimit (0, 48, note.fxValue); out.push_back (plain); return;
            case 'D': plain.hit.bendFrom = 0.0f; plain.hit.bendTo = -(float) juce::jlimit (0, 48, note.fxValue); out.push_back (plain); return;

            case 'G':
                // bendFrom l'ha già messo la timeline (la nota prima della colonna, meno questa); senza, niente glide
                plain.hit.bendTo = 0.0f;
                plain.hit.bendTime = std::max (0.01f, juce::jlimit (0, 99, note.fxValue) / 100.0f);
                out.push_back (plain);
                return;

            case 'W':
                plain.hit.bendFrom = plain.hit.bendTo = 0.0f;
                plain.hit.vibratoRate = std::max (0.5f, (note.fxValue / 10) * 0.5f);
                plain.hit.vibratoDepth = std::max (0.05f, (note.fxValue % 10) * 0.1f);
                out.push_back (plain);
                return;
            case 'P': plain.hit.panned = true; plain.hit.pan = juce::jlimit (0, 99, note.fxValue) / 99.0f * 2.0f - 1.0f; out.push_back (plain); return;
            case 'F': plain.hit.tone = juce::jlimit (0, 99, note.fxValue) / 99.0f; out.push_back (plain); return;
            case 'X': plain.hit.crush = juce::jlimit (0, 99, note.fxValue) / 99.0f; out.push_back (plain); return;

            case 'Q':
                plain.hit.gate = juce::jlimit (0, 99, note.fxValue);
                plain.hit.gateRow = row;
                out.push_back (plain);
                return;

            case 'Y':
            {
                // Come R, ma ogni colpo un semitono più su (con la rotella: in Sol Drum il tasto sceglie il pad)
                NoteList hits;
                auto repeat = plain;
                repeat.fx = 'R';
                repeat.fxValue = note.fxValue;
                play (repeat, limit, seed, hits);

                for (size_t i = 0; i < hits.size(); ++i)
                {
                    hits[i].hit.bendFrom = hits[i].hit.bendTo = (float) std::min ((int) i, 48);
                    out.push_back (hits[i]);
                }

                return;
            }

            case 'V':
                plain.endVelocity = juce::jlimit (0, 127, juce::roundToInt (juce::jlimit (0, 99, note.fxValue) * 127.0 / 99.0));
                out.push_back (plain);
                return;

            default:
                out.push_back (plain);
                return;
        }
    }
}
