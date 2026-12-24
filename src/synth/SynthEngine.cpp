#include "SynthEngine.h"
#include "../SolColours.h"
#include "../drum/DrumWavetables.h"
#include "../LibraryPanel.h"
#include "../SynthPresets.h"
#include "SynthLibrary.h"
#include "SynthRender.h"
#include <complex>
#include <numeric>

namespace
{
    const juce::Colour scopeBackground { 0xff050507 };
    const juce::Colour curveColour { 0xffff9a9e };
    const juce::Colour light { 0xffe9dcff };

    // Le curve dentro i moduli: si ridisegnano solo quando cambia quello che mostrano
    class Curve : public juce::Component
    {
    public:
        virtual juce::String signature() const = 0;
    };

    void paintCurveBackground (juce::Graphics& g, juce::Rectangle<float> area)
    {
        g.setColour (scopeBackground);
        g.fillRect (area);
        g.setColour (juce::Colour (0xff14161a));

        for (int i = 1; i < 6; ++i)
            g.drawVerticalLine ((int) (area.getX() + area.getWidth() * (float) i / 6.0f), area.getY(), area.getBottom());
    }

    void strokeGlowing (juce::Graphics& g, const juce::Path& path, juce::Colour colour)
    {
        g.setColour (colour.withAlpha (0.25f));
        g.strokePath (path, juce::PathStrokeType (4.0f));
        g.setColour (colour);
        g.strokePath (path, juce::PathStrokeType (1.3f));
    }

    // La curva del filtro: quanto passa a ogni frequenza (da 20 Hz a 20 kHz); tratteggiata, dove la porta l'inviluppo
    class FilterCurve final : public Curve
    {
    public:
        explicit FilterCurve (SolSynthProcessor& synthToShow) : synth (synthToShow) {}

        juce::String signature() const override
        {
            juce::String text;

            for (const auto* id : { "filterType", "cutoff", "resonance", "filterEnv" })
                text << SynthLook::parameter (synth, id) << " ";

            return text;
        }

        void paint (juce::Graphics& g) override
        {
            const auto area = getLocalBounds().toFloat();
            paintCurveBackground (g, area);
            const auto type = juce::roundToInt (SynthLook::parameter (synth, "filterType"));

            if (type == 0)
            {
                g.setColour (SolColours::textDim);
                g.setFont (juce::FontOptions (11.0f));
                g.drawText ("open: no filter", area, juce::Justification::centred, false);
                return;
            }

            const auto cutoff = (double) SynthLook::parameter (synth, "cutoff");
            const auto resonance = (double) SynthLook::parameter (synth, "resonance");
            const auto env = (double) SynthLook::parameter (synth, "filterEnv");

            if (std::abs (env) > 0.01)
            {
                const auto moved = pathFor (type, juce::jlimit (20.0, 20000.0, cutoff * std::pow (2.0, env * 7.0)), resonance, area);
                juce::Path dashed;
                const float pattern[] { 4.0f, 3.0f };
                juce::PathStrokeType (1.0f).createDashedStroke (dashed, moved, pattern, 2);
                g.setColour (SolColours::violet.withAlpha (0.7f));
                g.fillPath (dashed);
            }

            strokeGlowing (g, pathFor (type, cutoff, resonance, area), light);
        }

    private:
        static juce::Path pathFor (int type, double cutoff, double resonance, juce::Rectangle<float> area)
        {
            const auto q = 0.707 + 14.0 * resonance * resonance;
            juce::Path path;

            for (int x = 0; x <= (int) area.getWidth(); x += 2)
            {
                const auto frequency = 20.0 * std::pow (1000.0, x / (double) area.getWidth());
                const auto w = frequency / cutoff;

                auto stage = [w] (double stageQ, int kind)
                {
                    const std::complex<double> s (0.0, w);
                    const auto denominator = s * s + s / stageQ + 1.0;
                    const auto numerator = kind == 3 ? s * s : kind == 4 ? s / stageQ : std::complex<double> (1.0, 0.0);
                    return std::abs (numerator / denominator);
                };

                const auto gain = type == 1 ? stage (0.541, 2) * stage (q, 2) : stage (q, type);
                const auto decibels = juce::jlimit (-40.0, 24.0, 20.0 * std::log10 (std::max (1.0e-6, gain)));
                const juce::Point<float> point (area.getX() + (float) x, area.getY() + area.getHeight() * (float) ((24.0 - decibels) / 64.0));
                x == 0 ? path.startNewSubPath (point) : path.lineTo (point);
            }

            return path;
        }

        SolSynthProcessor& synth;
    };

    // Un inviluppo disegnato: sale (Attack), scende (Decay), resta (Sustain), si chiude (Release)
    class EnvelopeCurve final : public Curve
    {
    public:
        EnvelopeCurve (SolSynthProcessor& synthToShow, juce::StringArray parameterIds) : synth (synthToShow), ids (std::move (parameterIds)) {}

        juce::String signature() const override
        {
            juce::String text;

            for (const auto& id : ids)
                text << SynthLook::parameter (synth, id) << " ";

            return text;
        }

        void paint (juce::Graphics& g) override
        {
            const auto area = getLocalBounds().toFloat();
            paintCurveBackground (g, area);

            // I tempi con la radice: anche quelli brevi si vedono
            const auto attack = std::sqrt (SynthLook::parameter (synth, ids[0]));
            const auto decay = std::sqrt (SynthLook::parameter (synth, ids[1]));
            const auto sustain = SynthLook::parameter (synth, ids[2]);
            const auto release = std::sqrt (SynthLook::parameter (synth, ids[3]));
            const auto hold = 0.6f;
            const auto total = attack + decay + hold + release;
            const auto inner = area.reduced (4.0f, 5.0f);
            auto x = [&] (float t) { return inner.getX() + inner.getWidth() * t / total; };
            auto y = [&] (float level) { return inner.getBottom() - inner.getHeight() * level; };

            // In curva, come suonano: l'Attack sale deciso, Decay e Release scendono come un condensatore
            juce::Path path;
            path.startNewSubPath (x (0.0f), y (0.0f));

            for (int i = 1; i <= 24; ++i)
            {
                const auto f = (float) i / 24.0f;
                path.lineTo (x (attack * f), y (std::min (1.0f, 1.3f * (1.0f - std::exp (-1.466f * f)))));
            }

            for (int i = 1; i <= 24; ++i)
            {
                const auto f = (float) i / 24.0f;
                path.lineTo (x (attack + decay * f), y (sustain + (1.0f - sustain) * std::exp (-3.0f * f)));
            }

            path.lineTo (x (attack + decay + hold), y (sustain));

            for (int i = 1; i <= 24; ++i)
            {
                const auto f = (float) i / 24.0f;
                path.lineTo (x (attack + decay + hold + release * f), y (sustain * std::exp (-3.0f * f) * (1.0f - f * f * f)));
            }

            auto filled = path;
            filled.lineTo (x (0.0f), y (0.0f));
            filled.closeSubPath();
            g.setGradientFill (juce::ColourGradient (curveColour.withAlpha (0.25f), 0.0f, inner.getY(), curveColour.withAlpha (0.0f), 0.0f, inner.getBottom(), false));
            g.fillPath (filled);
            strokeGlowing (g, path, curveColour);
        }

    private:
        SolSynthProcessor& synth;
        juce::StringArray ids;
    };

