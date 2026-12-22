#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include <deque>

class SolPadProcessor;

// I pezzi che si vedono di Sol Pad, come nell'anteprima approvata da Franco (15/12): il fondo con la nebbia viola in
// alto e il riflesso rosso in basso, i pannelli scuri con il titolo rosso che brilla, le manopole con il corpo lucido e
// l'arco rosso acceso, le caselle delle scelte, le luci di accensione, gli schermi viola con le scie (le forme della
// tabella, il quadrato BLEND, gli LFO), la tastiera nera con i diesis e bemolli rossi (le note che suonano in viola),
// le rotelle, il meter.
namespace PadLook
{
    inline const juce::Colour red        { 0xffff3b47 };
    inline const juce::Colour redDark    { 0xffd4202c };
    inline const juce::Colour redDeep    { 0xff5a1018 };
    inline const juce::Colour violet     { 0xffb48cff };
    inline const juce::Colour violetDark { 0xff7a3fd0 };
    inline const juce::Colour violetPale { 0xffe6d8ff };
    inline const juce::Colour text       { 0xffe8e4ee };
    inline const juce::Colour textDim    { 0xff8f86a0 };
    inline const juce::Colour line       { 0xff2c2534 };

    void paintBackground (juce::Graphics& g, juce::Rectangle<float> area);

    // Un pannello: il fondo sfumato, il bordo (viola se è quello scelto), il titolo rosso con la linea che sfuma
    void paintPanel (juce::Graphics& g, juce::Rectangle<float> area, const juce::String& title, bool selected = false);

    // Il fondo degli schermi: scuro, con un alone viola al centro
    void paintDisplay (juce::Graphics& g, juce::Rectangle<float> area);

    // Una linea che brilla: prima larga e trasparente, poi sottile e piena
    void strokeGlow (juce::Graphics& g, const juce::Path& path, juce::Colour colour, float width = 1.6f, float glow = 1.0f);

    // Imposta un parametro come se lo girasse la mano (si annulla, l'automazione lo vede)
    void setParameter (SolPadProcessor& pad, const juce::String& id, float value);
    float parameter (const SolPadProcessor& pad, const juce::String& id);

