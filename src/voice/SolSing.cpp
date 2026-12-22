#include "SolSing.h"
#include "../ProjectFile.h"

namespace SolSing
{
namespace
{
    constexpr int ticksPerBeat = 480;

    bool isSmallKana (juce::juce_wchar c)
    {
        return juce::String (juce::CharPointer_UTF8 ("\xe3\x81\x81\xe3\x81\x83\xe3\x81\x85\xe3\x81\x87\xe3\x81\x89\xe3\x82\x83\xe3\x82\x85\xe3\x82\x87\xe3\x82\x8e"
                                                     "\xe3\x82\xa1\xe3\x82\xa3\xe3\x82\xa5\xe3\x82\xa7\xe3\x82\xa9\xe3\x83\xa3\xe3\x83\xa5\xe3\x83\xa7\xe3\x83\xae"))
            .containsChar (c); // ぁぃぅぇぉゃゅょゎ ァィゥェォャュョヮ
    }

    bool isSmallTsu (juce::juce_wchar c) { return c == 0x3063 || c == 0x30c3; } // っ ッ
    bool isLongMark (juce::juce_wchar c) { return c == 0x30fc; }                 // ー

    // Quello che separa le parole: spazi e punteggiatura (anche quella giapponese e cinese)
    bool isSeparator (juce::juce_wchar c)
    {
        if (juce::CharacterFunctions::isWhitespace (c))
            return true;

        if (c < 128)
            return ! juce::CharacterFunctions::isLetterOrDigit (c) && c != '\'';

        return juce::String (juce::CharPointer_UTF8 ("\xe2\x80\x9c\xe2\x80\x9d\xe2\x80\x98\xc2\xab\xc2\xbb\xe2\x80\x94\xe2\x80\x93\xe2\x80\xa6\xc2\xbf\xc2\xa1"
                                                     "\xe3\x80\x81\xe3\x80\x82\xef\xbc\x8c\xef\xbc\x81\xef\xbc\x9f\xe3\x80\x8c\xe3\x80\x8d\xe3\x80\x8e\xe3\x80\x8f\xe3\x83\xbb\xef\xbc\x9a\xef\xbc\x9b"))
            .containsChar (c); // “”‘«»—–…¿¡ 、。，！？「」『』・：；
    }

    juce::String yamlQuoted (const juce::String& text)
    {
        return "\"" + text.replace ("\\", "\\\\").replace ("\"", "\\\"") + "\"";
    }