    // Il bersaglio di una modulazione: "→ Cutoff ▾", un clic apre il menu
    class TargetButton final : public juce::Component
    {
    public:
        TargetButton (SolSynthProcessor& synthToEdit, juce::String parameterId) : synth (synthToEdit), id (std::move (parameterId))
        {
            button.setWantsKeyboardFocus (false);
            button.setTooltip ("What this modulation moves");
            button.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff0b0c0f));
            button.setColour (juce::TextButton::textColourOffId, juce::Colour (0xffe0d0ff));
            button.onClick = [this]
            {
                juce::PopupMenu menu;
                const auto& names = SolSynthProcessor::targetNames();
                const auto chosen = juce::roundToInt (SynthLook::parameter (synth, id));

                for (int i = 0; i < names.size(); ++i)
                    menu.addItem (i + 1, names[i], true, i == chosen);

                const juce::Component::SafePointer<TargetButton> safeThis (this); // fuori dalla cattura: Visual Studio non capisce "this" dentro una lambda in una lambda
                menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&button),
                                    [safeThis] (int result)
                {
                    if (safeThis != nullptr && result > 0)
                    {
                        SynthLook::setParameter (safeThis->synth, safeThis->id, (float) (result - 1));
                        safeThis->update();
                    }
                });
            };
            addAndMakeVisible (button);
            update();
        }

        void update()
        {
            const auto text = juce::String::fromUTF8 ("\xe2\x86\x92 ") + SolSynthProcessor::targetNames()[juce::roundToInt (SynthLook::parameter (synth, id))]
                              + juce::String::fromUTF8 (" \xe2\x96\xbe");

            if (text != button.getButtonText())
                button.setButtonText (text);
        }

        void resized() override { button.setBounds (getLocalBounds().reduced (0, 3)); }

    private:
        SolSynthProcessor& synth;
        juce::String id;
        juce::TextButton button;
    };

    // La curva di una modulazione nei primi due secondi della nota (LFO, con il suo Delay) o nei primi tre (MOD ENV)
    class ModCurve final : public Curve
    {
    public:
        ModCurve (SolSynthProcessor& synthToShow, juce::String parameterPrefix, bool isEnvelope)
            : synth (synthToShow), prefix (std::move (parameterPrefix)), envelope (isEnvelope) {}

        juce::String signature() const override
        {
            juce::String text;

            for (const auto* what : { "On", "Shape", "Sync", "Rate", "Division", "Delay", "Amount", "Attack", "Decay" })
                if (synth.parameters.getRawParameterValue (prefix + what) != nullptr)
                    text << SynthLook::parameter (synth, prefix + what) << " ";

            return text + juce::String (synth.currentSettings().bpm);
        }

        void paint (juce::Graphics& g) override
        {
            const auto area = getLocalBounds().toFloat();
            paintCurveBackground (g, area);
            g.setColour (juce::Colour (0xff1a1d22));
            g.drawHorizontalLine ((int) area.getCentreY(), area.getX(), area.getRight());

            const auto settings = synth.currentSettings();
            const auto on = SynthLook::parameter (synth, prefix + "On") >= 0.5f;
            const auto seconds = envelope ? 3.0 : 2.0;
            const auto inner = area.reduced (2.0f, 4.0f);
            juce::Path path;

            for (int x = 0; x <= (int) inner.getWidth(); ++x)
            {
                const auto t = seconds * x / inner.getWidth();
                auto value = 0.0f;

                if (envelope)
                {
                    const auto& env = settings.modEnv;
                    const auto level = t < env.attack ? t / std::max (0.0005f, env.attack)
                                                      : std::pow (0.01, (t - env.attack) / std::max (0.001f, env.decay));
                    value = (float) level * env.amount;
                }
                else
                {
                    const auto& lfo = settings.lfos[prefix.endsWith ("1") ? 0 : 1];
                    const auto hz = lfo.sync ? settings.bpm / 60.0 / std::max (0.03125, lfo.beats) : (double) lfo.rate;
                    const auto cycles = t * hz;
                    const auto p = cycles - std::floor (cycles);
                    const auto fade = lfo.delay > 0.001f ? (float) std::min (1.0, t / lfo.delay) : 1.0f;

                    switch (lfo.shape)
                    {
                        case 1:  value = (float) (p < 0.25 ? 4.0 * p : p < 0.75 ? 2.0 - 4.0 * p : 4.0 * p - 4.0); break;
                        case 2:  value = (float) (2.0 * p - 1.0); break;
                        case 3:  value = p < 0.5 ? 1.0f : -1.0f; break;
                        case 4:  value = juce::Random ((juce::int64) std::floor (cycles) * 7919 + 17).nextFloat() * 2.0f - 1.0f; break;
                        default: value = (float) std::sin (juce::MathConstants<double>::twoPi * p); break;
                    }

                    value *= lfo.amount * fade;
                }

                const juce::Point<float> point (inner.getX() + (float) x, inner.getCentreY() - juce::jlimit (-1.0f, 1.0f, value) * inner.getHeight() * 0.48f);
                x == 0 ? path.startNewSubPath (point) : path.lineTo (point);
            }

            g.setColour (SolColours::violet.withAlpha (on ? 0.3f : 0.1f));
            g.strokePath (path, juce::PathStrokeType (4.0f));
            g.setColour (light.withAlpha (on ? 1.0f : 0.35f));
            g.strokePath (path, juce::PathStrokeType (1.3f));
        }

    private:
        SolSynthProcessor& synth;
        juce::String prefix;
        bool envelope;
    };

    // Le curve di FX e LAB: una linea con l'alone, spenta quando il modulo è spento
    void strokeModule (juce::Graphics& g, const juce::Path& path, juce::Colour colour, bool on)
    {
        g.setColour (colour.withAlpha (on ? 0.3f : 0.1f));
        g.strokePath (path, juce::PathStrokeType (4.0f));
        g.setColour (colour.withAlpha (on ? 1.0f : 0.35f));
        g.strokePath (path, juce::PathStrokeType (1.3f));
    }

    void cornerText (juce::Graphics& g, juce::Rectangle<float> area, const juce::String& text, bool on)
    {
        g.setColour ((on ? light : SolColours::textDim).withAlpha (0.85f));
        g.setFont (juce::FontOptions (10.0f, juce::Font::bold).withKerningFactor (0.1f));
        g.drawText (text, area.reduced (5.0f, 3.0f), juce::Justification::topRight, false);
    }

    // Una curva che si ridisegna quando cambiano i parametri che legge
    class ParameterCurve : public Curve
    {
    public:
        ParameterCurve (SolSynthProcessor& synthToShow, juce::StringArray parameterIds, juce::String onParameter)
            : synth (synthToShow), ids (std::move (parameterIds)), onId (std::move (onParameter)) {}

        juce::String signature() const override
        {
            juce::String text;

            for (const auto& id : ids)
                text << SynthLook::parameter (synth, id) << " ";

            return text + juce::String (synth.currentSettings().bpm) + (isOn() ? "1" : "0");
        }

    protected:
        bool isOn() const { return SynthLook::parameter (synth, onId) >= 0.5f; }
        float get (const char* id) const { return SynthLook::parameter (synth, id); }

        SolSynthProcessor& synth;
        juce::StringArray ids;
        juce::String onId;
    };

    // CHORUS: quanto è ritardata la copia nei due secondi (sinistra chiara, destra viola: vanno al contrario)
    class ChorusCurve final : public ParameterCurve
    {
    public:
        explicit ChorusCurve (SolSynthProcessor& s) : ParameterCurve (s, { "chorusMode", "chorusRate", "chorusDepth" }, "chorusOn") {}

        void paint (juce::Graphics& g) override
        {
            const auto area = getLocalBounds().toFloat();
            paintCurveBackground (g, area);
            const auto fx = synth.fxSettings();
            static constexpr std::array<float, 4> rateScale { 1.0f, 1.6f, 1.0f, 0.8f };
            const auto mode = (size_t) juce::jlimit (0, 3, fx.chorusMode);
            const auto inner = area.reduced (3.0f, 6.0f);
            juce::Path left, right;

            for (int x = 0; x <= (int) inner.getWidth(); ++x)
            {
                const auto t = 2.0 * x / inner.getWidth();
                const auto p = t * fx.chorusRate * rateScale[mode];
                const auto f = p - std::floor (p);
                const auto triangle = (float) (f < 0.5 ? 4.0 * f - 1.0 : 3.0 - 4.0 * f);
                float l = triangle, r = -triangle;

                if (mode == 2)
                {
                    l = 0.6f * triangle + 0.4f * (float) std::sin (juce::MathConstants<double>::twoPi * p * 5.7);
                    r = -l;
                }
                else if (mode == 3)
                {
                    l = (float) std::sin (juce::MathConstants<double>::twoPi * p);
                    r = (float) std::cos (juce::MathConstants<double>::twoPi * p);
                }

                const auto depth = (0.25f + 0.75f * fx.chorusDepth) * inner.getHeight() * 0.45f;
                const auto px = inner.getX() + (float) x;
                x == 0 ? left.startNewSubPath (px, inner.getCentreY() - l * depth) : left.lineTo (px, inner.getCentreY() - l * depth);
                x == 0 ? right.startNewSubPath (px, inner.getCentreY() - r * depth) : right.lineTo (px, inner.getCentreY() - r * depth);
            }

            strokeModule (g, right, SolColours::violet, isOn());
            strokeModule (g, left, light, isOn());
            cornerText (g, area, juce::StringArray { "I", "II", "I+II", "WIDE" }[(int) mode], isOn());
        }
    };

    // DELAY: le ripetizioni, sempre più piccole (ping-pong: sopra la sinistra, sotto la destra) e il tempo
    class DelayCurve final : public ParameterCurve
    {
    public:
        explicit DelayCurve (SolSynthProcessor& s)
            : ParameterCurve (s, { "delaySync", "delayDivision", "delayTime", "delayFeedback", "delayPingPong", "delayMix" }, "delayOn") {}

        void paint (juce::Graphics& g) override
        {
            const auto area = getLocalBounds().toFloat();
            paintCurveBackground (g, area);
            const auto fx = synth.fxSettings();
            const auto inner = area.reduced (8.0f, 5.0f);
            const auto middle = inner.getCentreY(), half = inner.getHeight() * 0.48f;
            g.setColour (juce::Colour (0xff1a1d22));
            g.drawHorizontalLine ((int) middle, inner.getX(), inner.getRight());

            // Il colpo, poi otto ripetizioni
            for (int k = 0; k <= 8; ++k)
            {
                const auto x = inner.getX() + inner.getWidth() * (float) k / 8.5f;
                const auto level = k == 0 ? 1.0f : std::pow (fx.feedback, (float) (k - 1)) * (0.6f + 0.4f * fx.delayMix);
                const auto up = ! fx.pingPong || k == 0 || k % 2 == 1, down = ! fx.pingPong || k == 0 || k % 2 == 0;
                juce::Path bar;
                bar.startNewSubPath (x, up ? middle - level * half : middle);
                bar.lineTo (x, down ? middle + level * half : middle);
                strokeModule (g, bar, k == 0 ? light : SolColours::violet, isOn());
            }

            const auto seconds = fx.delaySeconds();
            juce::String text = juce::String (juce::roundToInt (seconds * 1000.0)) + " ms";

            if (fx.delaySync)
                text = SynthFx::delayDivisions()[(size_t) juce::jlimit (0, (int) SynthFx::delayDivisions().size() - 1,
                                                                         juce::roundToInt (get ("delayDivision")))].name
                       + juce::String (" = ") + text;

            cornerText (g, area, text, isOn());
        }
    };

    // SPACE: la coda che si spegne (dopo il predelay), con quanto dura
    class SpaceCurve final : public ParameterCurve
    {
    public:
        explicit SpaceCurve (SolSynthProcessor& s) : ParameterCurve (s, { "spaceType", "spaceSize", "spaceDamp", "spaceMix" }, "spaceOn") {}

        void paint (juce::Graphics& g) override
        {
            const auto area = getLocalBounds().toFloat();
            paintCurveBackground (g, area);
            const auto fx = synth.fxSettings();
            const auto seconds = SynthFxSettings::reverbSeconds (fx.spaceType, fx.spaceSize);
            const auto span = std::max (1.5, seconds * 1.4);
            const auto inner = area.reduced (4.0f, 5.0f);
            juce::Path path;
            path.startNewSubPath (inner.getX(), inner.getBottom());

            for (int x = 0; x <= (int) inner.getWidth(); ++x)
            {
                const auto t = span * x / inner.getWidth() - (fx.spaceType == 2 ? 0.15 : 0.04);
                const auto level = t < 0.0 ? 0.0 : std::pow (10.0, -3.0 * t / seconds) * (0.35 + 0.65 * fx.spaceMix);
                path.lineTo (inner.getX() + (float) x, inner.getBottom() - (float) level * inner.getHeight());
            }

            auto filled = path;
            filled.lineTo (inner.getRight(), inner.getBottom());
            filled.closeSubPath();

            // Più Damp, più scuro il riempimento
            const auto tint = SolColours::violet.interpolatedWith (juce::Colour (0xff3a2050), fx.spaceDamp);
            g.setGradientFill (juce::ColourGradient (tint.withAlpha (isOn() ? 0.45f : 0.12f), 0.0f, inner.getY(), tint.withAlpha (0.0f), 0.0f, inner.getBottom(), false));
            g.fillPath (filled);
            strokeModule (g, path, light, isOn());
            cornerText (g, area, juce::String (seconds, 1) + " s", isOn());
        }
    };

    // TUNING: dove cadono i tasti da Root all'ottava sopra (grigio: la scala solita; viola: quella scelta), Drift sfumato
    class TuningCurve final : public ParameterCurve
    {
    public:
        explicit TuningCurve (SolSynthProcessor& s) : ParameterCurve (s, { "scale", "root", "spread", "drift" }, "tuningOn") {}

        void paint (juce::Graphics& g) override
        {
            const auto area = getLocalBounds().toFloat();
            paintCurveBackground (g, area);
            auto settings = synth.currentSettings();
            settings.tuning = true;
            const auto inner = area.reduced (10.0f, 6.0f);
            const auto anchor = 60 + settings.root;
            auto xOf = [&] (double pitch) { return inner.getX() + inner.getWidth() * (float) ((pitch - anchor) / 12.0); };

            g.setColour (juce::Colour (0xff2a2d34));

            for (int key = 0; key <= 12; ++key)
                g.fillRect (xOf (anchor + key) - 0.5f, inner.getBottom() - 8.0f, 1.0f, 8.0f);

            for (int key = anchor; key <= anchor + 12; ++key)
            {
                const auto x = xOf (settings.tunedPitch (key));

                if (x > inner.getRight() + 1.0f)
                    break;

                if (settings.drift > 0.0f)
                {
                    const auto spread = inner.getWidth() * settings.drift * 0.4f / 12.0f;
                    g.setColour (SolColours::violet.withAlpha (isOn() ? 0.2f : 0.06f));
                    g.fillRect (x - spread, inner.getY(), spread * 2.0f, inner.getHeight() - 10.0f);
                }

                juce::Path tick;
                tick.startNewSubPath (x, inner.getY() + 2.0f);
                tick.lineTo (x, inner.getBottom() - 10.0f);
                strokeModule (g, tick, key == anchor ? light : SolColours::violet, isOn());
            }

            cornerText (g, area, SolSynthProcessor::scaleNames()[settings.scale].toUpperCase(), isOn());
        }
    };

    // TAPE: un'onda che ondeggia (Wow lento, Flutter fitto), e il fruscio dell'Age
    class TapeCurve final : public ParameterCurve
    {
    public:
        explicit TapeCurve (SolSynthProcessor& s) : ParameterCurve (s, { "wow", "flutter", "age" }, "tapeOn") {}

        void paint (juce::Graphics& g) override
        {
            const auto area = getLocalBounds().toFloat();
            paintCurveBackground (g, area);
            const auto wow = get ("wow"), flutter = get ("flutter"), age = get ("age");
            const auto inner = area.reduced (3.0f, 6.0f);
            juce::Path path;
            auto phase = 0.0;

            for (int x = 0; x <= (int) inner.getWidth(); ++x)
            {
                const auto t = (double) x / inner.getWidth();
                const auto speed = 1.0 + wow * 0.6 * std::sin (juce::MathConstants<double>::twoPi * t * 1.3) + flutter * 0.25 * std::sin (juce::MathConstants<double>::twoPi * t * 17.0);
                phase += speed * 8.0 / inner.getWidth();
                const auto y = inner.getCentreY() - (float) std::sin (juce::MathConstants<double>::twoPi * phase) * inner.getHeight() * 0.42f * (1.0f - age * 0.3f);
                x == 0 ? path.startNewSubPath (inner.getX(), y) : path.lineTo (inner.getX() + (float) x, y);
            }

            strokeModule (g, path, light.interpolatedWith (juce::Colour (0xffd9a070), age * 0.6f), isOn());

            juce::Random dots (7);
            g.setColour (light.withAlpha ((isOn() ? 0.5f : 0.15f) * age));

            for (int i = 0; i < (int) (age * 60.0f); ++i)
                g.fillRect (inner.getX() + dots.nextFloat() * inner.getWidth(), inner.getY() + dots.nextFloat() * inner.getHeight(), 1.2f, 1.2f);
        }
    };

    // FOLD: un giro di seno, piegato come lo piega Sol Synth (in grigio l'onda di partenza)
    class FoldCurve final : public ParameterCurve
    {
    public:
        explicit FoldCurve (SolSynthProcessor& s) : ParameterCurve (s, { "fold", "foldShape" }, "foldOn") {}

        void paint (juce::Graphics& g) override
        {
            const auto area = getLocalBounds().toFloat();
            paintCurveBackground (g, area);
            const auto fold = get ("fold"), shape = get ("foldShape");
            const auto gain = 1.0f + fold * 7.0f, bias = (shape - 0.5f) * 1.2f, blend = std::min (1.0f, fold * 5.0f);
            const auto inner = area.reduced (3.0f, 6.0f);
            juce::Path original, folded;
            std::vector<float> values;

            for (int x = 0; x <= (int) inner.getWidth(); ++x)
            {
                const auto in = (float) std::sin (juce::MathConstants<double>::twoPi * x / inner.getWidth());
                values.push_back (in + (std::sin (juce::MathConstants<float>::halfPi * (in * gain + bias)) - in) * blend);
                const auto y = inner.getCentreY() - in * inner.getHeight() * 0.45f;
                x == 0 ? original.startNewSubPath (inner.getX(), y) : original.lineTo (inner.getX() + (float) x, y);
            }

            // Senza la corrente continua, come esce
            const auto average = std::accumulate (values.begin(), values.end(), 0.0f) / (float) values.size();

            for (size_t i = 0; i < values.size(); ++i)
            {
                const auto y = inner.getCentreY() - juce::jlimit (-1.0f, 1.0f, values[i] - average) * inner.getHeight() * 0.45f;
                i == 0 ? folded.startNewSubPath (inner.getX(), y) : folded.lineTo (inner.getX() + (float) i, y);
            }

            g.setColour (juce::Colour (0xff2a2d34));
            g.strokePath (original, juce::PathStrokeType (1.0f));
            strokeModule (g, folded, light, isOn());
        }
    };

    // CRUSH: un giro di seno con i gradini (Bits) e i campioni tenuti (Rate)
    class CrushCurve final : public ParameterCurve
    {
    public:
        explicit CrushCurve (SolSynthProcessor& s) : ParameterCurve (s, { "bits", "crushRate", "crushMix" }, "crushOn") {}

        void paint (juce::Graphics& g) override
        {
            const auto area = getLocalBounds().toFloat();
            paintCurveBackground (g, area);
            const auto steps = std::pow (2.0f, get ("bits") - 1.0f);
            const auto hold = std::pow (2.0, 7.0 * get ("crushRate")) * 0.5;
            const auto mix = get ("crushMix");
            const auto inner = area.reduced (3.0f, 6.0f);
            juce::Path path;
            auto held = 0.0f;
            auto counter = 1.0e9;

            for (int x = 0; x <= (int) inner.getWidth(); ++x)
            {
                const auto in = (float) std::sin (juce::MathConstants<double>::twoPi * x / inner.getWidth());

                if (++counter >= hold)
                {
                    counter = 0.0;
                    held = std::round (in * steps) / steps;
                }

                const auto value = in + (held - in) * mix;
                const auto y = inner.getCentreY() - juce::jlimit (-1.0f, 1.0f, value) * inner.getHeight() * 0.45f;
                x == 0 ? path.startNewSubPath (inner.getX(), y) : path.lineTo (inner.getX() + (float) x, y);
            }

            strokeModule (g, path, light, isOn());
            cornerText (g, area, juce::String (get ("bits"), 1) + " BIT", isOn());
        }
    };

    // CHAOS: sedici note, ognuna spostata a caso (più Amount, più lontano); quelle che saltano con Glitch, più grandi
    class ChaosCurve final : public ParameterCurve
    {
    public:
        explicit ChaosCurve (SolSynthProcessor& s)
            : ParameterCurve (s, { "chaos", "glitch", "chaosPitch", "chaosCutoff", "chaosWave", "chaosPan" }, "chaosOn") {}

        void paint (juce::Graphics& g) override
        {
            const auto area = getLocalBounds().toFloat();
            paintCurveBackground (g, area);
            const auto amount = get ("chaos"), glitch = get ("glitch");
            const auto inner = area.reduced (10.0f, 7.0f);
            juce::Random dice (42);
            g.setColour (juce::Colour (0xff1a1d22));
            g.drawHorizontalLine ((int) inner.getCentreY(), inner.getX(), inner.getRight());

            for (int i = 0; i < 16; ++i)
            {
                const auto x = inner.getX() + inner.getWidth() * (float) i / 15.0f;
                auto offset = (dice.nextFloat() * 2.0f - 1.0f) * amount * 0.5f;
                const auto jumps = dice.nextFloat() < glitch * 0.5f;

                if (jumps)
                    offset = (dice.nextBool() ? 1.0f : -1.0f) * 0.9f;

                const auto y = inner.getCentreY() - offset * inner.getHeight() * 0.5f;
                const auto size = jumps ? 7.0f : 4.5f;

                if (isOn())
                {
                    g.setColour ((jumps ? SolColours::magenta : SolColours::violet).withAlpha (0.35f));
                    g.fillEllipse (juce::Rectangle<float> (size + 6.0f, size + 6.0f).withCentre ({ x, y }));
                }

                g.setColour ((jumps ? SolColours::magenta : light).withAlpha (isOn() ? 1.0f : 0.35f));
                g.fillEllipse (juce::Rectangle<float> (size, size).withCentre ({ x, y }));
            }
        }
    };

    // ARP: come suona il modo su un accordo di prova (Do Mi Sol), sedici step: l'altezza delle note, quanto durano
    // (Gate), gli step dispari spostati (Swing)
    class ArpPatternCurve final : public ParameterCurve
    {
    public:
        explicit ArpPatternCurve (SolSynthProcessor& s) : ParameterCurve (s, { "arpMode", "arpOctaves", "arpGate", "arpSwing" }, "arpOn") {}

        void paint (juce::Graphics& g) override
        {
            const auto area = getLocalBounds().toFloat();
            paintCurveBackground (g, area);
            const auto settings = synth.arpSettings();
            const auto steps = SynthArp::pattern (settings, { 60, 64, 67 }, 16);
            const auto inner = area.reduced (6.0f, 6.0f);
            const auto top = 67 + 12 * (settings.octaves - 1), bottom = 60;
            const auto width = inner.getWidth() / 16.0f;

            for (size_t i = 0; i < steps.size(); ++i)
            {
                const auto x = inner.getX() + width * ((float) i + ((i & 1) != 0 ? settings.swing * 0.5f : 0.0f));

                for (auto note : steps[i])
                {
                    const auto y = inner.getBottom() - inner.getHeight() * (float) (note - bottom + 1) / (float) (top - bottom + 2);
                    const auto bar = juce::Rectangle<float> (x + 1.0f, y - 2.0f, std::max (2.0f, width * settings.gate - 2.0f), 4.0f);

                    if (isOn())
                    {
                        g.setColour (SolColours::accent.withAlpha (0.3f));
                        g.fillRect (bar.expanded (1.5f));
                    }

                    g.setColour ((i == 0 ? light : juce::Colour (0xffff9a9e)).withAlpha (isOn() ? 1.0f : 0.35f));
                    g.fillRect (bar);
                }
            }

            cornerText (g, area, SynthArp::modeNames()[settings.mode].toUpperCase(), isOn());
        }
    };

    // DRILL: gli ultimi sedici step suonati, dal vivo. Alti come la nota, più chiari se forti (Accent), spezzati nei
    // colpi del Ratchet; un puntino dove Chance ha saltato. Prima di suonare: come sono messe le manopole
    class DrillLane final : public ParameterCurve
    {
    public:
        explicit DrillLane (SolSynthProcessor& s) : ParameterCurve (s, { "arpChance", "arpRatchet", "arpLeap", "arpAccent" }, "arpOn") {}

        juce::String signature() const override { return ParameterCurve::signature() + juce::String (synth.getArp().stepsSoFar()); }

        void paint (juce::Graphics& g) override
        {
            const auto area = getLocalBounds().toFloat();
            paintCurveBackground (g, area);
            const auto steps = synth.getArp().recentSteps();
            const auto inner = area.reduced (6.0f, 6.0f);
            const auto width = inner.getWidth() / 16.0f;
            auto lowest = 127, highest = 0;

            for (const auto& step : steps)
                if (step.played)
                {
                    lowest = std::min (lowest, step.note);
                    highest = std::max (highest, step.note);
                }

            if (synth.getArp().stepsSoFar() == 0)
            {
                g.setColour (SolColours::textDim);
                g.setFont (juce::FontOptions (10.0f, juce::Font::bold).withKerningFactor (0.15f));
                g.drawText (isOn() ? "HOLD A CHORD" : "SWITCH ARP ON AND HOLD A CHORD", area, juce::Justification::centred, false);
                return;
            }

            for (size_t i = 0; i < steps.size(); ++i)
            {
                const auto& step = steps[i];

                if (! step.exists)
                    continue;

                const auto column = juce::Rectangle<float> (inner.getX() + width * (float) i + 1.5f, inner.getY(), width - 3.0f, inner.getHeight());
                const auto fresh = (float) (i + 1) / 16.0f; // i più nuovi più accesi: la scia

                if (! step.played)
                {
                    g.setColour (SolColours::outline.withAlpha (0.8f));
                    g.fillEllipse (juce::Rectangle<float> (3.0f, 3.0f).withCentre ({ column.getCentreX(), column.getBottom() - 3.0f }));
                    continue;
                }

                const auto level = highest > lowest ? (float) (step.note - lowest) / (float) (highest - lowest) : 0.5f;
                const auto height = column.getHeight() * (0.3f + 0.6f * level) * (step.accent ? 1.0f : 0.85f);
                const auto hits = std::max (1, step.hits);
                const auto colour = (step.accent ? SolColours::magenta.brighter (0.4f) : SolColours::magenta).withAlpha (0.35f + 0.65f * fresh);
                const auto piece = height / (float) hits;

                for (int hit = 0; hit < hits; ++hit)
                {
                    const auto bar = juce::Rectangle<float> (column.getX(), column.getBottom() - piece * (float) (hit + 1), column.getWidth(),
                                                             piece - (hits > 1 ? 2.0f : 0.0f));

                    if (i == steps.size() - 1)
                    {
                        g.setColour (SolColours::magenta.withAlpha (0.35f));
                        g.fillRect (bar.expanded (2.0f));
                    }

                    g.setColour (colour);
                    g.fillRect (bar);
                }
            }
        }
    };

    // La tabella dell'onda WT: un menu
    class TableBox final : public juce::Component
    {
    public:
        TableBox (SolSynthProcessor& synth, const juce::String& id)
        {
            box.addItemList (DrumWavetables::names(), 1);
            box.setWantsKeyboardFocus (false);
            box.setTooltip ("The wavetable");
            addAndMakeVisible (box);
            attachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (synth.parameters, id, box);
        }

        void resized() override { box.setBounds (getLocalBounds().reduced (0, 1)); }

    private:
        juce::ComboBox box;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> attachment;
    };
}

