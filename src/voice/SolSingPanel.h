#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "SolSing.h"

// La pagina SING di Sol Voice: LANGUAGE (English, Japanese, Chinese, Korean; le altre in More), SINGER (le voci
// DiffSinger di OpenUtau), MELODY (una clip MIDI del brano), LYRICS, la striscia con le note e le loro sillabe (un
// clic su una sillaba la cambia), VIBRATO, TONE, GENDER, BREATH, TENSION e SING: il progetto per OpenUtau, che si
// apre; quando lì premi Export → Wav il canto arriva da solo sulla traccia "Sol Sing". Tasto destro: tutti i comandi.
class SolSingPanel final : public juce::Component,
                           private juce::Timer
{
public:
    explicit SolSingPanel (juce::PropertiesFile& settings);
    ~SolSingPanel() override;

    std::function<void()> onShowSpeak;                                           // il chip SPEAK
    std::function<std::vector<SolSing::Melody>()> listMelodies;                   // le clip MIDI del brano
    std::function<void (const juce::File& wav, const SolSing::Melody& melody)> onSung; // il WAV sulla traccia

    // Le schede SPEAK e SING in alto (le disegnano tutte e due le pagine)
    static juce::Rectangle<int> tab (int index) { return { 150 + index * 82, 14, 76, 26 }; }
    static void paintTabs (juce::Graphics& g, bool singing);

    void paint (juce::Graphics& g) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent& event) override;
    void mouseMove (const juce::MouseEvent& event) override;

    void sing();
    void refreshMelodies();

private:
    juce::Rectangle<int> languageChip (int i) const { return { 110 + i * 94, 54, 88, 26 }; }
    juce::Rectangle<int> singerBox() const         { return { 110, 90, 250, 28 }; }
    juce::Rectangle<int> melodyBox() const         { return { 110, 124, 330, 28 }; }
    juce::Rectangle<int> rollArea() const          { return { 20, 222, 600, 118 }; }
    juce::Rectangle<int> singButton() const        { return { 480, 370, 140, 44 }; }

    void timerCallback() override;
    void updateLyrics();
    const SolSing::Language& language() const;
    const SolSing::Melody* melody() const;
    juce::String singerName() const;
    juce::String knobText (int i) const;
    int noteAt (juce::Point<int> point) const;
    juce::Rectangle<float> noteBox (int i) const;
    void editSyllable (int note);
    void showLanguageMenu();
    void showSingerMenu();
    void showMelodyMenu();
    void showMenu();
    void takeWav();
    void loadSettings();
    void saveSettings();
    void paintChip (juce::Graphics& g, juce::Rectangle<int> area, const juce::String& label, bool on) const;
    void paintBox (juce::Graphics& g, juce::Rectangle<int> area, const juce::String& label, bool hover) const;
    void paintRoll (juce::Graphics& g) const;

    juce::PropertiesFile& settings;
    juce::TextEditor lyricsEditor;
    std::array<juce::Slider, 5> knobs;
    std::unique_ptr<juce::FileChooser> chooser;

    int languageIndex = 0;
    juce::String singerId, melodyName;
    SolSing::Voice voice;
    std::vector<SolSing::Melody> melodies;
    std::map<int, juce::String> overrides; // le sillabe cambiate a mano (per nota)
    SolSing::Fit fitted;

    juce::File song, expected;
    SolSing::Melody sungMelody;
    juce::Time pressed;
    juce::int64 lastSize = -1;
    bool waiting = false;
    juce::String message;
    bool messageIsError = false;
    int hoverBox = -1, ticks = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SolSingPanel)
};