    // Le manopole: corpo scuro con il riflesso, l'arco rosso acceso, la tacca bianca
    class LookAndFeel final : public juce::LookAndFeel_V4
    {
    public:
        LookAndFeel();
        void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height, float position, float startAngle,
                               float endAngle, juce::Slider&) override;
        juce::Label* createSliderTextBox (juce::Slider&) override;
    };

    LookAndFeel& padLook();

    // Una manopola legata a un parametro, con il nome sotto (che diventa il valore mentre la giri). Doppio clic: torna al
    // valore di partenza; tasto destro: lo stesso, dal menu
    class Knob final : public juce::Component
    {
    public:
        Knob (SolPadProcessor& pad, const juce::String& parameterId, const juce::String& name, bool big = false);
        ~Knob() override;

        void resized() override;
        void mouseUp (const juce::MouseEvent&) override;

        juce::Slider& getSlider() { return slider; }

    private:
        void refreshLabel();

        juce::Slider slider;
        juce::Label label;
        juce::String name;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
        juce::RangedAudioParameter* parameter = nullptr;
    };

    // Una casella con la scelta di un parametro ("Poly", "LP 24 warm"): clic o tasto destro, il menu delle scelte
    class ChoiceBox final : public juce::Component,
                          public juce::SettableTooltipClient
    {
    public:
        ChoiceBox (SolPadProcessor& pad, const juce::String& parameterId, const juce::String& prefix = {});
        void paint (juce::Graphics& g) override;
        void mouseDown (const juce::MouseEvent&) override;

    private:
        juce::RangedAudioParameter* parameter = nullptr;
        std::unique_ptr<juce::ParameterAttachment> attachment;
        juce::String prefix;
        float current = 0.0f;
    };

    // Un pulsante acceso/spento legato a un parametro (HOLD, SYNC): rosso acceso o viola
    class Toggle final : public juce::Component,
                          public juce::SettableTooltipClient
    {
    public:
        Toggle (SolPadProcessor& pad, const juce::String& parameterId, const juce::String& label, bool violetWhenOn = false);
        void paint (juce::Graphics& g) override;
        void mouseDown (const juce::MouseEvent&) override;
        bool isOn() const { return on; }

    private:
        juce::RangedAudioParameter* parameter = nullptr;
        std::unique_ptr<juce::ParameterAttachment> attachment;
        juce::String text;
        bool violetOn, on = false;
    };

    // La luce di accensione (rossa accesa, grigia spenta), legata a un parametro acceso/spento
    class Led final : public juce::Component,
                          public juce::SettableTooltipClient
    {
    public:
        Led (SolPadProcessor& pad, const juce::String& parameterId);
        void paint (juce::Graphics& g) override;
        void mouseDown (const juce::MouseEvent&) override;
        bool isOn() const { return on; }

    private:
        juce::RangedAudioParameter* parameter = nullptr;
        std::unique_ptr<juce::ParameterAttachment> attachment;
        bool on = false;
    };

    void paintLed (juce::Graphics& g, juce::Rectangle<float> area, bool on);

    // La tastiera: tasti bianchi neri lucidi, diesis e bemolli rossi; le note che suonano (anche quelle di CHORD e
    // HOLD) si accendono di viola
    class Keyboard final : public juce::MidiKeyboardComponent
    {
    public:
        Keyboard (SolPadProcessor& pad);
        void resized() override;

    private:
        void drawWhiteNote (int midiNoteNumber, juce::Graphics& g, juce::Rectangle<float> area, bool isDown, bool isOver,
                            juce::Colour lineColour, juce::Colour textColour) override;
        void drawBlackNote (int midiNoteNumber, juce::Graphics& g, juce::Rectangle<float> area, bool isDown, bool isOver,
                            juce::Colour noteFillColour) override;
        void refreshLit();

        // La tastiera di JUCE ha già un suo Timer: il nostro è a parte
        struct Ticker final : public juce::Timer
        {
            std::function<void()> onTick;
            void timerCallback() override { onTick(); }
        };

        SolPadProcessor& pad;
        std::array<bool, 128> lit {};
        Ticker ticker;
    };

    // Le rotelle accanto alla tastiera: l'altezza (rossa, torna al centro da sola) e la modulazione (viola, apre il filtro)
    class Wheel final : public juce::Component,
                          public juce::SettableTooltipClient
    {
    public:
        Wheel (SolPadProcessor& pad, bool isPitch);
        void paint (juce::Graphics& g) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;

    private:
        SolPadProcessor& pad;
        bool pitch;
        float amount = 0.0f, startAmount = 0.0f;
    };

    // Lo schermo dello strato A: le forme della tabella una dietro l'altra, quella che suona davanti (luminosa), la
    // linea rossa dove è Position. Per gli altri strati: l'onda che esce adesso, con le scie
    class WaveDisplay final : public juce::Component,
                              private juce::Timer
    {
    public:
        explicit WaveDisplay (SolPadProcessor& pad);
        void setLayer (int newLayer) { layer = newLayer; repaint(); }
        void paint (juce::Graphics& g) override;

    private:
        void timerCallback() override;
        void paintTable (juce::Graphics& g, juce::Rectangle<float> area);
        void paintScope (juce::Graphics& g, juce::Rectangle<float> area);

        SolPadProcessor& pad;
        int layer = 0;
        float position = 0.0f;
        int frameNumber = 0;
        std::vector<float> scope, frame;
        std::deque<juce::Path> trails;
        bool live = false;
    };

    // Il quadrato BLEND: gli strati agli angoli, il punto che si trascina (con il suo giro e la scia)
    class BlendPad final : public juce::Component,
                           public juce::SettableTooltipClient,
                           private juce::Timer
    {
    public:
        explicit BlendPad (SolPadProcessor& pad);
        void paint (juce::Graphics& g) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;

    private:
        void timerCallback() override;
        juce::Rectangle<float> field() const;
        void moveTo (juce::Point<float> where);

        SolPadProcessor& pad;
        std::deque<juce::Point<float>> trail;
        bool dragging = false;
    };

    // Lo schermo di un LFO: la sua forma e il punto che ci scorre sopra
    class LfoDisplay final : public juce::Component,
                             private juce::Timer
    {
    public:
        LfoDisplay (SolPadProcessor& pad, int lfo);
        void paint (juce::Graphics& g) override;

    private:
        void timerCallback() override;
        SolPadProcessor& pad;
        int index;
    };

    // EVOLVE: la curva del viaggio sulle sue battute, con la linea rossa e il punto dove sei adesso
    class EvolveDisplay final : public juce::Component,
                                private juce::Timer
    {
    public:
        explicit EvolveDisplay (SolPadProcessor& pad);
        void paint (juce::Graphics& g) override;

    private:
        void timerCallback() override { repaint(); }
        SolPadProcessor& pad;
    };

    // Un pulsante a scelta (SIMPLE / EDIT, LFO 1-2 / EVOLVE): rosso quando è quello scelto
    class Chip final : public juce::Button
    {
    public:
        explicit Chip (const juce::String& label) : juce::Button (label) { setClickingTogglesState (false); }
        void paintButton (juce::Graphics& g, bool highlighted, bool down) override;
    };

    // Il meter dell'uscita (sinistra e destra)
    class Meter final : public juce::Component,
                        private juce::Timer
    {
    public:
        explicit Meter (SolPadProcessor& pad);
        void paint (juce::Graphics& g) override;

    private:
        void timerCallback() override;
        SolPadProcessor& pad;
        std::array<float, 2> shown {};
    };

    // GENERATE (pieno, dal rosso al viola) e MUTATE (scuro, con il bordo viola)
    class GlowButton final : public juce::Button
    {
    public:
        GlowButton (const juce::String& label, bool isFilled) : juce::Button (label), filled (isFilled) {}
        void paintButton (juce::Graphics& g, bool highlighted, bool down) override;

    private:
        bool filled;
    };

    // Un pulsante con la casella delle scelte (lo stile di GENERATE)
    class BoxButton final : public juce::Button
    {
    public:
        BoxButton() : juce::Button ({}) {}
        void paintButton (juce::Graphics& g, bool highlighted, bool down) override;
    };

    // Il logo piccolo (le barre del sole, dal rosso al viola)
    void paintLogo (juce::Graphics& g, juce::Rectangle<float> area);
}