//==============================================================================

namespace SynthLook
{
    juce::Path chamfered (juce::Rectangle<float> area, float cut)
    {
        cut = std::min ({ cut, area.getWidth() / 2.0f, area.getHeight() / 2.0f });
        juce::Path path;
        path.startNewSubPath (area.getX() + cut, area.getY());
        path.lineTo (area.getRight(), area.getY());
        path.lineTo (area.getRight(), area.getBottom() - cut);
        path.lineTo (area.getRight() - cut, area.getBottom());
        path.lineTo (area.getX(), area.getBottom());
        path.lineTo (area.getX(), area.getY() + cut);
        path.closeSubPath();
        return path;
    }

    void setParameter (SolSynthProcessor& synth, const juce::String& id, float value)
    {
        if (auto* p = synth.parameters.getParameter (id))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost (p->convertTo0to1 (value));
            p->endChangeGesture();
        }
    }

    float parameter (const SolSynthProcessor& synth, const juce::String& id)
    {
        auto* raw = synth.parameters.getRawParameterValue (id);
        return raw != nullptr ? raw->load() : 0.0f;
    }

    //==============================================================================

    Scope::Scope (SolSynthProcessor& synthToShow) : synth (synthToShow), buffer (2048, 0.0f)
    {
        setInterceptsMouseClicks (false, false);
        startTimerHz (30);
    }

    void Scope::timerCallback()
    {
        const auto nowLive = synth.copyScope (buffer.data(), (int) buffer.size());

        if (! nowLive && ! live && ! frames.empty())
            return; // fermo: niente da ridisegnare

        live = nowLive;

        if (! live)
        {
            frames.clear();
            frames.push_back (idleCycle());
            repaint();
            return;
        }

        // Agganciata all'ultima salita per lo zero prima di metà: l'onda sta ferma
        constexpr int shown = 1024;
        auto start = 0;

        for (int i = shown - 1; i > 0; --i)
        {
            if (buffer[(size_t) i - 1] < 0.0f && buffer[(size_t) i] >= 0.0f)
            {
                start = i;
                break;
            }
        }

        std::vector<float> frame (buffer.begin() + start, buffer.begin() + start + shown);
        const auto peak = std::max (0.02f, juce::FloatVectorOperations::findMaximum (frame.data(), shown)
                                           - juce::FloatVectorOperations::findMinimum (frame.data(), shown)) * 0.5f;

        for (auto& value : frame)
            value = juce::jlimit (-1.0f, 1.0f, value / peak * 0.85f);

        frames.push_front (std::move (frame));

        while (frames.size() > 5)
            frames.pop_back();

        repaint();
    }

    // Due giri dell'onda dei due oscillatori, come suonerebbero (per quando niente suona)
    std::vector<float> Scope::idleCycle() const
    {
        const auto s = synth.currentSettings();
        std::vector<float> cycle (512);
        auto highest = 0.0f;

        auto wave = [] (Waveform kind, int table, float position, double t, float pulse)
        {
            t -= std::floor (t);

            switch (kind)
            {
                case Waveform::sine:     return (float) std::sin (juce::MathConstants<double>::twoPi * t);
                case Waveform::triangle: return (float) (4.0 * std::abs (t - 0.5) - 1.0);
                case Waveform::saw:      return (float) (2.0 * t - 1.0);
                case Waveform::square:   return t < pulse ? 1.0f : -1.0f;
                case Waveform::table:    return DrumWavetables::sample (table, position, t, 100.0, 48000.0);
            }

            return 0.0f;
        };

        const auto ratio = std::pow (2.0, (s.semitones2 + s.cents2 / 100.0) / 12.0);

        for (size_t i = 0; i < cycle.size(); ++i)
        {
            const auto t = 2.0 * (double) i / (double) cycle.size();
            const auto second = wave (s.wave2, s.table2, s.position2, t * ratio, s.pulseWidth);
            auto value = wave (s.wave1, s.table1, s.position1, t + s.fm * second, s.pulseWidth) * s.level1;
            value += (s.ring ? second * wave (s.wave1, s.table1, s.position1, t, s.pulseWidth) : second) * s.level2;
            value += (std::fmod (t / std::pow (2.0, s.subOctaves), 1.0) < 0.5 ? 1.0f : -1.0f) * s.sub * 0.8f;
            cycle[i] = value;
            highest = std::max (highest, std::abs (value));
        }

        for (auto& value : cycle)
            value = highest > 0.0f ? value / highest * 0.85f : 0.0f;

        return cycle;
    }

    juce::Path Scope::pathOf (const std::vector<float>& samples, juce::Rectangle<float> area) const
    {
        juce::Path path;
        const auto middle = area.getCentreY(), half = area.getHeight() * 0.45f;

        for (size_t i = 0; i < samples.size(); ++i)
        {
            const juce::Point<float> point (area.getX() + area.getWidth() * (float) i / (float) (samples.size() - 1), middle - samples[i] * half);
            i == 0 ? path.startNewSubPath (point) : path.lineTo (point);
        }

        return path;
    }

    void Scope::paint (juce::Graphics& g)
    {
        const auto area = getLocalBounds().toFloat();
        const auto shape = chamfered (area, 10.0f);
        g.setColour (scopeBackground);
        g.fillPath (shape);

        juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (shape);
        g.setColour (juce::Colour (0xff14161a));

        for (int i = 1; i < 12; ++i)
            g.drawVerticalLine ((int) (area.getX() + area.getWidth() * (float) i / 12.0f), area.getY(), area.getBottom());

        g.setColour (juce::Colour (0xff1a1d22));
        g.drawHorizontalLine ((int) area.getCentreY(), area.getX(), area.getRight());

        const auto inner = area.reduced (6.0f, 8.0f);

        // Le scie, sempre più spente; poi l'onda di adesso con il suo alone
        for (int i = (int) frames.size() - 1; i >= 1; --i)
        {
            g.setColour (SolColours::violet.withAlpha (0.4f - 0.08f * (float) i));
            g.strokePath (pathOf (frames[(size_t) i], inner), juce::PathStrokeType (1.0f));
        }

        if (! frames.empty())
        {
            const auto path = pathOf (frames.front(), inner);
            g.setColour (SolColours::violet.withAlpha (0.18f));
            g.strokePath (path, juce::PathStrokeType (9.0f));
            g.setColour (SolColours::violet.withAlpha (0.4f));
            g.strokePath (path, juce::PathStrokeType (4.0f));
            g.setColour (light);
            g.strokePath (path, juce::PathStrokeType (1.4f));
        }

        g.setFont (juce::FontOptions (10.0f, juce::Font::bold).withKerningFactor (0.15f));

        if (live)
        {
            g.setColour (SolColours::accentLight);
            g.fillEllipse (area.getRight() - 46.0f, area.getY() + 11.0f, 6.0f, 6.0f);
            g.setColour (juce::Colours::white);
            g.drawText ("LIVE", juce::Rectangle<float> (area.getRight() - 36.0f, area.getY() + 6.0f, 30.0f, 16.0f), juce::Justification::centredLeft, false);
        }
        else
        {
            g.setColour (SolColours::textDim);
            g.drawText ("PLAY A NOTE", area.reduced (10.0f, 6.0f), juce::Justification::topRight, false);
        }
    }

    //==============================================================================

    ParamKnob::ParamKnob (SolSynthProcessor& synth, const juce::String& parameterId, const juce::String& name, bool big, std::function<bool()> shownWhen)
        : shown (std::move (shownWhen)), large (big)
    {
        slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        slider.setTextBoxStyle (juce::Slider::TextBoxBelow, true, big ? 76 : 50, big ? 18 : 14);
        slider.setWantsKeyboardFocus (false);
        addAndMakeVisible (slider);
        attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (synth.parameters, parameterId, slider);

        label.setText (name, juce::dontSendNotification);
        label.setJustificationType (juce::Justification::centred);
        label.setFont (juce::FontOptions (big ? 12.0f : 10.0f));
        label.setColour (juce::Label::textColourId, SolColours::textDim);
        label.setInterceptsMouseClicks (false, false);
        addAndMakeVisible (label);
    }

    void ParamKnob::resized()
    {
        auto area = getLocalBounds();
        label.setBounds (area.removeFromBottom (large ? 16 : 12));
        slider.setBounds (area);
    }

    //==============================================================================

    void EngineButton::tick()
    {
        ticks = (ticks + 1) % 210;
        const auto shine = ticks < 24 ? (float) ticks / 24.0f : -1.0f;

        if (! juce::exactlyEqual (shine, shimmer))
        {
            shimmer = shine;
            repaint();
        }
    }

    void EngineButton::paintButton (juce::Graphics& g, bool highlighted, bool down)
    {
        const auto area = getLocalBounds().toFloat().reduced (1.0f);
        const auto shape = chamfered (area, 7.0f);

        if (highlighted)
        {
            g.setColour (SolColours::violet.withAlpha (0.35f));
            g.strokePath (shape, juce::PathStrokeType (4.0f));
        }

        juce::ColourGradient fill (SolColours::violetDark, area.getX(), 0.0f, SolColours::magenta, area.getRight(), 0.0f, false);
        fill.addColour (0.5, SolColours::violet);
        g.setGradientFill (fill);
        g.fillPath (shape);

        if (down)
        {
            g.setColour (juce::Colours::black.withAlpha (0.25f));
            g.fillPath (shape);
        }

        if (shimmer >= 0.0f)
        {
            juce::Graphics::ScopedSaveState state (g);
            g.reduceClipRegion (shape);
            const auto x = area.getX() - 30.0f + (area.getWidth() + 60.0f) * shimmer;
            juce::Path band;
            band.addQuadrilateral (x, area.getBottom(), x + 14.0f, area.getBottom(), x + 34.0f, area.getY(), x + 20.0f, area.getY());
            g.setColour (juce::Colours::white.withAlpha (0.55f));
            g.fillPath (band);
        }

        g.setColour (juce::Colours::white);
        g.setFont (juce::FontOptions (12.0f, juce::Font::bold).withKerningFactor (0.3f));
        g.drawText ("ENGINE", area, juce::Justification::centred, false);
    }

    //==============================================================================

    void GlowButton::paintButton (juce::Graphics& g, bool highlighted, bool down)
    {
        const auto area = getLocalBounds().toFloat().reduced (2.0f);
        const auto shape = chamfered (area, 7.0f);

        if (filled)
        {
            g.setColour (SolColours::violet.withAlpha (highlighted ? 0.5f : 0.3f));
            g.strokePath (shape, juce::PathStrokeType (highlighted ? 5.0f : 3.0f));
            juce::ColourGradient fill (SolColours::violetDark, area.getX(), 0.0f, SolColours::magenta, area.getRight(), 0.0f, false);
            fill.addColour (0.5, SolColours::violet);
            g.setGradientFill (fill);
            g.fillPath (shape);
        }
        else
        {
            g.setColour (SolColours::accent.withAlpha (highlighted ? 0.4f : 0.2f));
            g.strokePath (shape, juce::PathStrokeType (highlighted ? 5.0f : 3.0f));
            g.setColour (SolColours::raised);
            g.fillPath (shape);
            g.setColour (SolColours::accent);
            g.strokePath (shape, juce::PathStrokeType (1.2f));
        }

        if (down)
        {
            g.setColour (juce::Colours::black.withAlpha (0.25f));
            g.fillPath (shape);
        }

        g.setColour (filled ? juce::Colours::white : juce::Colour (0xffffd0d2));
        g.setFont (juce::FontOptions (12.0f, juce::Font::bold).withKerningFactor (0.25f));
        g.drawText (getButtonText(), area, juce::Justification::centred, false);
    }

    //==============================================================================

    Keyboard::Keyboard (juce::MidiKeyboardState& keyboardState)
        : juce::MidiKeyboardComponent (keyboardState, juce::MidiKeyboardComponent::horizontalKeyboard)
    {
        setWantsKeyboardFocus (false);
        setAvailableRange (36, 96);
        setLowestVisibleKey (48);
        setColour (whiteNoteColourId, juce::Colour (0xffd9dbe0));
        setColour (blackNoteColourId, juce::Colour (0xff16181c));
        setColour (keySeparatorLineColourId, juce::Colour (0xff3a3d44));
        setColour (mouseOverKeyOverlayColourId, SolColours::violet.withAlpha (0.3f));
        setColour (keyDownOverlayColourId, SolColours::violet);
        setColour (shadowColourId, juce::Colours::transparentBlack);
        setColour (upDownButtonBackgroundColourId, SolColours::raised);
        setColour (upDownButtonArrowColourId, SolColours::text);
    }
}