    juce::String number (double value)
    {
        const auto rounded = std::round (value * 1000.0) / 1000.0;
        return std::abs (rounded - std::round (rounded)) < 1.0e-9 ? juce::String ((juce::int64) std::round (rounded)) : juce::String (rounded, 3);
    }
}

const juce::Array<Language>& languages()
{
    static const auto list = []
    {
        juce::Array<Language> all;

        for (const auto& [name, phonemizer, perCharacter] : std::initializer_list<std::tuple<const char*, const char*, bool>> {
                 { "English", "DiffSingerEnglishPhonemizer", false },
                 { "Japanese", "DiffSingerJapanesePhonemizer", true },
                 { "Chinese", "DiffSingerChinesePhonemizer", true },
                 { "Korean", "DiffSingerKoreanG2PPhonemizer", true },
                 { "Spanish", "DiffSingerSpanishPhonemizer", false },
                 { "French", "DiffSingerFrenchMillfeuillePhonemizer", false },
                 { "German", "DiffSingerGermanPhonemizer", false },
                 { "Portuguese", "DiffSingerPortuguesePhonemizer", false },
                 { "Russian", "DiffSingerRussianPhonemizer", false },
                 { "Ukrainian", "DiffSingerUkrainianPhonemizer", false },
                 { "Italian", "DiffSingerItalianPhonemizer", false } })
            all.add ({ name, phonemizer, perCharacter });

        return all;
    }();

    return list;
}

std::vector<Note> monophonic (std::vector<Note> notes)
{
    // Prima per tempo, a parità la più alta: se suonano insieme si canta quella
    std::sort (notes.begin(), notes.end(), [] (const Note& a, const Note& b)
    {
        return std::abs (a.beat - b.beat) > 1.0e-9 ? a.beat < b.beat : a.pitch > b.pitch;
    });

    std::vector<Note> line;

    for (const auto& note : notes)
        if (line.empty() || note.beat > line.back().beat + 1.0e-6)
            line.push_back (note);

    for (size_t i = 0; i + 1 < line.size(); ++i)
        line[i].length = std::min (line[i].length, line[i + 1].beat - line[i].beat);

    line.erase (std::remove_if (line.begin(), line.end(), [] (const Note& n) { return n.length < 1.0 / 64.0; }), line.end());
    return line;
}

juce::StringArray split (const juce::String& text, const Language& language)
{
    juce::StringArray pieces;
    juce::String word;

    const auto finishWord = [&pieces, &word]
    {
        if (word.isNotEmpty())
            pieces.add (word.toLowerCase());

        word.clear();
    };

    if (! language.perCharacter)
    {
        for (auto c : text)
        {
            if (isSeparator (c))
                finishWord();
            else
                word += c;
        }

        finishWord();
        return pieces;
    }

    // Un segno per nota; le lettere latine di fila (romaji, pinyin) fanno un pezzo solo
    auto pendingTsu = false;

    for (auto c : text)
    {
        const auto latin = c < 128 && juce::CharacterFunctions::isLetter (c);

        if (latin)
        {
            word += c;
            continue;
        }

        finishWord();

        if (isSeparator (c))
            continue;

        if (isSmallTsu (c))
        {
            pendingTsu = true;
            continue;
        }

        if (isLongMark (c))
        {
            pieces.add ("+");
            continue;
        }

        if (isSmallKana (c) && ! pieces.isEmpty() && pieces[pieces.size() - 1] != "+")
        {
            pieces.set (pieces.size() - 1, pieces[pieces.size() - 1] + juce::String::charToString (c));
            continue;
        }

        pieces.add ((pendingTsu ? juce::String::charToString (0x3063) : juce::String()) + juce::String::charToString (c));
        pendingTsu = false;
    }

    finishWord();
    return pieces;
}

int syllables (const juce::String& word)
{
    static const juce::String vowels (juce::CharPointer_UTF8 ("aeiouy\xc3\xa0\xc3\xa8\xc3\xa9\xc3\xac\xc3\xb2\xc3\xb9\xc3\xa1\xc3\xad\xc3\xb3\xc3\xba\xc3\xa2\xc3\xaa"
                                                              "\xc3\xae\xc3\xb4\xc3\xbb\xc3\xa4\xc3\xab\xc3\xaf\xc3\xb6\xc3\xbc\xc3\xa3\xc3\xb5\xc3\xa5\xc3\xa6\xc5\x93"
                                                              "\xd0\xb0\xd0\xb5\xd1\x91\xd0\xb8\xd0\xbe\xd1\x83\xd1\x8b\xd1\x8d\xd1\x8e\xd1\x8f\xd1\x96\xd1\x97\xd1\x94"));
    const auto lower = word.toLowerCase();
    auto count = 0;
    auto inVowel = false;

    for (auto c : lower)
    {
        const auto vowel = vowels.containsChar (c);

        if (vowel && ! inVowel)
            ++count;

        inVowel = vowel;
    }

    // La "e" muta alla fine (inglese: "time", "love"), ma non "le" ("little") né le parole di una sillaba
    if (count > 1 && lower.endsWithChar ('e') && ! lower.endsWith ("le") && ! lower.endsWith ("ee") && lower.containsOnly ("abcdefghijklmnopqrstuvwxyz'"))
        --count;

    return std::max (1, count);
}

Fit fit (const juce::StringArray& pieces, const Language& language, int numNotes)
{
    Fit result;

    if (numNotes <= 0)
    {
        result.left = pieces.size();
        return result;
    }

    if (pieces.isEmpty())
    {
        for (int i = 0; i < numNotes; ++i)
            result.lyrics.add ("a");

        return result;
    }

    const auto used = std::min (pieces.size(), numNotes);
    result.left = pieces.size() - used;
    auto extra = numNotes - used;
    std::vector<int> counts ((size_t) used, 1);

    // Le note in più: prima alle parole con più sillabe, poi l'ultima si allunga
    if (! language.perCharacter)
        for (int i = 0; i < used && extra > 0; ++i)
        {
            const auto more = std::min (syllables (pieces[i]) - 1, extra);
            counts[(size_t) i] += more;
            extra -= more;
        }

    counts.back() += extra;

    for (int i = 0; i < used; ++i)
    {
        result.lyrics.add (pieces[i]);

        for (int k = 1; k < counts[(size_t) i]; ++k)
            result.lyrics.add ("+");
    }

    return result;
}

juce::String ustx (const juce::String& name, const Melody& melody, const juce::StringArray& lyrics, const Language& language,
                   const juce::String& singerId, const Voice& voice)
{
    juce::String notes;
    auto end = 0;
    const auto& line = melody.notes;

    for (size_t i = 0; i < line.size(); ++i)
    {
        const auto& note = line[i];
        const auto position = juce::roundToInt ((leadBeats + note.beat) * ticksPerBeat);
        auto duration = std::max (15, juce::roundToInt (note.length * ticksPerBeat));

        if (i + 1 < line.size())
            duration = std::max (15, std::min (duration, juce::roundToInt ((leadBeats + line[i + 1].beat) * ticksPerBeat) - position));

        end = std::max (end, position + duration);
        const auto vibrato = voice.vibrato > 0.01f && note.length >= 0.75;
        const auto lyric = juce::isPositiveAndBelow ((int) i, lyrics.size()) ? lyrics[(int) i] : juce::String ("a");

        notes << "  - position: " << position << "\n"
              << "    duration: " << duration << "\n"
              << "    tone: " << juce::jlimit (0, 127, note.pitch) << "\n"
              << "    lyric: " << yamlQuoted (lyric) << "\n"
              << "    pitch:\n      data:\n      - {x: -25, y: 0, shape: io}\n      - {x: 25, y: 0, shape: io}\n      snap_first: true\n"
              << "    vibrato: {length: " << (vibrato ? 60 : 0) << ", period: 175, depth: " << juce::roundToInt (10.0f + 40.0f * voice.vibrato)
              << ", in: 10, out: 10, shift: 0, drift: 0, vol_link: 0}\n"
              << "    tuning: 0\n    phoneme_expressions: []\n    phoneme_overrides: []\n";
    }

    const auto partEnd = std::max (1920, (end + 1919) / 1920 * 1920);
    juce::String curves;

    const auto curve = [&curves, partEnd] (const char* abbr, int value)
    {
        if (value != 0)
            curves << "  - xs: [0, " << partEnd << "]\n    ys: [" << value << ", " << value << "]\n    abbr: " << abbr << "\n";
    };

    curve ("genc", juce::roundToInt (juce::jlimit (-100.0f, 100.0f, voice.gender)));
    curve ("brec", juce::roundToInt (juce::jlimit (0.0f, 1.0f, voice.breath) * 100.0f));
    curve ("tenc", juce::roundToInt (juce::jlimit (-100.0f, 100.0f, voice.tension)));
    curve ("shfc", juce::roundToInt (juce::jlimit (-7.0f, 7.0f, voice.tone) * 100.0f));

    juce::String text;
    text << "name: " << yamlQuoted (name) << "\n"
         << "comment: \"Made by Sol Voice SING\"\n"
         << "output_dir: Vocal\ncache_dir: UCache\nustx_version: '0.10'\nresolution: 480\n"
         << "bpm: " << number (melody.bpm) << "\nbeat_per_bar: 4\nbeat_unit: 4\n"
         << "time_signatures:\n- bar_position: 0\n  beat_per_bar: 4\n  beat_unit: 4\n"
         << "tempos:\n- position: 0\n  bpm: " << number (melody.bpm) << "\n"
         << "tracks:\n- singer: " << yamlQuoted (singerId) << "\n"
         << "  phonemizer: OpenUtau.Core.DiffSinger." << language.phonemizer << "\n"
         << "  renderer_settings:\n    renderer: DIFFSINGER\n"
         << "  track_name: Voice\n  track_color: Pink\n  mute: false\n  solo: false\n  volume: 0\n  pan: 0\n"
         << "voice_parts:\n- name: " << yamlQuoted (name) << "\n  comment: ''\n  track_no: 0\n  position: 0\n"
         << "  duration: " << partEnd << "\n"
         << "  notes:\n" << (line.empty() ? juce::String ("  []\n") : notes)
         << "  curves:" << (curves.isEmpty() ? juce::String (" []\n") : "\n" + curves)
         << "wave_parts: []\n";
    return text;
}

//==============================================================================

juce::File openUtauFolder()
{
    return juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile (".config/SolDaw/openutau");
}

juce::File launcher()      { return openUtauFolder().getChildFile ("OpenUtau.sh"); }
juce::File singersFolder() { return openUtauFolder().getChildFile ("data/OpenUtau/Singers"); }
juce::File prefsFile()     { return openUtauFolder().getChildFile ("data/OpenUtau/prefs.json"); }
juce::File songsFolder()   { return ProjectFile::defaultFolder().getChildFile ("Sol Voice").getChildFile ("Songs"); }

juce::File exportedWav (const juce::File& song)
{
    // "Export → Wav" di OpenUtau: la cartella Export accanto al progetto, "<progetto>_<traccia>.wav"
    return song.getParentDirectory().getChildFile ("Export").getChildFile (song.getFileNameWithoutExtension() + "_Voice.wav");
}

juce::Array<Singer> singers (const juce::File& folder)
{
    juce::Array<Singer> found;

    for (const auto& entry : juce::RangedDirectoryIterator (folder, false, "*", juce::File::findDirectories))
    {
        const auto yaml = entry.getFile().getChildFile ("character.yaml");

        if (! yaml.existsAsFile())
            continue;

        juce::StringArray lines;
        yaml.readLines (lines);
        juce::String name, type;

        for (const auto& line : lines)
        {
            if (line.startsWith ("name:"))
                name = line.fromFirstOccurrenceOf (":", false, false).trim().unquoted();

            if (line.startsWith ("singer_type:"))
                type = line.fromFirstOccurrenceOf (":", false, false).trim().unquoted();
        }

        if (type == "diffsinger")
            found.add ({ entry.getFile().getFileName(), name.isNotEmpty() ? name : entry.getFile().getFileName() });
    }

    std::sort (found.begin(), found.end(), [] (const Singer& a, const Singer& b) { return a.name.compareNatural (b.name) < 0; });
    return found;
}

bool addToRecent (const juce::File& prefs, const juce::File& song)
{
    auto text = prefs.loadFileAsString();

    if (text.startsWith (juce::String::charToString (0xfeff)))
        text = text.substring (1);

    auto parsed = text.isNotEmpty() ? juce::JSON::parse (text) : juce::var (new juce::DynamicObject());

    if (! parsed.isObject())
        return false; // un file che non capiamo non si tocca

    juce::Array<juce::var> recent;
    recent.add (song.getFullPathName());

    if (const auto* old = parsed.getProperty ("RecentFiles", {}).getArray())
        for (const auto& path : *old)
            if (path.toString() != song.getFullPathName() && recent.size() < 20)
                recent.add (path);

    parsed.getDynamicObject()->setProperty ("RecentFiles", recent);
    return prefs.getParentDirectory().createDirectory().wasOk() && prefs.replaceWithText (juce::JSON::toString (parsed));
}

bool isOpenUtauRunning()
{
    const auto program = openUtauFolder().getChildFile ("app/OpenUtau").getFullPathName();

    for (const auto& entry : juce::RangedDirectoryIterator (juce::File ("/proc"), false, "*", juce::File::findDirectories))
    {
        if (! entry.getFile().getFileName().containsOnly ("0123456789"))
            continue;

        juce::MemoryBlock commandLine;

        if (entry.getFile().getChildFile ("cmdline").loadFileAsData (commandLine) && commandLine.getSize() > 0)
            if (juce::String::fromUTF8 ((const char*) commandLine.getData(), (int) strnlen ((const char*) commandLine.getData(), commandLine.getSize())) == program)
                return true;
    }

    return false;
}

bool openOpenUtau()
{
    return launcher().existsAsFile() && launcher().startAsProcess();
}
}
