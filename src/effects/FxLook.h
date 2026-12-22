#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

// Lo stile degli effetti di Sol DAW (quello che Franco ha scelto da un'immagine): fondo scuro, rosso acceso, angoli
// tagliati (niente tondi), manopole con l'arco del valore che brilla, sfumature e bagliori.
namespace FxLook
{
    inline const juce::Colour background { 0xff0c0d10 };
    inline const juce::Colour panel { 0xff14161a };
    inline const juce::Colour well { 0xff08090b };   // dentro i grafici
    inline const juce::Colour edge { 0xff2a2d33 };
    inline const juce::Colour redEdge { 0xff4a1216 };
    inline const juce::Colour red { 0xffff3b45 };
    inline const juce::Colour text { 0xffd9dbe0 };
    inline const juce::Colour dim { 0xff7c818b };

    // Un rettangolo con gli angoli in alto a sinistra e in basso a destra tagliati
    juce::Path chamfered (juce::Rectangle<float> area, float cut);

    // Il fondo di un pannello: scuro, bordo rosso scuro, angoli tagliati
    void paintPanel (juce::Graphics& g, juce::Rectangle<float> area, juce::Colour accent = red);

    // Una linea che brilla: prima l'alone largo e trasparente, poi la linea
    void strokeGlowing (juce::Graphics& g, const juce::Path& path, juce::Colour colour, float thickness);

    // I colori delle cose che si muovono col suono (spettri, meter, riduzione)
    inline const juce::Colour violet { 0xffb07cff };
    inline const juce::Colour violetLight { 0xffc9a6ff };
    inline const juce::Colour violetDark { 0xff6b4bd6 };
    inline const juce::Colour magenta { 0xffe07cff };

    // Un riquadro scuro dentro il pannello (grafici, curve)
    void paintWell (juce::Graphics& g, juce::Rectangle<float> area);

    // Un testo piccolo (le scale, i titoli dei riquadri)
    void smallText (juce::Graphics& g, const juce::String& text, juce::Rectangle<float> area,
                    juce::Justification justification = juce::Justification::centredLeft, juce::Colour colour = dim);

    // I meter IN e OUT: due barre da viola a magenta, rosse vicino al massimo, la scala da +6 a -60 dB e una
    // freccetta (che il pannello fa trascinare) con il suo valore. La scala sta dalla parte opposta alla freccetta.
    namespace Meter
    {
        constexpr float top = 6.0f, bottom = -60.0f;

        juce::Rectangle<float> bars (juce::Rectangle<int> meter, bool arrowOnRight);
        float yFor (juce::Rectangle<float> bars, float db);
        float dbFor (juce::Rectangle<float> bars, float y);

        // Il rettangolo dove si prende la freccetta col mouse
        juce::Rectangle<float> grip (juce::Rectangle<int> meter, bool arrowOnRight, float arrowDb);

        void paint (juce::Graphics& g, juce::Rectangle<int> meter, const juce::String& title, float left, float right,
                    float arrowDb, bool arrowOnRight, bool arrowActive, bool showArrow = true);

        // Il valore preciso accanto alla freccetta, mentre la trascini
        void paintDragLabel (juce::Graphics& g, juce::Rectangle<int> meter, bool arrowOnRight, float arrowDb, const juce::String& text);
    }

    // Le manopole e i pulsanti degli effetti
    class LookAndFeel final : public juce::LookAndFeel_V4
    {
    public:
        LookAndFeel();

        void drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height, float position,
                               float startAngle, float endAngle, juce::Slider& slider) override;
        void drawButtonBackground (juce::Graphics& g, juce::Button& button, const juce::Colour& background,
                                   bool highlighted, bool down) override;
        void drawButtonText (juce::Graphics& g, juce::TextButton& button, bool highlighted, bool down) override;
        void drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height, float position, float minPosition,
                               float maxPosition, juce::Slider::SliderStyle style, juce::Slider& slider) override;
    };

    LookAndFeel& look(); // uno solo per tutti gli effetti

    // Una manopola con il nome sopra e il valore sotto, legata a un parametro (doppio clic: torna al valore iniziale)
    class Knob final : public juce::Component,
                       public juce::SettableTooltipClient
    {
    public:
        Knob (juce::AudioProcessorValueTreeState& state, const juce::String& parameterId, const juce::String& title,
              juce::Colour accent = red);

        void paint (juce::Graphics& g) override;
        void resized() override;

    private:
        juce::Slider slider { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox };
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
        juce::RangedAudioParameter* parameter = nullptr;
        juce::String title;
        juce::Colour accent;
    };

    // Un valore in una casella scura (per esempio "below 250 Hz"): si trascina su e giù; doppio clic: il valore iniziale
    class ValueBox final : public juce::Component,
                           public juce::SettableTooltipClient
    {
    public:
        ValueBox (juce::AudioProcessorValueTreeState& state, const juce::String& parameterId, const juce::String& prefix = {});

        void paint (juce::Graphics& g) override;
        void resized() override;

    private:
        juce::Slider slider { juce::Slider::LinearBarVertical, juce::Slider::NoTextBox };
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
        juce::RangedAudioParameter* parameter = nullptr;
        juce::String prefix;
    };

    // Un pulsante acceso/spento legato a un parametro (rosso quando è acceso)
    class Toggle final : public juce::TextButton
    {
    public:
        Toggle (juce::AudioProcessorValueTreeState& state, const juce::String& parameterId, const juce::String& text);

    private:
        std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> attachment;
    };
}