//==============================================================================
// Un modulo: il pannello con gli angoli tagliati, il titolo, la lucina (accende e spegne), i pulsantini, una curva o un
// menu (quando serve) e le manopole

class SynthEngineView::Module final : public juce::Component
{
public:
    struct Chip
    {
        juce::String text;
        std::function<bool()> isOn;
        std::function<void()> click;
    };

    Module (juce::String titleText, juce::Colour moduleColour, std::vector<Chip> chipList, std::vector<std::unique_ptr<SynthLook::ParamKnob>> knobList,
            std::function<bool()> isOnFunction = {}, std::function<void (bool)> setOnFunction = {})
        : title (std::move (titleText)), colour (moduleColour), chips (std::move (chipList)), knobs (std::move (knobList)),
          isOn (std::move (isOnFunction)), setOn (std::move (setOnFunction))
    {
        for (size_t i = 0; i < chips.size(); ++i)
        {
            auto button = std::make_unique<juce::TextButton> (chips[i].text);
            button->setWantsKeyboardFocus (false);
            button->setColour (juce::TextButton::buttonColourId, SolColours::raised);
            button->setColour (juce::TextButton::buttonOnColourId, colour == SolColours::violet || colour == SolColours::magenta ? SolColours::violetDark : SolColours::accentDark);
            button->setColour (juce::TextButton::textColourOffId, SolColours::textDim);
            button->setColour (juce::TextButton::textColourOnId, juce::Colours::white);
            button->onClick = [this, i] { chips[i].click(); refresh(); };
            addAndMakeVisible (*button);
            chipButtons.push_back (std::move (button));
        }

        for (auto& knob : knobs)
            addAndMakeVisible (*knob);
    }

    // Un pezzo fra i pulsanti e le manopole: una curva, il menu delle tabelle
    void setExtra (std::unique_ptr<juce::Component> component, int height, std::function<bool()> shownWhen = {})
    {
        extra = std::move (component);
        extraHeight = height;
        extraShown = std::move (shownWhen);
        addChildComponent (*extra);
    }

    // Quanto deve essere largo almeno un pulsantino (se no vanno su due righe)
    void setChipMinimumWidth (int width) { chipMinimum = width; }

    // Un pezzo a destra del titolo (il bersaglio delle modulazioni)
    void setHeader (std::unique_ptr<juce::Component> component, int width)
    {
        header = std::move (component);
        headerWidth = width;
        addAndMakeVisible (*header);
    }

    // true se è cambiato quello che si vede (la finestra si ridispone)
    bool refresh()
    {
        if (auto* target = dynamic_cast<TargetButton*> (header.get()))
            target->update();

        juce::String state;

        for (auto& chip : chips)
            state << (chip.isOn() ? "1" : "0");

        for (auto& knob : knobs)
            state << (knob->isShown() ? "k" : "-");

        const auto extraVisible = extra != nullptr && (extraShown == nullptr || extraShown());
        state << (extraVisible ? "e" : "-") << (isOn == nullptr || isOn() ? "L" : "o");

        if (auto* curve = dynamic_cast<Curve*> (extra.get()); curve != nullptr && curve->signature() != curveSignature)
        {
            curveSignature = curve->signature();
            curve->repaint();
        }

        if (state == lastState)
            return false;

        lastState = state;

        for (size_t i = 0; i < chips.size(); ++i)
            chipButtons[i]->setToggleState (chips[i].isOn(), juce::dontSendNotification);

        const auto lit = isOn == nullptr || isOn();

        for (auto& knob : knobs)
        {
            knob->setVisible (knob->isShown());
            knob->setAlpha (lit ? 1.0f : 0.45f);
        }

        if (extra != nullptr)
            extra->setVisible (extraVisible);

        resized();
        repaint();
        return true;
    }

    void paint (juce::Graphics& g) override
    {
        const auto area = getLocalBounds().toFloat().reduced (0.5f);
        const auto shape = SynthLook::chamfered (area, 9.0f);
        const auto lit = isOn == nullptr || isOn();

        g.setGradientFill (juce::ColourGradient (SolColours::raised, 0.0f, area.getY(), SolColours::panel, 0.0f, area.getBottom(), false));
        g.fillPath (shape);
        g.setColour (colour.withAlpha (lit ? 0.45f : 0.18f));
        g.strokePath (shape, juce::PathStrokeType (1.0f));

        const auto stripe = juce::Rectangle<float> (area.getX() + 9.0f, area.getY(), area.getWidth() - 9.0f, 2.0f);
        g.setColour (colour.withAlpha (lit ? 0.3f : 0.1f));
        g.fillRect (stripe.expanded (0.0f, 2.0f));
        g.setColour (colour.withAlpha (lit ? 1.0f : 0.35f));
        g.fillRect (stripe);

        auto titleArea = getLocalBounds().removeFromTop (24).reduced (10, 0).toFloat();

        if (isOn != nullptr)
        {
            const auto led = juce::Rectangle<float> (8.0f, 8.0f).withCentre ({ titleArea.getX() + 4.0f, titleArea.getCentreY() + 1.0f });

            if (lit)
            {
                g.setColour (colour.withAlpha (0.3f));
                g.fillEllipse (led.expanded (4.0f));
            }

            g.setColour (lit ? colour : SolColours::outline);
            g.fillEllipse (led);
            titleArea.removeFromLeft (14.0f);
        }

        g.setColour (lit ? juce::Colours::white : SolColours::textDim);
        g.setFont (juce::FontOptions (11.0f, juce::Font::bold).withKerningFactor (0.18f));
        g.drawText (title, titleArea, juce::Justification::centredLeft, false);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (6, 0);
        auto titleRow = area.removeFromTop (24);

        if (header != nullptr)
            header->setBounds (titleRow.removeFromRight (std::min (headerWidth, titleRow.getWidth() / 2)));

        // I pulsantini: su una riga, o su due se non ci stanno larghi almeno 36 (o quanto chiede il modulo)
        const auto chipRows = chipRowsFor (getWidth());

        if (chipRows > 0)
        {
            const auto perRow = ((int) chipButtons.size() + chipRows - 1) / chipRows;
            const auto chipWidth = std::min (std::max (52, chipMinimum), area.getWidth() / perRow);

            for (int row = 0; row < chipRows; ++row)
            {
                auto line = area.removeFromTop (18);

                for (int i = row * perRow; i < std::min ((int) chipButtons.size(), (row + 1) * perRow); ++i)
                    chipButtons[(size_t) i]->setBounds (line.removeFromLeft (chipWidth).reduced (1, 0));

                area.removeFromTop (row + 1 < chipRows ? 3 : 4);
            }
        }

        if (extra != nullptr && extra->isVisible())
        {
            extra->setBounds (area.removeFromTop (extraHeight));
            area.removeFromTop (3);
        }

        std::vector<SynthLook::ParamKnob*> visible;

        for (auto& knob : knobs)
            if (knob->isShown())
                visible.push_back (knob.get());

        const auto perRow = std::max (1, area.getWidth() / SynthLook::ParamKnob::width);

        for (size_t start = 0; start < visible.size(); start += (size_t) perRow)
        {
            const auto count = std::min ((size_t) perRow, visible.size() - start);
            auto line = area.removeFromTop (SynthLook::ParamKnob::height);
            line = line.withSizeKeepingCentre ((int) count * SynthLook::ParamKnob::width, SynthLook::ParamKnob::height);

            for (size_t i = start; i < start + count; ++i)
                visible[i]->setBounds (line.removeFromLeft (SynthLook::ParamKnob::width));
        }
    }

    int preferredHeight (int width) const
    {
        const auto visible = (int) std::count_if (knobs.begin(), knobs.end(), [] (const auto& knob) { return knob->isShown(); });
        const auto perRow = std::max (1, (width - 12) / SynthLook::ParamKnob::width);
        const auto rows = std::max (1, (visible + perRow - 1) / perRow);
        const auto withExtra = extra != nullptr && (extraShown == nullptr || extraShown()) ? extraHeight + 3 : 0;
        const auto chipRows = chipRowsFor (width);
        return 24 + (chipRows == 0 ? 0 : chipRows * 21 + 1) + withExtra + rows * SynthLook::ParamKnob::height + 6;
    }

    int chipRowsFor (int width) const
    {
        if (chipButtons.empty())
            return 0;

        return (width - 12) / (int) chipButtons.size() >= chipMinimum ? 1 : 2;
    }

    // La lucina accende e spegne
    void mouseDown (const juce::MouseEvent& event) override
    {
        if (setOn != nullptr && event.y < 24 && event.x < 40)
        {
            setOn (! isOn());
            refresh();
        }
    }

private:
    juce::String title;
    juce::Colour colour;
    std::vector<Chip> chips;
    std::vector<std::unique_ptr<juce::TextButton>> chipButtons;
    std::vector<std::unique_ptr<SynthLook::ParamKnob>> knobs;
    std::function<bool()> isOn;
    std::function<void (bool)> setOn;
    std::unique_ptr<juce::Component> extra;
    std::function<bool()> extraShown;
    int extraHeight = 0;
    juce::String lastState, curveSignature;
    std::unique_ptr<juce::Component> header;
    int headerWidth = 0, chipMinimum = 36;
};

//==============================================================================
// Il chip dei file appena fatti con RENDER: si trascina su una traccia, un pad di Sol Drum, il Sampler; un clic li
// mostra nella loro cartella

class SynthEngineView::RenderedChip final : public juce::Component,
                                            public juce::SettableTooltipClient
{
public:
    RenderedChip() { setMouseCursor (juce::MouseCursor::DraggingHandCursor); }

    void setFiles (juce::Array<juce::File> newFiles)
    {
        files = std::move (newFiles);
        setTooltip (files.size() == 1 ? "Drag it on a track, a Sol Drum pad or the Sampler. Click: show it in its folder"
                                      : "Drag the first one on a track, a pad or the Sampler. Click: show them in their folder");
        repaint();
    }

    juce::String text() const
    {
        if (files.size() == 1)
            return files[0].getFileName();

        return juce::String (files.size()) + " WAV in " + files[0].getParentDirectory().getFileName();
    }

    int idealWidth() const
    {
        juce::GlyphArrangement glyphs;
        glyphs.addLineOfText (juce::FontOptions (12.0f, juce::Font::bold), text() + "   drag on a track, a pad, the Sampler", 0.0f, 0.0f);
        return (int) glyphs.getBoundingBox (0, -1, true).getWidth() + 60;
    }

    void paint (juce::Graphics& g) override
    {
        const auto area = getLocalBounds().toFloat().reduced (0.5f);
        const auto shape = SynthLook::chamfered (area, 6.0f);
        g.setColour (SolColours::violet.withAlpha (isMouseOver() ? 0.45f : 0.25f));
        g.strokePath (shape, juce::PathStrokeType (4.0f));
        g.setColour (juce::Colour (0xff1b1530));
        g.fillPath (shape);
        g.setColour (SolColours::violet);
        g.strokePath (shape, juce::PathStrokeType (1.0f));

        // La presa: sei puntini
        g.setColour (juce::Colour (0xffd9c2ff));

        for (int row = 0; row < 3; ++row)
            for (int column = 0; column < 2; ++column)
                g.fillEllipse (10.0f + 4.0f * (float) column, area.getCentreY() - 5.0f + 4.0f * (float) row, 2.0f, 2.0f);

        auto textArea = area.withTrimmedLeft (24.0f).withTrimmedRight (8.0f);
        const auto name = text();
        juce::GlyphArrangement glyphs;
        glyphs.addLineOfText (juce::FontOptions (12.0f, juce::Font::bold), name, 0.0f, 0.0f);
        const auto nameWidth = std::min (textArea.getWidth(), glyphs.getBoundingBox (0, -1, true).getWidth() + 4.0f);
        g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
        g.setColour (juce::Colours::white);
        g.drawText (name, textArea.removeFromLeft (nameWidth), juce::Justification::centredLeft, true);
        g.setFont (juce::FontOptions (12.0f));
        g.setColour (SolColours::violet);
        g.drawText (juce::String::fromUTF8 ("  \xe2\x86\x92 drag on a track, a pad, the Sampler"), textArea, juce::Justification::centredLeft, true);
    }

    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override  { repaint(); }

    void mouseDrag (const juce::MouseEvent& event) override
    {
        if (dragging || files.isEmpty() || event.getDistanceFromDragStart() < 5)
            return;

        dragging = true;

        if (auto* container = juce::DragAndDropContainer::findParentDragContainerFor (this))
            container->startDragging (LibraryPanel::Drag::describe (LibraryPanel::Drag::Kind::audio, files[0]), this,
                                      juce::ScaledImage (createComponentSnapshot (getLocalBounds())), true);
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        if (! dragging && ! files.isEmpty())
            files[0].revealToUser();

        dragging = false;
    }

private:
    juce::Array<juce::File> files;
    bool dragging = false;
};

//==============================================================================
// Il cassetto LIBRARY: i suoni di fabbrica (FACTORY) e i tuoi (MINE), le categorie, la ricerca, le stelline. Un clic:
// il suono va sul synth; si trascinano su una traccia; tasto destro: il menu

class SynthEngineView::LibraryDrawer final : public juce::Component,
                                             private juce::ListBoxModel
{
public:
    explicit LibraryDrawer (SynthEngineView& ownerView) : owner (ownerView)
    {
        auto chip = [this] (const juce::String& text, std::function<void()> click)
        {
            auto button = std::make_unique<juce::TextButton> (text);
            button->setWantsKeyboardFocus (false);
            button->setColour (juce::TextButton::buttonColourId, SolColours::raised);
            button->setColour (juce::TextButton::buttonOnColourId, SolColours::violetDark);
            button->setColour (juce::TextButton::textColourOffId, SolColours::textDim);
            button->setColour (juce::TextButton::textColourOnId, juce::Colours::white);
            button->onClick = std::move (click);
            addAndMakeVisible (*button);
            return button;
        };

        factoryButton = chip ("FACTORY", [this] { showMine = false; reload(); });
        mineButton = chip ("MINE", [this] { showMine = true; reload(); });
        factoryButton->setTooltip ("All the Sol Synth sounds, category by category");
        mineButton->setTooltip ("Your sounds, saved with Save preset");

        juce::StringArray categories { "ALL" };

        for (const auto& name : SynthDesign::categories())
            categories.add (name.toUpperCase());

        categories.add (juce::String::fromUTF8 ("\xe2\x98\x85"));

        for (const auto& name : categories)
            categoryButtons.push_back (chip (name, [this, name] { category = name; filter(); }));

        categoryButtons.back()->setTooltip ("Only your favourites");

        search.setTextToShowWhenEmpty ("Search", SolColours::textDim);
        search.setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xff0b0c0f));
        search.setColour (juce::TextEditor::outlineColourId, SolColours::outline);
        search.onTextChange = [this] { filter(); };
        addAndMakeVisible (search);

        list.setModel (this);
        list.setRowHeight (26);
        list.setColour (juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
        addAndMakeVisible (list);
    }

    // Rilegge i suoni (i tuoi dalla cartella, quelli di fabbrica), i preferiti in cima
    void reload()
    {
        entries.clear();

        if (showMine)
        {
            for (const auto& file : SynthLibrary::mine())
            {
                const auto state = SynthPresets::load (file);
                entries.push_back ({ file.getFileNameWithoutExtension(), state != nullptr ? state->getStringAttribute ("presetCategory") : juce::String(),
                                     "Mine", file, nullptr, SynthLibrary::isFavourite (file) });
            }
        }
        else
        {
            for (const auto& preset : SynthDesign::factory())
                entries.push_back ({ preset.name, preset.category, preset.style, {}, &preset, SynthLibrary::isFavourite (preset.name) });
        }

        std::stable_sort (entries.begin(), entries.end(), [] (const Entry& a, const Entry& b) { return a.favourite && ! b.favourite; });
        filter();
    }

    void paint (juce::Graphics& g) override
    {
        const auto area = getLocalBounds().toFloat().reduced (0.5f);
        const auto shape = SynthLook::chamfered (area, 10.0f);
        g.setColour (juce::Colours::black.withAlpha (0.5f));
        g.fillRect (area.translated (4.0f, 4.0f).withTrimmedLeft (8.0f));
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff141119), 0.0f, area.getY(), SolColours::panel, 0.0f, area.getBottom(), false));
        g.fillPath (shape);
        g.setColour (SolColours::violet.withAlpha (0.55f));
        g.strokePath (shape, juce::PathStrokeType (1.0f));
        g.setColour (SolColours::violet.withAlpha (0.35f));
        g.fillRect (area.getX() + 10.0f, area.getY(), area.getWidth() - 10.0f, 4.0f);
        g.setColour (SolColours::violet);
        g.fillRect (area.getX() + 10.0f, area.getY(), area.getWidth() - 10.0f, 2.0f);

        if (shown.empty())
        {
            g.setColour (SolColours::textDim);
            g.setFont (juce::FontOptions (12.0f));
            g.drawFittedText (showMine && entries.empty() ? "No sounds yet: make one and press Save preset" : "Nothing found",
                              list.getBounds().reduced (12), juce::Justification::centredTop, 3);
        }
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (8);
        area.removeFromTop (4);
        auto top = area.removeFromTop (22);
        factoryButton->setBounds (top.removeFromLeft (72).reduced (1, 0));
        mineButton->setBounds (top.removeFromLeft (60).reduced (1, 0));
        top.removeFromLeft (6);
        search.setBounds (top);
        area.removeFromTop (6);

        // Le categorie su due righe
        auto rows = area.removeFromTop (42);
        const auto perRow = ((int) categoryButtons.size() + 1) / 2;
        const auto chipWidth = rows.getWidth() / perRow;

        for (size_t i = 0; i < categoryButtons.size(); ++i)
        {
            const auto row = (int) i / perRow, column = (int) i % perRow;
            categoryButtons[i]->setBounds (rows.getX() + column * chipWidth, rows.getY() + row * 21, chipWidth - 2, 19);
        }

        area.removeFromTop (6);
        list.setBounds (area);
    }

private:
    struct Entry
    {
        juce::String name, category, style;
        juce::File file;                             // MINE
        const SynthDesign::Preset* factory = nullptr; // FACTORY
        bool favourite = false;
    };

    void filter()
    {
        shown.clear();
        const auto words = search.getText().trim();
        const auto favourites = category == juce::String::fromUTF8 ("\xe2\x98\x85");

        for (const auto& entry : entries)
        {
            if (favourites && ! entry.favourite)
                continue;

            if (! favourites && category != "ALL" && entry.category.toUpperCase() != category)
                continue;

            if (words.isNotEmpty() && ! entry.name.containsIgnoreCase (words) && ! entry.style.containsIgnoreCase (words)
                && ! entry.category.containsIgnoreCase (words))
                continue;

            shown.push_back (&entry);
        }

        factoryButton->setToggleState (! showMine, juce::dontSendNotification);
        mineButton->setToggleState (showMine, juce::dontSendNotification);

        for (auto& button : categoryButtons)
            button->setToggleState (button->getButtonText() == category, juce::dontSendNotification);

        list.updateContent();
        list.repaint();
        repaint();
    }

    int getNumRows() override { return (int) shown.size(); }

    void paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool selected) override
    {
        if (! juce::isPositiveAndBelow (row, (int) shown.size()))
            return;

        const auto& entry = *shown[(size_t) row];
        const auto area = juce::Rectangle<float> (0.0f, 0.0f, (float) width, (float) height);
        const auto current = entry.name == SynthDesign::nameOf (owner.synth);

        if (selected || current)
        {
            g.setColour (SolColours::violetDark.withAlpha (selected ? 0.8f : 0.4f));
            g.fillRect (area);
        }

        g.setColour (juce::Colour (0xff1b1d22));
        g.drawHorizontalLine (height - 1, 0.0f, (float) width);

        g.setColour (entry.favourite ? juce::Colour (0xffffd27a) : SolColours::outline);
        g.setFont (juce::FontOptions (14.0f));
        g.drawText (juce::String::fromUTF8 (entry.favourite ? "\xe2\x98\x85" : "\xe2\x98\x86"), juce::Rectangle<float> (2.0f, 0.0f, 18.0f, (float) height),
                    juce::Justification::centred, false);

        // Il nome e, a destra, la categoria e lo stile
        auto text = area.withTrimmedLeft (24.0f).reduced (4.0f, 0.0f);
        g.setFont (juce::FontOptions (10.0f));
        g.setColour (SolColours::textDim);
        g.drawText (entry.style.toUpperCase(), text.removeFromRight (62.0f), juce::Justification::centredRight, false);
        g.setColour (entry.category == "Lab" ? SolColours::magenta.brighter (0.3f) : (selected ? SolColours::violet.brighter (0.6f) : SolColours::violet));
        g.drawText (entry.category.toUpperCase(), text.removeFromRight (44.0f), juce::Justification::centredRight, false);
        g.setFont (juce::FontOptions (13.0f));
        g.setColour (selected || current ? juce::Colours::white : SolColours::text);
        g.drawText (entry.name, text, juce::Justification::centredLeft, true);
    }

    void listBoxItemClicked (int row, const juce::MouseEvent& event) override
    {
        if (! juce::isPositiveAndBelow (row, (int) shown.size()))
            return;

        const auto& entry = *shown[(size_t) row];

        if (event.mods.isPopupMenu())
        {
            showMenu (entry);
            return;
        }

        if (event.x < 22)
        {
            toggleFavourite (entry);
            return;
        }

        use (entry);
    }

    void use (const Entry& entry)
    {
        if (entry.factory != nullptr)
            owner.useFactory (*entry.factory);
        else
            owner.useMine (entry.file);

        list.repaint();
    }

    void toggleFavourite (const Entry& entry)
    {
        if (entry.factory != nullptr)
            SynthLibrary::setFavourite (entry.name, ! entry.favourite);
        else
            SynthLibrary::setFavourite (entry.file, ! entry.favourite);

        reload();
    }

    juce::var getDragSourceDescription (const juce::SparseSet<int>& rows) override
    {
        if (rows.isEmpty() || ! juce::isPositiveAndBelow (rows[0], (int) shown.size()))
            return {};

        const auto& entry = *shown[(size_t) rows[0]];
        return entry.factory != nullptr ? SynthLibrary::dragDescription (entry.name) : LibraryPanel::Drag::describe (LibraryPanel::Drag::Kind::preset, entry.file);
    }

    juce::String getTooltipForRow (int) override
    {
        return "Click: the sound goes on the synth. The star: favourite. Drag it onto a track. Right-click: more";
    }

    void showMenu (const Entry& entry)
    {
        juce::PopupMenu menu;
        const auto copy = entry;
        auto safeThis = juce::Component::SafePointer<LibraryDrawer> (this);

        menu.addItem ("Load", [safeThis, copy] { if (safeThis != nullptr) safeThis->use (copy); });
        menu.addItem (copy.favourite ? "Remove from favourites" : "Add to favourites", [safeThis, copy]
        {
            if (safeThis != nullptr)
                safeThis->toggleFavourite (copy);
        });
        menu.addItem ("Render to WAV (C3, without loading it)", [safeThis, copy] { if (safeThis != nullptr) safeThis->render (copy); });

        if (copy.file != juce::File())
        {
            const auto file = copy.file;
            menu.addSeparator();
            menu.addItem ("Rename...", [safeThis, file] { if (safeThis != nullptr) safeThis->rename (file); });
            menu.addItem ("Duplicate", [safeThis, file]
            {
                if (safeThis != nullptr && SynthLibrary::duplicate (file) != juce::File())
                    safeThis->reload();
            });
            menu.addItem ("Show in folder", [file] { file.revealToUser(); });
            menu.addItem ("Delete (to the trash)", [safeThis, file]
            {
                if (safeThis != nullptr && SynthLibrary::remove (file))
                    safeThis->reload();
            });
        }

        menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
    }

    // Il suono nel WAV senza toccare quello che hai sul synth: suona in un Sol Synth a parte
    void render (const Entry& entry)
    {
        SolSynthProcessor other;
        other.setRateAndBufferSizeDetails (SynthRender::sampleRateOf (owner.synth), 512);

        if (entry.factory != nullptr)
            SynthDesign::apply (other, entry.factory->values, entry.factory->name, entry.factory->category);
        else if (! SynthLibrary::loadMine (other, entry.file))
            return;

        juce::MouseCursor::showWaitCursor();
        const auto file = SynthRender::renderToFile (other, { 60 }, SynthRender::folder());
        juce::MouseCursor::hideWaitCursor();

        if (file != juce::File())
            owner.rendered ({ file });
    }

    void rename (const juce::File& file)
    {
        nameWindow = std::make_unique<juce::AlertWindow> ("Rename", "The new name of the sound:", juce::MessageBoxIconType::NoIcon, this);
        nameWindow->addTextEditor ("name", file.getFileNameWithoutExtension(), "Name");
        nameWindow->addButton ("Rename", 1, juce::KeyPress (juce::KeyPress::returnKey));
        nameWindow->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        nameWindow->enterModalState (true, juce::ModalCallbackFunction::create ([this, file] (int result)
        {
            const auto name = nameWindow != nullptr ? nameWindow->getTextEditorContents ("name").trim() : juce::String();
            nameWindow.reset();
            auto renamed = file;

            if (result == 1 && name.isNotEmpty() && SynthLibrary::rename (renamed, name))
                reload();
        }));
    }

    SynthEngineView& owner;
    bool showMine = false;
    juce::String category { "ALL" };
    std::unique_ptr<juce::TextButton> factoryButton, mineButton;
    std::vector<std::unique_ptr<juce::TextButton>> categoryButtons;
    juce::TextEditor search;
    juce::ListBox list;
    std::vector<Entry> entries;
    std::vector<const Entry*> shown;
    std::unique_ptr<juce::AlertWindow> nameWindow;
};

//==============================================================================

SynthEngineView::SynthEngineView (SolSynthProcessor& synthToEdit) : synth (synthToEdit)
{
    using Chip = Module::Chip;
    using Knob = SynthLook::ParamKnob;
    auto& s = synth;

    titleLabel.setText ("SOL SYNTH ENGINE", juce::dontSendNotification);
    titleLabel.setFont (juce::FontOptions (15.0f, juce::Font::bold).withKerningFactor (0.25f));
    titleLabel.setColour (juce::Label::textColourId, juce::Colours::white);
    titleLabel.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (titleLabel);

    scope = std::make_unique<SynthLook::Scope> (synth);
    addAndMakeVisible (*scope);

    // Un pulsantino che sceglie un valore di un parametro a scelta (o accende e spegne un sì / no)
    auto choice = [&s] (const char* text, juce::String id, int index)
    {
        return Chip { text, [&s, id, index] { return juce::roundToInt (SynthLook::parameter (s, id)) == index; },
                      [&s, id, index] { SynthLook::setParameter (s, id, (float) index); } };
    };

    auto toggle = [&s] (const char* text, juce::String id)
    {
        return Chip { text, [&s, id] { return SynthLook::parameter (s, id) >= 0.5f; },
                      [&s, id] { SynthLook::setParameter (s, id, SynthLook::parameter (s, id) >= 0.5f ? 0.0f : 1.0f); } };
    };

    auto knob = [&s] (const char* id, const char* name, std::function<bool()> shown = {})
    {
        return std::make_unique<Knob> (s, id, name, false, std::move (shown));
    };

    auto isWave = [&s] (const char* id, Waveform wave) { return [&s, id, wave] { return juce::roundToInt (SynthLook::parameter (s, id)) == (int) wave; }; };

    // La lucina di uno strato: spento, il suo volume si ricorda per quando si riaccende
    auto levelSwitch = [this] (const char* id, float fallback)
    {
        return std::make_pair (std::function<bool()> ([this, id] { return SynthLook::parameter (synth, id) > 0.0f; }),
                               std::function<void (bool)> ([this, id, fallback] (bool on)
                               {
                                   if (! on)
                                       remembered[id] = SynthLook::parameter (synth, id);

                                   SynthLook::setParameter (synth, id, on ? (remembered.count (id) > 0 && remembered[id] > 0.0f ? remembered[id] : fallback) : 0.0f);
                               }));
    };

    // --- OSC 1 ---
    {
        std::vector<std::unique_ptr<Knob>> knobs;
        knobs.push_back (knob ("osc1Level", "Level"));
        knobs.push_back (knob ("osc1Octave", "Octave"));
        knobs.push_back (knob ("unison", "Unison"));
        knobs.push_back (knob ("detune", "Detune", [&s] { return SynthLook::parameter (s, "unison") > 1.5f; }));
        knobs.push_back (knob ("pulseWidth", "PW", isWave ("waveform", Waveform::square)));
        knobs.push_back (knob ("osc1Position", "Position", isWave ("waveform", Waveform::table)));
        auto [on, setOn] = levelSwitch ("osc1Level", 1.0f);
        auto module = std::make_unique<Module> ("OSC 1", SolColours::accentLight,
            std::vector<Chip> { choice ("SIN", "waveform", 0), choice ("TRI", "waveform", 1), choice ("SAW", "waveform", 2),
                                choice ("SQR", "waveform", 3), choice ("WT", "waveform", 4) },
            std::move (knobs), on, setOn);
        module->setExtra (std::make_unique<TableBox> (synth, "osc1Table"), 22, isWave ("waveform", Waveform::table));
        topRow.push_back (std::move (module));
    }

    // --- OSC 2 ---
    {
        std::vector<std::unique_ptr<Knob>> knobs;
        knobs.push_back (knob ("osc2Level", "Level"));
        knobs.push_back (knob ("osc2Semitones", "Semi"));
        knobs.push_back (knob ("osc2Cents", "Fine"));
        knobs.push_back (knob ("fm", "FM"));
        knobs.push_back (knob ("pulseWidth", "PW", isWave ("osc2Wave", Waveform::square)));
        knobs.push_back (knob ("osc2Position", "Position", isWave ("osc2Wave", Waveform::table)));
        auto [on, setOn] = levelSwitch ("osc2Level", 0.6f);
        auto module = std::make_unique<Module> ("OSC 2", SolColours::accentLight,
            std::vector<Chip> { choice ("SIN", "osc2Wave", 0), choice ("TRI", "osc2Wave", 1), choice ("SAW", "osc2Wave", 2),
                                choice ("SQR", "osc2Wave", 3), choice ("WT", "osc2Wave", 4), toggle ("SYNC", "osc2Sync"), toggle ("RING", "osc2Ring") },
            std::move (knobs), on, setOn);
        module->setExtra (std::make_unique<TableBox> (synth, "osc2Table"), 22, isWave ("osc2Wave", Waveform::table));
        topRow.push_back (std::move (module));
    }

    // --- SUB / NOISE ---
    {
        std::vector<std::unique_ptr<Knob>> knobs;
        knobs.push_back (knob ("sub", "Sub"));
        knobs.push_back (knob ("noise", "Noise"));
        knobs.push_back (knob ("noiseColor", "Color"));
        topRow.push_back (std::make_unique<Module> ("SUB / NOISE", SolColours::magenta,
            std::vector<Chip> { choice ("-1 OCT", "subOctave", 0), choice ("-2 OCT", "subOctave", 1) }, std::move (knobs),
            [this] { return SynthLook::parameter (synth, "sub") > 0.0f || SynthLook::parameter (synth, "noise") > 0.0f; },
            [this] (bool on)
            {
                if (! on)
                {
                    remembered["sub"] = SynthLook::parameter (synth, "sub");
                    remembered["noise"] = SynthLook::parameter (synth, "noise");
                }

                SynthLook::setParameter (synth, "sub", on ? (remembered.count ("sub") > 0 ? remembered["sub"] : 0.5f) : 0.0f);
                SynthLook::setParameter (synth, "noise", on && remembered.count ("noise") > 0 ? remembered["noise"] : 0.0f);
            }));
    }

    // --- FILTER, con la sua curva ---
    {
        std::vector<std::unique_ptr<Knob>> knobs;
        knobs.push_back (knob ("cutoff", "Cutoff"));
        knobs.push_back (knob ("resonance", "Reso"));
        knobs.push_back (knob ("filterEnv", "Env"));
        knobs.push_back (knob ("keyTrack", "Key"));
        auto module = std::make_unique<Module> ("FILTER", SolColours::accentLight,
            std::vector<Chip> { choice ("LP 24", "filterType", 1), choice ("LP 12", "filterType", 2), choice ("HP", "filterType", 3), choice ("BP", "filterType", 4) },
            std::move (knobs),
            [this] { return SynthLook::parameter (synth, "filterType") > 0.5f; },
            [this] (bool on)
            {
                if (! on)
                    remembered["filterType"] = SynthLook::parameter (synth, "filterType");

                SynthLook::setParameter (synth, "filterType", on ? (remembered.count ("filterType") > 0 ? remembered["filterType"] : 1.0f) : 0.0f);
            });
        module->setExtra (std::make_unique<FilterCurve> (synth), 44);
        topRow.push_back (std::move (module));
    }

    // --- Gli inviluppi, disegnati ---
    auto envelope = [&] (const char* title, juce::StringArray ids)
    {
        std::vector<std::unique_ptr<Knob>> knobs;
        knobs.push_back (knob (ids[0].toRawUTF8(), "Attack"));
        knobs.push_back (knob (ids[1].toRawUTF8(), "Decay"));
        knobs.push_back (knob (ids[2].toRawUTF8(), "Sustain"));
        knobs.push_back (knob (ids[3].toRawUTF8(), "Release"));
        auto module = std::make_unique<Module> (title, SolColours::accentLight, std::vector<Chip> {}, std::move (knobs));
        module->setExtra (std::make_unique<EnvelopeCurve> (synth, ids), 44);
        return module;
    };

    bottomRow.push_back (envelope ("AMP ENV", { "attack", "decay", "sustain", "release" }));
    bottomRow.push_back (envelope ("FILTER ENV", { "filterAttack", "filterDecay", "filterSustain", "filterRelease" }));

    // --- VOICE e OUT ---
    {
        std::vector<std::unique_ptr<Knob>> knobs;
        knobs.push_back (knob ("glide", "Glide", [&s] { return SynthLook::parameter (s, "voiceMode") > 0.5f; }));
        knobs.push_back (knob ("velocity", "Velocity"));
        bottomRow.push_back (std::make_unique<Module> ("VOICE", SolColours::accentLight,
            std::vector<Chip> { choice ("POLY", "voiceMode", 0), choice ("MONO", "voiceMode", 1), choice ("LEGATO", "voiceMode", 2) }, std::move (knobs)));
    }

    {
        std::vector<std::unique_ptr<Knob>> knobs;
        knobs.push_back (knob ("drive", "Drive"));
        knobs.push_back (knob ("width", "Width"));
        knobs.push_back (knob ("volume", "Volume"));
        bottomRow.push_back (std::make_unique<Module> ("OUT", SolColours::accentLight, std::vector<Chip> {}, std::move (knobs)));
    }

    // --- MOD: le modulazioni viola ---
    auto onOff = [&s] (const juce::String& id)
    {
        return std::make_pair (std::function<bool()> ([&s, id] { return SynthLook::parameter (s, id) >= 0.5f; }),
                               std::function<void (bool)> ([&s, id] (bool on) { SynthLook::setParameter (s, id, on ? 1.0f : 0.0f); }));
    };

    // Toccare un pulsantino di una modulazione spenta la accende
    auto lighting = [&s] (Chip chip, const juce::String& onId)
    {
        auto click = chip.click;
        chip.click = [&s, click, onId] { click(); SynthLook::setParameter (s, onId, 1.0f); };
        return chip;
    };

    for (int i = 1; i <= 2; ++i)
    {
        const auto prefix = "lfo" + juce::String (i);
        const auto onId = prefix + "On";
        const auto shapeId = prefix + "Shape", syncId = prefix + "Sync", retrigId = prefix + "Retrig";

        std::vector<std::unique_ptr<Knob>> knobs;
        knobs.push_back (std::make_unique<Knob> (s, prefix + "Rate", "Rate", false, [&s, syncId] { return SynthLook::parameter (s, syncId) < 0.5f; }));
        knobs.push_back (std::make_unique<Knob> (s, prefix + "Division", "Rate", false, [&s, syncId] { return SynthLook::parameter (s, syncId) >= 0.5f; }));
        knobs.push_back (std::make_unique<Knob> (s, prefix + "Delay", "Delay"));
        knobs.push_back (std::make_unique<Knob> (s, prefix + "Amount", "Amount"));
        auto [on, setOn] = onOff (onId);
        auto module = std::make_unique<Module> ("LFO " + juce::String (i), SolColours::violet,
            std::vector<Chip> { lighting (choice ("SIN", shapeId, 0), onId), lighting (choice ("TRI", shapeId, 1), onId), lighting (choice ("SAW", shapeId, 2), onId),
                                lighting (choice ("SQR", shapeId, 3), onId), lighting (choice ("S&H", shapeId, 4), onId),
                                lighting (toggle ("SYNC", syncId), onId), lighting (toggle ("RETRIG", retrigId), onId) },
            std::move (knobs), on, setOn);
        module->setExtra (std::make_unique<ModCurve> (synth, prefix, false), 56);
        module->setHeader (std::make_unique<TargetButton> (synth, prefix + "Target"), 150);
        modRow.push_back (std::move (module));
    }

    {
        std::vector<std::unique_ptr<Knob>> knobs;
        knobs.push_back (std::make_unique<Knob> (s, "modEnvAttack", "Attack"));
        knobs.push_back (std::make_unique<Knob> (s, "modEnvDecay", "Decay"));
        knobs.push_back (std::make_unique<Knob> (s, "modEnvAmount", "Amount"));
        auto [on, setOn] = onOff ("modEnvOn");
        auto module = std::make_unique<Module> ("MOD ENV", SolColours::violet, std::vector<Chip> {}, std::move (knobs), on, setOn);
        module->setExtra (std::make_unique<ModCurve> (synth, "modEnv", true), 78);
        module->setHeader (std::make_unique<TargetButton> (synth, "modEnvTarget"), 150);
        modRow.push_back (std::move (module));
    }

    // --- FX: gli effetti, in fila da sinistra a destra ---
    {
        std::vector<std::unique_ptr<Knob>> knobs;
        knobs.push_back (knob ("chorusRate", "Rate"));
        knobs.push_back (knob ("chorusDepth", "Depth"));
        knobs.push_back (knob ("chorusMix", "Mix"));
        auto [on, setOn] = onOff ("chorusOn");
        auto module = std::make_unique<Module> ("CHORUS", SolColours::accentLight,
            std::vector<Chip> { lighting (choice ("I", "chorusMode", 0), "chorusOn"), lighting (choice ("II", "chorusMode", 1), "chorusOn"),
                                lighting (choice ("I+II", "chorusMode", 2), "chorusOn"), lighting (choice ("WIDE", "chorusMode", 3), "chorusOn") },
            std::move (knobs), on, setOn);
        module->setExtra (std::make_unique<ChorusCurve> (synth), 44);
        fxRow.push_back (std::move (module));
    }

    {
        std::vector<std::unique_ptr<Knob>> knobs;
        knobs.push_back (knob ("delayDivision", "Time", [&s] { return SynthLook::parameter (s, "delaySync") >= 0.5f; }));
        knobs.push_back (knob ("delayTime", "Time", [&s] { return SynthLook::parameter (s, "delaySync") < 0.5f; }));
        knobs.push_back (knob ("delayFeedback", "Feedback"));
        knobs.push_back (knob ("delayTone", "Tone"));
        knobs.push_back (knob ("delayMix", "Mix"));
        auto [on, setOn] = onOff ("delayOn");
        auto module = std::make_unique<Module> ("DELAY", SolColours::accentLight,
            std::vector<Chip> { lighting (toggle ("SYNC", "delaySync"), "delayOn"), lighting (toggle ("PING-PONG", "delayPingPong"), "delayOn") },
            std::move (knobs), on, setOn);
        module->setChipMinimumWidth (70);
        module->setExtra (std::make_unique<DelayCurve> (synth), 44);
        fxRow.push_back (std::move (module));
    }

    {
        std::vector<std::unique_ptr<Knob>> knobs;
        knobs.push_back (knob ("spaceSize", "Size"));
        knobs.push_back (knob ("spaceDamp", "Damp"));
        knobs.push_back (knob ("spaceMix", "Mix"));
        auto [on, setOn] = onOff ("spaceOn");
        auto module = std::make_unique<Module> ("SPACE", SolColours::accentLight,
            std::vector<Chip> { lighting (choice ("ROOM", "spaceType", 0), "spaceOn"), lighting (choice ("PLATE", "spaceType", 1), "spaceOn"),
                                lighting (choice ("HALL", "spaceType", 2), "spaceOn") },
            std::move (knobs), on, setOn);
        module->setExtra (std::make_unique<SpaceCurve> (synth), 44);
        fxRow.push_back (std::move (module));
    }

    // --- LAB: il laboratorio delle cose strane, magenta ---
    {
        std::vector<std::unique_ptr<Knob>> knobs;
        knobs.push_back (knob ("root", "Root", [&s] { return SynthLook::parameter (s, "scale") > 0.5f; }));
        knobs.push_back (knob ("spread", "Spread", [&s] { return juce::roundToInt (SynthLook::parameter (s, "scale")) == 6; }));
        knobs.push_back (knob ("drift", "Drift"));
        std::vector<Chip> chips;
        const auto& scales = SolSynthProcessor::scaleNames();

        for (int i = 0; i < scales.size(); ++i)
            chips.push_back (lighting (Chip { scales[i].toUpperCase(), [&s, i] { return juce::roundToInt (SynthLook::parameter (s, "scale")) == i; },
                                              [&s, i] { SynthLook::setParameter (s, "scale", (float) i); } }, "tuningOn"));

        auto [on, setOn] = onOff ("tuningOn");
        auto module = std::make_unique<Module> ("TUNING", SolColours::magenta, std::move (chips), std::move (knobs), on, setOn);
        module->setChipMinimumWidth (60);
        module->setExtra (std::make_unique<TuningCurve> (synth), 44);
        labTop.push_back (std::move (module));
    }

    {
        std::vector<std::unique_ptr<Knob>> knobs;
        knobs.push_back (knob ("wow", "Wow"));
        knobs.push_back (knob ("flutter", "Flutter"));
        knobs.push_back (knob ("age", "Age"));
        auto [on, setOn] = onOff ("tapeOn");
        auto module = std::make_unique<Module> ("TAPE", SolColours::magenta, std::vector<Chip> {}, std::move (knobs), on, setOn);
        module->setExtra (std::make_unique<TapeCurve> (synth), 44);
        labTop.push_back (std::move (module));
    }

    {
        std::vector<std::unique_ptr<Knob>> knobs;
        knobs.push_back (knob ("fold", "Fold"));
        knobs.push_back (knob ("foldShape", "Shape"));
        auto [on, setOn] = onOff ("foldOn");
        auto module = std::make_unique<Module> ("FOLD", SolColours::magenta, std::vector<Chip> {}, std::move (knobs), on, setOn);
        module->setExtra (std::make_unique<FoldCurve> (synth), 44);
        labTop.push_back (std::move (module));
    }

    {
        std::vector<std::unique_ptr<Knob>> knobs;
        knobs.push_back (knob ("bits", "Bits"));
        knobs.push_back (knob ("crushRate", "Rate"));
        knobs.push_back (knob ("crushMix", "Mix"));
        auto [on, setOn] = onOff ("crushOn");
        auto module = std::make_unique<Module> ("CRUSH", SolColours::magenta, std::vector<Chip> {}, std::move (knobs), on, setOn);
        module->setExtra (std::make_unique<CrushCurve> (synth), 44);
        labBottom.push_back (std::move (module));
    }

    {
        std::vector<std::unique_ptr<Knob>> knobs;
        knobs.push_back (knob ("chaos", "Amount"));
        knobs.push_back (knob ("glitch", "Glitch"));
        auto [on, setOn] = onOff ("chaosOn");
        auto module = std::make_unique<Module> ("CHAOS", SolColours::magenta,
            std::vector<Chip> { lighting (toggle ("PITCH", "chaosPitch"), "chaosOn"), lighting (toggle ("CUTOFF", "chaosCutoff"), "chaosOn"),
                                lighting (toggle ("WAVE", "chaosWave"), "chaosOn"), lighting (toggle ("PAN", "chaosPan"), "chaosOn") },
            std::move (knobs), on, setOn);
        module->setChipMinimumWidth (50);
        module->setExtra (std::make_unique<ChaosCurve> (synth), 44);
        labBottom.push_back (std::move (module));
    }

    // --- ARP: l'arpeggiatore e il suo lato strano, DRILL (la stessa lucina: ARP acceso) ---
    {
        std::vector<std::unique_ptr<Knob>> knobs;
        knobs.push_back (knob ("arpRate", "Rate"));
        knobs.push_back (knob ("arpOctaves", "Octaves"));
        knobs.push_back (knob ("arpGate", "Gate"));
        knobs.push_back (knob ("arpSwing", "Swing"));
        std::vector<Chip> chips;
        const auto& modes = SynthArp::modeNames();

        for (int i = 0; i < modes.size(); ++i)
            chips.push_back (lighting (Chip { modes[i].toUpperCase(), [&s, i] { return juce::roundToInt (SynthLook::parameter (s, "arpMode")) == i; },
                                              [&s, i] { SynthLook::setParameter (s, "arpMode", (float) i); } }, "arpOn"));

        chips.push_back (lighting (toggle ("HOLD", "arpHold"), "arpOn"));
        auto [on, setOn] = onOff ("arpOn");
        auto module = std::make_unique<Module> ("ARP", SolColours::accentLight, std::move (chips), std::move (knobs), on, setOn);
        module->setChipMinimumWidth (48);
        module->setExtra (std::make_unique<ArpPatternCurve> (synth), 56);
        arpRow.push_back (std::move (module));
    }

    {
        std::vector<std::unique_ptr<Knob>> knobs;
        knobs.push_back (knob ("arpChance", "Chance"));
        knobs.push_back (knob ("arpRatchet", "Ratchet"));
        knobs.push_back (knob ("arpLeap", "Leap"));
        knobs.push_back (knob ("arpAccent", "Accent"));
        auto [on, setOn] = onOff ("arpOn");
        auto module = std::make_unique<Module> ("DRILL", SolColours::magenta, std::vector<Chip> {}, std::move (knobs), on, setOn);
        module->setExtra (std::make_unique<DrillLane> (synth), 78);
        arpRow.push_back (std::move (module));
    }

    for (auto* row : { &topRow, &bottomRow, &modRow, &fxRow, &labTop, &labBottom, &arpRow })
        for (auto& module : *row)
        {
            module->refresh();
            addAndMakeVisible (*module);
        }

    for (auto* button : { &soundButton, &modButton, &fxButton, &labButton, &arpButton, &libraryButton, &renderButton })
    {
        button->setWantsKeyboardFocus (false);
        button->setColour (juce::TextButton::buttonColourId, SolColours::raised);
        button->setColour (juce::TextButton::buttonOnColourId, SolColours::violetDark);
        button->setColour (juce::TextButton::textColourOffId, SolColours::textDim);
        button->setColour (juce::TextButton::textColourOnId, juce::Colours::white);
        addAndMakeVisible (*button);
    }

    soundButton.setTooltip ("Oscillators, filter, envelopes, voices");
    modButton.setTooltip ("The two LFOs and the MOD ENV: what moves by itself");
    fxButton.setTooltip ("The effects after the sound: chorus, delay, space");
    labButton.setTooltip ("The lab: strange tunings, tape, folding, bit crushing, chaos");
    labButton.setColour (juce::TextButton::buttonOnColourId, SolColours::magenta.darker (0.4f));
    arpButton.setTooltip ("The arpeggiator: hold a chord and it plays by itself, in time. DRILL: the strange side");
    soundButton.onClick = [this] { showPage (0); };
    modButton.onClick = [this] { showPage (1); };
    fxButton.onClick = [this] { showPage (2); };
    labButton.onClick = [this] { showPage (3); };
    arpButton.onClick = [this] { showPage (4); };

    // RENDER e LIBRARY, in alto a destra
    renderButton.setButtonText (juce::String::fromUTF8 ("RENDER \xe2\x96\xbe"));
    renderButton.setTooltip ("The sound in a WAV file, with all its tail: the last note, the last chord, four variations");
    renderButton.onClick = [this] { showRenderMenu(); };
    libraryButton.setTooltip ("All the sounds, Sol Synth's and yours: click one to hear it, drag it onto a track");
    libraryButton.setClickingTogglesState (false);
    libraryButton.onClick = [this] { showLibrary (! library->isVisible()); };

    renderedChip = std::make_unique<RenderedChip>();
    addChildComponent (*renderedChip);
    library = std::make_unique<LibraryDrawer> (*this);
    addChildComponent (*library);

    keyboard = std::make_unique<SynthLook::Keyboard> (synth.keyboard);
    addAndMakeVisible (*keyboard);

    showPage (0);
    startTimerHz (15);
}

void SynthEngineView::showPage (int newPage)
{
    page = juce::jlimit (0, 4, newPage);

    for (auto* row : { &topRow, &bottomRow })
        for (auto& module : *row)
            module->setVisible (page == 0);

    for (auto& module : modRow)
        module->setVisible (page == 1);

    for (auto& module : fxRow)
        module->setVisible (page == 2);

    for (auto* row : { &labTop, &labBottom })
        for (auto& module : *row)
            module->setVisible (page == 3);

    for (auto& module : arpRow)
        module->setVisible (page == 4);

    soundButton.setToggleState (page == 0, juce::dontSendNotification);
    modButton.setToggleState (page == 1, juce::dontSendNotification);
    fxButton.setToggleState (page == 2, juce::dontSendNotification);
    labButton.setToggleState (page == 3, juce::dontSendNotification);
    arpButton.setToggleState (page == 4, juce::dontSendNotification);
    resized();
}

SynthEngineView::~SynthEngineView()
{
    synth.keyboard.allNotesOff (0); // una nota tenuta con il mouse non resta appesa
}

void SynthEngineView::timerCallback()
{
    auto layoutChanged = false;

    for (auto* row : { &topRow, &bottomRow, &modRow, &fxRow, &labTop, &labBottom, &arpRow })
        for (auto& module : *row)
            if (module->isVisible())
                layoutChanged = module->refresh() || layoutChanged;

    if (layoutChanged)
        resized();
}

void SynthEngineView::paint (juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat();
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff12080a), 0.0f, 0.0f, SolColours::window, 0.0f, 140.0f, false));
    g.fillRect (area);

    const auto title = titleLabel.getBounds().toFloat();
    g.setColour (SolColours::accent.withAlpha (0.18f));
    g.fillRoundedRectangle (title.withWidth (title.getWidth() * 0.85f).expanded (4.0f, -4.0f), 6.0f);
    g.setColour (SolColours::accent);
    g.fillRect (title.getX(), title.getBottom() - 2.0f, title.getWidth() * 0.85f, 1.5f);
}

void SynthEngineView::resized()
{
    auto area = getLocalBounds().reduced (10);
    auto header = area.removeFromTop (30);
    titleLabel.setBounds (header.removeFromLeft (210));
    header.removeFromLeft (14);
    for (auto* button : { &soundButton, &modButton, &fxButton, &labButton, &arpButton })
        button->setBounds (header.removeFromLeft (80).reduced (1, 3));

    libraryButton.setBounds (header.removeFromRight (96).reduced (1, 3));
    renderButton.setBounds (header.removeFromRight (96).reduced (1, 3));
    area.removeFromTop (8);

    keyboard->setBounds (area.removeFromBottom (58));
    keyboard->setKeyWidth (std::max (12.0f, (float) area.getWidth() / 36.0f)); // tre ottave a vista
    area.removeFromBottom (8);

    // Il cassetto, sopra le pagine a destra
    library->setBounds (area.withTrimmedLeft (std::max (0, area.getWidth() - 340)));
    library->toFront (false);

    // Quando il display è a posto, il chip dei file fatti va nel suo angolo in alto a sinistra
    const auto placeChip = [this]
    {
        const auto display = scope->getBounds();
        renderedChip->setBounds (display.getX() + 10, display.getY() + 8, std::min (renderedChip->idealWidth(), display.getWidth() - 90), 26);
        renderedChip->toFront (false);
    };

    // Due file di quattro moduli; il display prende quello che resta
    const auto width = (area.getWidth() - 3 * 6) / 4;

    auto heightOf = [width] (const std::vector<std::unique_ptr<Module>>& row)
    {
        auto height = 0;

        for (auto& module : row)
            height = std::max (height, module->preferredHeight (width));

        return height;
    };

    auto place = [width] (std::vector<std::unique_ptr<Module>>& row, juce::Rectangle<int> line)
    {
        for (size_t i = 0; i < row.size(); ++i)
        {
            row[i]->setBounds (i + 1 == row.size() ? line : line.removeFromLeft (width));
            line.removeFromLeft (6);
        }
    };

    // Una fila di moduli tutti larghi uguale, in fondo a quello che resta
    auto placeEven = [&area] (std::vector<std::unique_ptr<Module>>& row)
    {
        const auto each = (area.getWidth() - ((int) row.size() - 1) * 6) / (int) row.size();
        auto height = 0;

        for (auto& module : row)
            height = std::max (height, module->preferredHeight (each));

        auto line = area.removeFromBottom (height);

        for (size_t i = 0; i < row.size(); ++i)
        {
            row[i]->setBounds (i + 1 == row.size() ? line : line.removeFromLeft (each));
            line.removeFromLeft (6);
        }
    };

    if (page > 0)
    {
        // MOD e FX: tre moduli uno accanto all'altro; LAB: tre sopra e due sotto; ARP: due
        if (page == 3)
        {
            placeEven (labBottom);
            area.removeFromBottom (6);
            placeEven (labTop);
        }
        else
        {
            placeEven (page == 1 ? modRow : page == 2 ? fxRow : arpRow);
        }

        area.removeFromBottom (8);
        scope->setBounds (area);
        placeChip();
        return;
    }

    place (bottomRow, area.removeFromBottom (heightOf (bottomRow)));
    area.removeFromBottom (6);
    place (topRow, area.removeFromBottom (heightOf (topRow)));
    area.removeFromBottom (8);
    scope->setBounds (area);
    placeChip();
}

//==============================================================================
// LIBRARY e RENDER

void SynthEngineView::useFactory (const SynthDesign::Preset& preset)
{
    if (onFactoryChosen != nullptr)
        onFactoryChosen (preset);
    else
        SynthDesign::apply (synth, preset.values, preset.name, preset.category);
}

void SynthEngineView::useMine (const juce::File& mine)
{
    if (onMineChosen != nullptr)
        onMineChosen (mine);
    else
        SynthLibrary::loadMine (synth, mine);
}

void SynthEngineView::showLibrary (bool shouldShow)
{
    if (shouldShow)
        library->reload();

    library->setVisible (shouldShow);
    libraryButton.setToggleState (shouldShow, juce::dontSendNotification);
    resized();
}

void SynthEngineView::rendered (const juce::Array<juce::File>& files)
{
    if (files.isEmpty())
    {
        juce::AlertWindow::showAsync (juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::WarningIcon)
                                          .withTitle ("Render not saved").withMessage ("I can't write to " + SynthRender::folder().getFullPathName())
                                          .withButton ("OK", 0).withAssociatedComponent (this), nullptr);
        return;
    }

    renderedChip->setFiles (files);
    renderedChip->setVisible (true);
    resized();

    if (SynthPresets::onPresetsChanged != nullptr) // la Libreria mostra "Sol Synth renders"
        SynthPresets::onPresetsChanged();
}

// Il menu RENDER: l'ultima nota suonata (o C3), l'ultimo accordo, quattro variazioni; la cartella
void SynthEngineView::showRenderMenu()
{
    const auto chord = synth.getArp().lastChord();
    const auto note = chord.isEmpty() ? 60 : chord.getLast();
    auto safeThis = juce::Component::SafePointer<SynthEngineView> (this);
    juce::PopupMenu menu;

    auto run = [safeThis] (std::function<juce::Array<juce::File> (SolSynthProcessor&)> work)
    {
        if (safeThis == nullptr)
            return;

        juce::MouseCursor::showWaitCursor();
        const auto files = work (safeThis->synth);
        juce::MouseCursor::hideWaitCursor();
        safeThis->rendered (files);
    };

    menu.addItem ("Render the last note (" + SynthRender::noteName (note) + ") to WAV", [run, note]
    {
        run ([note] (SolSynthProcessor& s)
        {
            juce::Array<juce::File> files;

            if (const auto file = SynthRender::renderToFile (s, { note }, SynthRender::folder()); file != juce::File())
                files.add (file);

            return files;
        });
    });

    juce::StringArray names;

    for (auto n : chord)
        names.add (SynthRender::noteName (n));

    menu.addItem ("Render the last chord to WAV" + (chord.size() > 1 ? " (" + names.joinIntoString (" ") + ")" : juce::String()), chord.size() > 1, false, [run, chord]
    {
        run ([chord] (SolSynthProcessor& s)
        {
            juce::Array<juce::File> files;

            if (const auto file = SynthRender::renderToFile (s, chord, SynthRender::folder()); file != juce::File())
                files.add (file);

            return files;
        });
    });

    menu.addItem ("Render 4 variations of " + SynthRender::noteName (note) + " (each one a bit different)", [run, note]
    {
        run ([note] (SolSynthProcessor& s)
        {
            juce::Random random;
            return SynthRender::renderVariations (s, note, 4, SynthRender::folder(), random);
        });
    });

    menu.addSeparator();
    menu.addItem ("Open the folder of the renders", [] { SynthRender::folder().createDirectory(); SynthRender::folder().revealToUser(); });
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&renderButton));
}

//==============================================================================

namespace
{
    juce::Rectangle<int> lastEngineBounds; // dov'era la finestra l'ultima volta (finché Sol DAW è aperto)
}

SynthEngineWindow::SynthEngineWindow (SolSynthProcessor& synth, juce::Component& placeNear)
    : juce::DocumentWindow ("Sol Synth ENGINE", SolColours::window, juce::DocumentWindow::closeButton),
      view (synth),
      zoom (ZoomHost::sized (view, 920, 680))
{
    setUsingNativeTitleBar (true);
    setResizable (true, false);
    setResizeLimits (736, 544, 4000, 3000); // più piccola si ingrandisce e rimpicciolisce senza scatti
    setContentNonOwned (&zoom, true);

    if (! lastEngineBounds.isEmpty())
        setBounds (lastEngineBounds);
    else
    {
        const auto size = zoom.sizeAt (zoom.startScale (placeNear, 0.75f, 0.8f));
        centreAroundComponent (&placeNear, size.getWidth(), size.getHeight());
    }

    setAlwaysOnTop (true);
    setVisible (true);
}

SynthEngineWindow::~SynthEngineWindow()
{
    lastEngineBounds = getBounds();
}

void SynthEngineWindow::closeButtonPressed()
{
    if (onCloseRequested != nullptr)
        onCloseRequested();
}
