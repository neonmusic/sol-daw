#include "DrumEngine.h"
#include "../SolColours.h"
#include "DrumWavetables.h"
#include "DrumSpace.h"
#include "DrumRender.h"
#include "../LibraryPanel.h"

namespace
{
    using Custom = DrumSounds::Custom;
    using Wave = DrumSounds::Recipe::Wave;

    const juce::Colour toneOne { 0xffff5a60 }, toneTwo { 0xffff9a9e }, noiseColour { 0xffe07cff }, clickColour { 0xffffffff };
    const juce::Colour scopeBackground { 0xff050507 };

    // Un rettangolo con gli angoli in alto a sinistra e in basso a destra tagliati, come i pannelli degli effetti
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

    // I valori come si leggono sotto le manopole
    juce::String hertz (double value)   { return value >= 1000.0 ? juce::String (value / 1000.0, value >= 10000.0 ? 0 : 1) + " kHz" : juce::String (juce::roundToInt (value)) + " Hz"; }
    juce::String seconds (double value) { return value < 1.0 ? juce::String (juce::roundToInt (value * 1000.0)) + " ms" : juce::String (value, 2) + " s"; }
    juce::String percent (double value) { return juce::String (juce::roundToInt (value * 100.0)) + " %"; }
    juce::String times (double value)   { return juce::String (value, value < 10.0 ? 1 : 0) + "x"; }

    // La pila delle onde di una tabella: le forme una dietro l'altra in profondità, quella che suona (position) accesa
    // di viola, e la linea rossa tratteggiata fino a dove la porta lo Sweep
    void paintTableStack (juce::Graphics& g, juce::Rectangle<float> area, int table, float position, float sweep)
    {
        constexpr int frames = 10, points = 72;
        std::vector<float> frame ((size_t) DrumWavetables::frameSize);
        const auto depthX = area.getWidth() * 0.2f, depthY = area.getHeight() * 0.42f;
        const auto waveWidth = area.getWidth() - depthX - 6.0f, waveHeight = (area.getHeight() - depthY) * 0.42f;

        auto pathAt = [&] (float where)
        {
            DrumWavetables::frameAt (table, where, frame.data());
            const auto x0 = area.getX() + 3.0f + depthX * where;
            const auto middle = area.getBottom() - waveHeight - 3.0f - depthY * where;
            juce::Path path;

            for (int i = 0; i <= points; ++i)
            {
                const auto value = frame[(size_t) (i * (DrumWavetables::frameSize - 1) / points)];
                const juce::Point<float> point (x0 + waveWidth * (float) i / points, middle - value * waveHeight);
                i == 0 ? path.startNewSubPath (point) : path.lineTo (point);
            }

            return std::make_pair (path, juce::Point<float> (x0 + waveWidth, middle));
        };

        for (int i = frames - 1; i >= 0; --i)
        {
            const auto where = (float) i / (frames - 1);
            g.setColour (SolColours::violet.withAlpha (0.14f + 0.3f * (1.0f - where)));
            g.strokePath (pathAt (where).first, juce::PathStrokeType (1.0f));
        }

        const auto start = pathAt (position);
        const auto end = pathAt (juce::jlimit (0.0f, 1.0f, position + sweep));

        if (std::abs (sweep) > 0.005f)
        {
            juce::Path line;
            line.startNewSubPath (start.second);
            line.lineTo (end.second);
            juce::Path dashed;
            const float dashes[] { 3.0f, 3.0f };
            juce::PathStrokeType (1.2f).createDashedStroke (dashed, line, dashes, 2);
            g.setColour (SolColours::accentLight);
            g.fillPath (dashed);
            g.setColour (SolColours::violet.withAlpha (0.55f));
            g.strokePath (end.first, juce::PathStrokeType (1.0f));
        }

        g.setColour (SolColours::violet.withAlpha (0.4f));
        g.strokePath (start.first, juce::PathStrokeType (4.0f));
        g.setColour (juce::Colour (0xffe9dcff));
        g.strokePath (start.first, juce::PathStrokeType (1.6f));
    }

    // Una voce del menu delle tabelle: la pila disegnata e il nome
    class TableMenuItem final : public juce::PopupMenu::CustomComponent
    {
    public:
        TableMenuItem (int tableIndex, bool isChosen) : table (tableIndex), chosen (isChosen) {}

        void getIdealSize (int& width, int& height) override
        {
            width = 200;
            height = 44;
        }

        void paint (juce::Graphics& g) override
        {
            const auto area = getLocalBounds().toFloat();
            g.setColour (isItemHighlighted() ? SolColours::raisedLight : SolColours::raised);
            g.fillRect (area);

            if (chosen)
            {
                g.setColour (SolColours::violet);
                g.drawRect (area.reduced (1.0f), 1.0f);
            }

            paintTableStack (g, area.withWidth (96.0f).reduced (4.0f, 3.0f), table, 0.5f, 0.0f);
            g.setColour (chosen ? juce::Colours::white : SolColours::text);
            g.setFont (juce::FontOptions (13.0f, chosen ? juce::Font::bold : juce::Font::plain));
            g.drawText (DrumWavetables::names()[table], area.withTrimmedLeft (106.0f), juce::Justification::centredLeft, false);
        }

    private:
        int table;
        bool chosen;
    };

    // Una modulazione nel tempo del colpo (per disegnarla): LFO da -1 a 1, ENV da 0 a 1 (senza Amount)
    float modValueAt (const DrumSounds::Recipe::Mod& mod, double t, double bpm)
    {
        using Mod = DrumSounds::Recipe::Mod;

        if (mod.source == Mod::Source::envelope)
            return t < mod.attack ? (float) (t / std::max (0.0005f, mod.attack))
                                  : (float) std::pow (0.01, (t - mod.attack) / std::max (0.001f, mod.decay));

        const auto& divisions = DrumSounds::syncDivisions();
        const auto hz = mod.sync ? bpm / 60.0 / divisions[(size_t) juce::jlimit (0, (int) divisions.size() - 1, mod.division)].beats : (double) mod.rate;
        const auto cycles = t * hz;
        const auto p = cycles - std::floor (cycles);

        switch (mod.shape)
        {
            case Mod::Shape::triangle: return (float) (p < 0.25 ? 4.0 * p : p < 0.75 ? 2.0 - 4.0 * p : 4.0 * p - 4.0);
            case Mod::Shape::square:   return p < 0.5 ? 1.0f : -1.0f;
            case Mod::Shape::random:   return juce::Random ((juce::int64) std::floor (cycles) * 7919 + 17).nextFloat() * 2.0f - 1.0f;
            case Mod::Shape::sine:     break;
        }

        return (float) std::sin (juce::MathConstants<double>::twoPi * p);
    }

    // La curva di una modulazione in un rettangolo, per seconds secondi: la linea viola con il suo alone
    void paintModCurve (juce::Graphics& g, juce::Rectangle<float> area, const DrumSounds::Recipe::Mod& mod, double seconds, double bpm,
                        float alpha, bool dashed = false)
    {
        juce::Path path;
        const auto middle = area.getCentreY(), half = area.getHeight() * 0.45f;
        const auto steps = std::max (2, (int) area.getWidth());

        for (int x = 0; x <= steps; ++x)
        {
            const auto t = seconds * x / steps;
            const auto value = juce::jlimit (-1.0f, 1.0f, modValueAt (mod, t, bpm) * mod.amount);
            const juce::Point<float> point (area.getX() + area.getWidth() * (float) x / (float) steps, middle - value * half);
            x == 0 ? path.startNewSubPath (point) : path.lineTo (point);
        }

        // Sul display, tratteggiata: non si confonde con il colpo
        if (dashed)
        {
            juce::Path dashes;
            const float pattern[] { 5.0f, 4.0f };
            juce::PathStrokeType (1.2f).createDashedStroke (dashes, path, pattern, 2);
            g.setColour (juce::Colour (0xffd9c2ff).withAlpha (alpha));
            g.fillPath (dashes);
            return;
        }

        g.setColour (SolColours::violet.withAlpha (0.3f * alpha));
        g.strokePath (path, juce::PathStrokeType (4.0f));
        g.setColour (juce::Colour (0xffd9c2ff).withAlpha (alpha));
        g.strokePath (path, juce::PathStrokeType (1.2f));
    }

    // Le prime tre lettere del nome, per il Tracker
    juce::String shortNameOf (const juce::String& name)
    {
        juce::String letters;

        for (auto character : name)
            if (juce::CharacterFunctions::isLetterOrDigit (character) && letters.length() < 3)
                letters << juce::String::charToString (character);

        return letters.toUpperCase().paddedRight (' ', 3);
    }
}

//==============================================================================
// Una manopola di ENGINE: legge e scrive un pezzo del suono (Def)

class DrumEngineView::Knob final : public juce::Component
{
public:
    struct Def
    {
        juce::String name;
        double minimum = 0.0, maximum = 1.0, centre = 0.0; // centre: il valore a metà corsa (0: lineare)
        std::function<double (const Custom&)> get = {};
        std::function<void (Custom&, double)> set = {};
        std::function<juce::String (double)> text = {};
        std::function<bool (const Custom&)> enabled = {};
        double interval = 0.0;
        std::function<bool (const Custom&)> shown = {}; // vuoto: sempre (le manopole del wavetable solo con WT)
        bool newRow = false;                            // comincia una riga nuova (le tre del wavetable stanno insieme)
    };

    bool startsRow() const { return def.newRow; }

    bool isShown() const { return def.shown == nullptr || def.shown (owner.sound()); }

    Knob (DrumEngineView& ownerView, Def definition) : owner (ownerView), def (std::move (definition))
    {
        juce::NormalisableRange<double> range (def.minimum, def.maximum, def.interval);

        if (def.centre > def.minimum && def.centre < def.maximum)
            range.setSkewForCentre (def.centre);

        slider.setNormalisableRange (range);
        slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        slider.setTextBoxStyle (juce::Slider::TextBoxBelow, true, 50, 14);
        slider.setWantsKeyboardFocus (false);
        slider.textFromValueFunction = [this] (double value) { return def.text != nullptr ? def.text (value) : juce::String (value, 2); };
        slider.onValueChange = [this]
        {
            if (updating)
                return;

            def.set (owner.sound(), slider.getValue());
            owner.changed (false);
        };
        slider.onDragEnd = [this] { owner.played(); };
        addAndMakeVisible (slider);

        label.setText (def.name, juce::dontSendNotification);
        label.setJustificationType (juce::Justification::centred);
        label.setFont (juce::FontOptions (10.0f));
        label.setColour (juce::Label::textColourId, SolColours::textDim);
        label.setInterceptsMouseClicks (false, false);
        addAndMakeVisible (label);
    }

    void refresh()
    {
        const juce::ScopedValueSetter<bool> quiet (updating, true);
        slider.setValue (def.get (owner.sound()), juce::dontSendNotification);
        slider.updateText();
        const auto on = def.enabled == nullptr || def.enabled (owner.sound());
        slider.setEnabled (on);
        slider.setAlpha (on ? 1.0f : 0.4f);
    }

    void resized() override
    {
        auto area = getLocalBounds();
        label.setBounds (area.removeFromBottom (12));
        slider.setBounds (area);
    }

    static constexpr int width = 50, height = 68;

private:
    DrumEngineView& owner;
    Def def;
    juce::Slider slider;
    juce::Label label;
    bool updating = false;
};

//==============================================================================
// Un modulo: un pannello con gli angoli tagliati, il titolo, la lucina (gli strati si accendono e si spengono), i
// pulsantini (la forma d'onda, il tipo di filtro...) e le manopole

class DrumEngineView::Module final : public juce::Component
{
public:
    struct Chip
    {
        juce::String text;
        std::function<bool (const Custom&)> isOn;
        std::function<void (Custom&)> click;
    };

    // Un pezzo in più fra i pulsanti e le manopole (la pila delle onde del wavetable), quando serve
    void setExtra (std::unique_ptr<juce::Component> component, int height, std::function<bool (const Custom&)> shownWhen)
    {
        extra = std::move (component);
        extraHeight = height;
        extraShown = std::move (shownWhen);
        addChildComponent (*extra);
    }

    Module (DrumEngineView& ownerView, juce::String titleText, juce::Colour moduleColour, std::vector<Chip> chipList,
            std::vector<Knob::Def> knobList, std::function<bool (const Custom&)> isOnFunction = {},
            std::function<void (Custom&, bool)> setOnFunction = {})
        : owner (ownerView), title (std::move (titleText)), colour (moduleColour), chips (std::move (chipList)),
          isOn (std::move (isOnFunction)), setOn (std::move (setOnFunction))
    {
        for (size_t i = 0; i < chips.size(); ++i)
        {
            auto button = std::make_unique<juce::TextButton> (chips[i].text);
            button->setWantsKeyboardFocus (false);
            button->setColour (juce::TextButton::buttonColourId, SolColours::raised);
            button->setColour (juce::TextButton::buttonOnColourId, SolColours::accentDark);
            button->setColour (juce::TextButton::textColourOffId, SolColours::textDim);
            button->setColour (juce::TextButton::textColourOnId, juce::Colours::white);
            button->onClick = [this, i]
            {
                chips[i].click (owner.sound());
                owner.changed (true);
            };
            addAndMakeVisible (*button);
            chipButtons.push_back (std::move (button));
        }

        for (auto& def : knobList)
        {
            knobs.push_back (std::make_unique<Knob> (owner, std::move (def)));
            addAndMakeVisible (*knobs.back());
        }
    }

    int knobCount() const
    {
        return (int) std::count_if (knobs.begin(), knobs.end(), [] (const auto& knob) { return knob->isShown(); });
    }

    // Quanto deve essere largo almeno: le manopole in fila, i pulsantini leggibili ("NOTCH")
    int minimumWidth() const
    {
        return std::max (std::max (1, knobCount()) * Knob::width, (int) chipButtons.size() * 44) + 12;
    }

    // true se cambia quello che si vede (le manopole del wavetable): la finestra si ridispone
    bool refresh()
    {
        auto layoutChanged = false;

        for (size_t i = 0; i < chips.size(); ++i)
            chipButtons[i]->setToggleState (chips[i].isOn (owner.sound()), juce::dontSendNotification);

        for (auto& knob : knobs)
        {
            knob->refresh();
            layoutChanged = layoutChanged || knob->isShown() != knob->isVisible();
            knob->setVisible (knob->isShown());
        }

        if (extra != nullptr)
        {
            const auto visible = extraShown (owner.sound());
            layoutChanged = layoutChanged || visible != extra->isVisible();
            extra->setVisible (visible);
            extra->repaint();
        }

        const auto lit = isOn == nullptr || isOn (owner.sound());

        for (auto& knob : knobs)
            knob->setAlpha (lit ? 1.0f : 0.45f);

        repaint();

        if (layoutChanged)
            resized();

        return layoutChanged;
    }

    void paint (juce::Graphics& g) override
    {
        const auto area = getLocalBounds().toFloat().reduced (0.5f);
        const auto shape = chamfered (area, 9.0f);
        const auto lit = isOn == nullptr || isOn (owner.sound());

        g.setGradientFill (juce::ColourGradient (SolColours::raised, 0.0f, area.getY(), SolColours::panel, 0.0f, area.getBottom(), false));
        g.fillPath (shape);
        g.setColour (colour.withAlpha (lit ? 0.45f : 0.18f));
        g.strokePath (shape, juce::PathStrokeType (1.0f));

        // La riga di colore in alto, con un filo di luce
        const auto stripe = juce::Rectangle<float> (area.getX() + 9.0f, area.getY(), area.getWidth() - 9.0f, 2.0f);
        g.setColour (colour.withAlpha (lit ? 0.3f : 0.1f));
        g.fillRect (stripe.expanded (0.0f, 2.0f));
        g.setColour (colour.withAlpha (lit ? 1.0f : 0.35f));
        g.fillRect (stripe);

        // La lucina e il titolo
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
        area.removeFromTop (24);

        if (! chipButtons.empty())
        {
            auto row = area.removeFromTop (18);
            const auto chipWidth = std::min (52, row.getWidth() / (int) chipButtons.size());

            for (auto& button : chipButtons)
                button->setBounds (row.removeFromLeft (chipWidth).reduced (1, 0));

            area.removeFromTop (4);
        }

        if (extra != nullptr && extra->isVisible())
        {
            extra->setBounds (area.removeFromTop (extraHeight));
            area.removeFromTop (2);
        }

        // Le manopole che si vedono, in righe centrate
        std::vector<Knob*> visible;

        for (auto& knob : knobs)
            if (knob->isShown())
                visible.push_back (knob.get());

        for (const auto& row : rowsOf (visible, area.getWidth()))
        {
            auto line = area.removeFromTop (Knob::height);
            line = line.withSizeKeepingCentre ((int) row.size() * Knob::width, Knob::height);

            for (auto* knob : row)
                knob->setBounds (line.removeFromLeft (Knob::width));
        }
    }

    // Le manopole in righe: quante ne stanno nella larghezza, e una riga nuova dove una lo chiede
    static std::vector<std::vector<Knob*>> rowsOf (const std::vector<Knob*>& knobs, int width)
    {
        const auto perRow = std::max (1, width / Knob::width);
        std::vector<std::vector<Knob*>> rows;

        for (auto* knob : knobs)
        {
            if (rows.empty() || (int) rows.back().size() >= perRow || (knob->startsRow() && ! rows.back().empty()))
                rows.emplace_back();

            rows.back().push_back (knob);
        }

        return rows;
    }

    // La lucina accende e spegne lo strato
    void mouseDown (const juce::MouseEvent& event) override
    {
        if (setOn != nullptr && event.y < 24 && event.x < 40)
        {
            setOn (owner.sound(), ! isOn (owner.sound()));
            owner.changed (true);
        }
    }

    int preferredHeight (int width) const
    {
        std::vector<Knob*> visible;

        for (auto& knob : knobs)
            if (knob->isShown())
                visible.push_back (knob.get());

        const auto rows = (int) rowsOf (visible, width - 12).size();
        const auto withExtra = extra != nullptr && extraShown (owner.sound()) ? extraHeight + 2 : 0;
        return 24 + (chipButtons.empty() ? 0 : 22) + withExtra + rows * Knob::height + 6;
    }

private:
    DrumEngineView& owner;
    juce::String title;
    juce::Colour colour;
    std::vector<Chip> chips;
    std::vector<std::unique_ptr<juce::TextButton>> chipButtons;
    std::vector<std::unique_ptr<Knob>> knobs;
    std::function<bool (const Custom&)> isOn;
    std::function<void (Custom&, bool)> setOn;
    std::unique_ptr<juce::Component> extra;
    std::function<bool (const Custom&)> extraShown;
    int extraHeight = 0;
};

//==============================================================================
// Nel modulo di un tono con l'onda WT: la pila delle onde della sua tabella

// Un clic ci apre sopra il menu delle tabelle disegnate; il nome della tabella sta in alto a destra
class TableStackView final : public juce::Component,
                             public juce::SettableTooltipClient
{
public:
    TableStackView (DrumEngineView& ownerView, bool forSecond, std::function<void (juce::Component&)> openMenu)
        : owner (ownerView), second (forSecond), menu (std::move (openMenu))
    {
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
        setTooltip ("Click: choose the wavetable");
    }

    void paint (juce::Graphics& g) override
    {
        const auto area = getLocalBounds().toFloat();
        const auto shape = chamfered (area, 6.0f);
        g.setColour (scopeBackground);
        g.fillPath (shape);
        g.setColour (isMouseOver() ? SolColours::violet : SolColours::violetDark.withAlpha (0.6f));
        g.strokePath (shape, juce::PathStrokeType (1.0f));

        const auto& table = second ? owner.sound().recipe.secondTable : owner.sound().recipe.bodyTable;
        paintTableStack (g, area.reduced (4.0f, 2.0f), table.index, table.position, table.sweep);

        g.setColour (juce::Colours::white);
        g.setFont (juce::FontOptions (10.0f, juce::Font::bold).withKerningFactor (0.1f));
        g.drawText (DrumWavetables::names()[table.index].toUpperCase() + juce::String::fromUTF8 (" \xe2\x96\xbe"), area.reduced (6.0f, 3.0f),
                    juce::Justification::topRight, false);
    }

    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override  { repaint(); }
    void mouseDown (const juce::MouseEvent&) override  { menu (*this); }

private:
    DrumEngineView& owner;
    bool second;
    std::function<void (juce::Component&)> menu;
};

//==============================================================================
// Il display: il colpo con la luce viola, le scie delle versioni di prima (più spente), la curva di ogni strato

class DrumEngineView::Scope final : public juce::Component
{
public:
    explicit Scope (DrumEngineView& ownerView) : owner (ownerView) {}

    void setShape (juce::AudioBuffer<float> newShape, double newSeconds)
    {
        if (shapes.empty() || newShape.getNumSamples() != shapes.front().getNumSamples()
            || ! std::equal (newShape.getReadPointer (0), newShape.getReadPointer (0) + newShape.getNumSamples(), shapes.front().getReadPointer (0)))
        {
            shapes.push_front (std::move (newShape));

            while (shapes.size() > 4)
                shapes.pop_back();
        }

        shownSeconds = newSeconds;
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        const auto area = getLocalBounds().toFloat();
        const auto shape = chamfered (area, 10.0f);
        g.setColour (scopeBackground);
        g.fillPath (shape);

        juce::Graphics::ScopedSaveState clip (g);
        g.reduceClipRegion (shape);

        // La griglia, appena visibile
        g.setColour (juce::Colour (0xff14161a));

        for (int i = 1; i < 12; ++i)
            g.drawVerticalLine ((int) (area.getX() + area.getWidth() * (float) i / 12.0f), area.getY(), area.getBottom());

        g.setColour (juce::Colour (0xff1a1d22));
        g.drawHorizontalLine ((int) area.getCentreY(), area.getX(), area.getRight());

        // Le scie: le versioni di prima, sempre più spente; poi il colpo di adesso con il suo alone
        for (int i = (int) shapes.size() - 1; i >= 0; --i)
            paintShape (g, area, shapes[(size_t) i], i);

        paintEnvelopes (g, area);

        // Con l'onda WT su Tone 1: in alto a sinistra la sua onda, dove parte e (più spenta) dove arriva
        if (const auto& r = owner.sound().recipe; r.bodyWave == DrumSounds::Recipe::Wave::table && r.bodyLevel > 0.0f)
        {
            const auto inset = juce::Rectangle<float> (area.getX() + 76.0f, area.getY() + 8.0f, 96.0f, 40.0f);
            g.setColour (juce::Colour (0xff0b0c0f));
            g.fillRect (inset);
            g.setColour (SolColours::violetDark);
            g.drawRect (inset, 1.0f);
            paintTableStack (g, inset.reduced (3.0f, 2.0f), r.bodyTable.index, r.bodyTable.position, r.bodyTable.sweep);
        }

        g.setColour (SolColours::text);
        g.setFont (juce::FontOptions (11.0f, juce::Font::bold).withKerningFactor (0.1f));
        g.drawText (owner.sound().name.toUpperCase() + juce::String::fromUTF8 ("  \xc2\xb7  ") + seconds (shownSeconds),
                    area.reduced (12.0f, 6.0f), juce::Justification::topRight, false);
    }

private:
    void paintShape (juce::Graphics& g, juce::Rectangle<float> area, const juce::AudioBuffer<float>& buffer, int age)
    {
        const auto length = buffer.getNumSamples();

        if (length <= 1)
            return;

        const auto* data = buffer.getReadPointer (0);
        const auto middle = area.getCentreY(), half = area.getHeight() * 0.42f;
        const auto width = (int) area.getWidth();
        juce::Path top, bottom;

        for (int x = 0; x < width; ++x)
        {
            const auto from = (int) ((juce::int64) length * x / width);
            const auto count = std::max (1, (int) ((juce::int64) length * (x + 1) / width) - from);
            const auto range = juce::FloatVectorOperations::findMinAndMax (data + std::min (from, length - 1), std::min (count, length - from));
            const auto px = area.getX() + (float) x;
            const auto high = middle - juce::jlimit (-1.0f, 1.0f, range.getEnd()) * half;
            const auto low = middle - juce::jlimit (-1.0f, 1.0f, range.getStart()) * half;

            if (age == 0)
            {
                // Il colpo di adesso: la colonna piena, viola, con il cuore chiaro
                g.setColour (SolColours::violet.withAlpha (0.18f));
                g.fillRect (px, high - 2.0f, 1.0f, low - high + 4.0f);
                g.setColour (SolColours::violet.withAlpha (0.75f));
                g.fillRect (px, high, 1.0f, std::max (1.0f, low - high));
            }

            if (x == 0)
            {
                top.startNewSubPath (px, high);
                bottom.startNewSubPath (px, low);
            }
            else
            {
                top.lineTo (px, high);
                bottom.lineTo (px, low);
            }
        }

        // Il bordo: chiaro per il colpo di adesso, sempre più spento per le scie
        const auto alpha = age == 0 ? 1.0f : 0.45f - 0.12f * (float) age;
        const auto colour = age == 0 ? juce::Colour (0xffe9dcff) : SolColours::violet;

        for (auto* edge : { &top, &bottom })
        {
            if (age == 0)
            {
                g.setColour (SolColours::violet.withAlpha (0.35f));
                g.strokePath (*edge, juce::PathStrokeType (4.0f));
            }

            g.setColour (colour.withAlpha (std::max (0.05f, alpha)));
            g.strokePath (*edge, juce::PathStrokeType (age == 0 ? 1.2f : 1.0f));
        }
    }

    // La curva di ogni strato acceso: quanto forte è nel tempo (arriva a -40 dB nel suo Decay)
    void paintEnvelopes (juce::Graphics& g, juce::Rectangle<float> area)
    {
        const auto& r = owner.sound().recipe;
        const auto padDecay = (double) owner.drum.parameters.getRawParameterValue (DrumKit::parameterId (owner.getPad(), "decay"))->load();
        const auto stretch = r.decay > 0.0f ? padDecay / r.decay : 1.0;
        const auto total = std::max (0.01, shownSeconds);
        auto labelY = area.getY() + 8.0f;

        auto curve = [&] (bool on, double decaySeconds, juce::Colour colour, const char* name)
        {
            if (! on)
                return;

            juce::Path path;
            const auto bottom = area.getBottom() - 4.0f, height = area.getHeight() - 14.0f;

            for (int x = 0; x <= (int) area.getWidth(); x += 3)
            {
                const auto t = total * x / area.getWidth();
                const auto level = (float) std::pow (0.01, t / std::max (0.001, decaySeconds));
                const auto point = juce::Point<float> (area.getX() + (float) x, bottom - level * height);
                x == 0 ? path.startNewSubPath (point) : path.lineTo (point);
            }

            g.setColour (colour.withAlpha (0.75f));
            g.strokePath (path, juce::PathStrokeType (1.1f));
            g.setFont (juce::FontOptions (9.0f, juce::Font::bold));
            g.drawText (name, juce::Rectangle<float> (area.getX() + 10.0f, labelY, 60.0f, 11.0f), juce::Justification::centredLeft, false);
            labelY += 12.0f;
        };

        const auto tone1 = r.bodySeconds > 0.0f ? r.bodySeconds * stretch : padDecay;
        curve (r.bodyLevel > 0.0f, tone1, toneOne, "TONE 1");
        curve (r.secondLevel > 0.0f, r.secondSeconds > 0.0f ? r.secondSeconds * stretch : tone1, toneTwo, "TONE 2");
        curve (r.noise > 0.0f || r.metal > 0.0f, r.noiseSeconds > 0.0f ? r.noiseSeconds * stretch : padDecay, noiseColour, "NOISE");
        curve (r.click > 0.0f, r.clickSeconds, clickColour, "CLICK");

        // Le modulazioni accese: la loro curva, tratteggiata, sul colpo
        const auto bpm = owner.drum.settingsFor (owner.getPad(), 1.0f).bpm;

        for (size_t i = 0; i < r.mods.size(); ++i)
        {
            if (! r.mods[i].on || std::abs (r.mods[i].amount) < 0.001f)
                continue;

            juce::Graphics::ScopedSaveState state (g);
            paintModCurve (g, area.reduced (0.0f, 10.0f), r.mods[i], total, bpm, 0.7f, true);
            g.setColour (juce::Colour (0xffd9c2ff));
            g.setFont (juce::FontOptions (9.0f, juce::Font::bold));
            g.drawText ("MOD " + juce::String ((int) i + 1), juce::Rectangle<float> (area.getX() + 10.0f, labelY, 60.0f, 11.0f),
                        juce::Justification::centredLeft, false);
            labelY += 12.0f;
        }
    }

    DrumEngineView& owner;
    std::deque<juce::AudioBuffer<float>> shapes;
    double shownSeconds = 0.0;
};

//==============================================================================

//==============================================================================
// GENERATE (pieno, viola che sfuma nel magenta, con l'alone) e MUTATE (scuro, con il bordo rosso)

class DrumEngineView::GlowButton final : public juce::Button
{
public:
    GlowButton (const juce::String& label, bool isFilled) : juce::Button (label), filled (isFilled) {}

    void paintButton (juce::Graphics& g, bool highlighted, bool down) override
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

private:
    bool filled;
};

//==============================================================================
// Una modulazione (MOD 1, MOD 2), viola: la lucina, LFO o ENV, a destra la manopola che muove (il menu); sotto la forma
// dell'LFO e SYNC, la sua curva disegnata e le manopole (Rate, o Attack e Decay, e Amount)

class DrumEngineView::ModModule final : public juce::Component
{
public:
    using Mod = DrumSounds::Recipe::Mod;

    ModModule (DrumEngineView& ownerView, int modIndex) : owner (ownerView), index ((size_t) modIndex)
    {
        auto chip = [this] (const juce::String& text, std::function<bool (const Mod&)> isOn, std::function<void (Mod&)> click)
        {
            auto button = std::make_unique<juce::TextButton> (text);
            button->setWantsKeyboardFocus (false);
            button->setColour (juce::TextButton::buttonColourId, SolColours::raised);
            button->setColour (juce::TextButton::buttonOnColourId, SolColours::violetDark);
            button->setColour (juce::TextButton::textColourOffId, SolColours::textDim);
            button->setColour (juce::TextButton::textColourOnId, juce::Colours::white);
            button->onClick = [this, click]
            {
                auto& m = mod();
                click (m);
                m.on = true; // toccarla la accende
                owner.changed (true);
            };
            addAndMakeVisible (*button);
            chips.push_back ({ std::move (button), std::move (isOn) });
            return chips.back().button.get();
        };

        lfoButton = chip ("LFO", [] (const Mod& m) { return m.source == Mod::Source::lfo; }, [] (Mod& m) { m.source = Mod::Source::lfo; });
        envButton = chip ("ENV", [] (const Mod& m) { return m.source == Mod::Source::envelope; }, [] (Mod& m) { m.source = Mod::Source::envelope; });

        const std::array<std::pair<const char*, Mod::Shape>, 4> shapeList { { { "SIN", Mod::Shape::sine }, { "TRI", Mod::Shape::triangle },
                                                                              { "SQR", Mod::Shape::square }, { "S&H", Mod::Shape::random } } };

        for (const auto& [text, shape] : shapeList)
            shapeButtons.push_back (chip (text, [shape = shape] (const Mod& m) { return m.shape == shape; }, [shape = shape] (Mod& m) { m.shape = shape; }));

        syncButton = chip ("SYNC", [] (const Mod& m) { return m.sync; }, [] (Mod& m) { m.sync = ! m.sync; });
        syncButton->setTooltip ("Rate follows the song tempo (in notes)");
        shapeButtons[3]->setTooltip ("Sample and hold: a new random value every step");

        targetButton.setWantsKeyboardFocus (false);
        targetButton.setTooltip ("What this modulation moves");
        targetButton.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff0b0c0f));
        targetButton.setColour (juce::TextButton::textColourOffId, juce::Colour (0xffe0d0ff));
        targetButton.onClick = [this] { showTargets(); };
        addAndMakeVisible (targetButton);

        using Def = Knob::Def;
        auto isLfo = [this] (bool synced) { return [this, synced] (const Custom&) { return mod().source == Mod::Source::lfo && mod().sync == synced; }; };
        auto isEnv = [this] (const Custom&) { return mod().source == Mod::Source::envelope; };
        const auto& divisions = DrumSounds::syncDivisions();

        std::vector<Def> defs {
            Def { "Rate", 0.1, 40.0, 4.0, [this] (const Custom&) { return (double) mod().rate; }, [this] (Custom&, double v) { mod().rate = (float) v; },
                  [] (double v) { return juce::String (v, v < 10.0 ? 1 : 0) + " Hz"; }, {}, 0.0, isLfo (false) },
            Def { "Rate", 0.0, (double) divisions.size() - 1.0, 0.0, [this] (const Custom&) { return (double) mod().division; },
                  [this] (Custom&, double v) { mod().division = juce::roundToInt (v); },
                  [&divisions] (double v) { return juce::String (divisions[(size_t) juce::jlimit (0, (int) divisions.size() - 1, juce::roundToInt (v))].name); },
                  {}, 1.0, isLfo (true) },
            Def { "Attack", 0.0, 1.0, 0.05, [this] (const Custom&) { return (double) mod().attack; }, [this] (Custom&, double v) { mod().attack = v < 0.0005 ? 0.0f : (float) v; },
                  [] (double v) { return v < 0.0005 ? juce::String ("0 ms") : seconds (v); }, {}, 0.0, isEnv },
            Def { "Decay", 0.005, 2.0, 0.2, [this] (const Custom&) { return (double) mod().decay; }, [this] (Custom&, double v) { mod().decay = (float) v; },
                  seconds, {}, 0.0, isEnv },
            Def { "Amount", -1.0, 1.0, 0.0, [this] (const Custom&) { return (double) mod().amount; },
                  [this] (Custom&, double v) { mod().amount = std::abs (v) < 0.01 ? 0.0f : (float) v; },
                  [] (double v) { return std::abs (v) < 0.01 ? juce::String ("off") : (v > 0.0 ? "+" : "") + percent (v); } } };

        for (auto& def : defs)
        {
            knobs.push_back (std::make_unique<Knob> (owner, std::move (def)));
            addAndMakeVisible (*knobs.back());
        }
    }

    Mod& mod() { return owner.sound().recipe.mods[index]; }

    void refresh()
    {
        const auto& m = mod();

        for (auto& chip : chips)
            chip.button->setToggleState (chip.isOn (m), juce::dontSendNotification);

        const auto lfo = m.source == Mod::Source::lfo;

        for (auto* button : shapeButtons)
            button->setVisible (lfo);

        syncButton->setVisible (lfo);
        targetButton.setButtonText (juce::String::fromUTF8 ("\xe2\x86\x92 ") + DrumSounds::modTargetNames()[(int) m.target] + juce::String::fromUTF8 (" \xe2\x96\xbe"));

        auto layoutChanged = false;

        for (auto& knob : knobs)
        {
            knob->refresh();
            layoutChanged = layoutChanged || knob->isShown() != knob->isVisible();
            knob->setVisible (knob->isShown());
            knob->setAlpha (m.on ? 1.0f : 0.45f);
        }

        if (layoutChanged)
            resized();

        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        const auto& m = mod();
        const auto area = getLocalBounds().toFloat().reduced (0.5f);
        const auto shape = chamfered (area, 9.0f);
        const auto lit = m.on;

        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff17141f), 0.0f, area.getY(), SolColours::panel, 0.0f, area.getBottom(), false));
        g.fillPath (shape);
        g.setColour (SolColours::violet.withAlpha (lit ? 0.5f : 0.2f));
        g.strokePath (shape, juce::PathStrokeType (1.0f));

        const auto stripe = juce::Rectangle<float> (area.getX() + 9.0f, area.getY(), area.getWidth() - 9.0f, 2.0f);
        g.setColour (SolColours::violet.withAlpha (lit ? 0.35f : 0.1f));
        g.fillRect (stripe.expanded (0.0f, 2.0f));
        g.setColour (SolColours::violet.withAlpha (lit ? 1.0f : 0.35f));
        g.fillRect (stripe);

        // La lucina e il titolo
        const auto led = juce::Rectangle<float> (8.0f, 8.0f).withCentre ({ 14.0f, 13.0f });

        if (lit)
        {
            g.setColour (SolColours::violet.withAlpha (0.35f));
            g.fillEllipse (led.expanded (4.0f));
        }

        g.setColour (lit ? SolColours::violet : SolColours::outline);
        g.fillEllipse (led);
        g.setColour (lit ? juce::Colours::white : SolColours::textDim);
        g.setFont (juce::FontOptions (11.0f, juce::Font::bold).withKerningFactor (0.18f));
        g.drawText ("MOD " + juce::String ((int) index + 1), juce::Rectangle<float> (24.0f, 2.0f, 56.0f, 22.0f), juce::Justification::centredLeft, false);

        // La curva: come si muove durante il colpo (quanto il display)
        if (! curveArea.isEmpty())
        {
            const auto curve = curveArea.toFloat();
            g.setColour (scopeBackground);
            g.fillRect (curve);
            g.setColour (juce::Colour (0xff1a1d22));
            g.drawHorizontalLine ((int) curve.getCentreY(), curve.getX(), curve.getRight());
            g.setColour (SolColours::violetDark.withAlpha (0.6f));
            g.drawRect (curve, 1.0f);

            const auto settings = owner.drum.settingsFor (owner.getPad(), 1.0f);
            const auto seconds = std::max (0.05, DrumVoice::naturalSeconds (settings));
            juce::Graphics::ScopedSaveState state (g);
            g.reduceClipRegion (curveArea.reduced (1));
            paintModCurve (g, curve.reduced (2.0f, 4.0f), m, std::min (seconds, (double) DrumKit::maxDecaySeconds), settings.bpm, lit ? 1.0f : 0.35f);
        }
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (6, 0);
        auto title = area.removeFromTop (24).withTrimmedTop (3).withTrimmedBottom (3);
        title.removeFromLeft (74);
        lfoButton->setBounds (title.removeFromLeft (40).reduced (1, 0));
        envButton->setBounds (title.removeFromLeft (40).reduced (1, 0));
        title.removeFromLeft (8);
        targetButton.setBounds (title.removeFromRight (std::min (180, title.getWidth())));

        // Le manopole che si vedono, a destra
        auto body = area.removeFromTop (Knob::height);
        const auto shown = (int) std::count_if (knobs.begin(), knobs.end(), [] (const auto& knob) { return knob->isShown(); });
        auto knobArea = body.removeFromRight (shown * Knob::width);

        for (auto& knob : knobs)
            if (knob->isShown())
                knob->setBounds (knobArea.removeFromLeft (Knob::width));

        // A sinistra la forma dell'LFO e SYNC (l'inviluppo non ne ha), poi la curva
        body.removeFromRight (6);

        if (mod().source == Mod::Source::lfo)
        {
            auto chipsArea = body.removeFromLeft (std::min (150, body.getWidth() / 2));
            auto row = chipsArea.removeFromTop (18).withY (chipsArea.getY() + 6);

            const auto chipWidth = row.getWidth() / (int) shapeButtons.size();

            for (auto* button : shapeButtons)
                button->setBounds (row.removeFromLeft (chipWidth).reduced (1, 0));

            syncButton->setBounds (chipsArea.getX() + 1, chipsArea.getY() + 32, 52, 18);
            body.removeFromLeft (6);
        }

        curveArea = body.reduced (0, 8);
    }

    void mouseDown (const juce::MouseEvent& event) override
    {
        // La lucina accende e spegne la modulazione
        if (event.y < 24 && event.x < 74)
        {
            mod().on = ! mod().on;
            owner.changed (true);
        }
    }

private:
    void showTargets()
    {
        juce::PopupMenu menu;
        const auto& names = DrumSounds::modTargetNames();

        for (int i = 0; i < names.size(); ++i)
            menu.addItem (i + 1, names[i], true, (int) mod().target == i);

        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&targetButton),
                            [safeThis = juce::Component::SafePointer<ModModule> (this)] (int result)
        {
            if (safeThis == nullptr || result <= 0)
                return;

            safeThis->mod().target = (Mod::Target) (result - 1);
            safeThis->mod().on = true;
            safeThis->owner.changed (true);
        });
    }

    struct Chip
    {
        std::unique_ptr<juce::TextButton> button;
        std::function<bool (const Mod&)> isOn;
    };

    DrumEngineView& owner;
    size_t index;
    std::vector<Chip> chips;
    juce::TextButton* lfoButton = nullptr;
    juce::TextButton* envButton = nullptr;
    juce::TextButton* syncButton = nullptr;
    std::vector<juce::TextButton*> shapeButtons;
    juce::TextButton targetButton;
    std::vector<std::unique_ptr<Knob>> knobs;
    juce::Rectangle<int> curveArea;
};

//==============================================================================
// Il file fatto con RENDER, sul display: si trascina su un pad, su una traccia, nel Sampler (o fuori, in una cartella);
// un clic apre la cartella

class DrumEngineView::RenderedChip final : public juce::Component,
                                           public juce::SettableTooltipClient
{
public:
    RenderedChip()
    {
        setMouseCursor (juce::MouseCursor::DraggingHandCursor);
    }

    void setFiles (juce::Array<juce::File> newFiles)
    {
        files = std::move (newFiles);
        setTooltip (files.size() == 1 ? "Drag it on a pad, a track or the Sampler. Click: show it in its folder"
                                      : "Drag the first one on a pad, a track or the Sampler. Click: show them in their folder");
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
        glyphs.addLineOfText (juce::FontOptions (12.0f, juce::Font::bold), text() + "   drag on a pad, a track, the Sampler", 0.0f, 0.0f);
        return (int) glyphs.getBoundingBox (0, -1, true).getWidth() + 60;
    }

    void paint (juce::Graphics& g) override
    {
        const auto area = getLocalBounds().toFloat().reduced (0.5f);
        const auto shape = chamfered (area, 6.0f);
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
                g.fillEllipse (10.0f + 4.0f * column, area.getCentreY() - 5.0f + 4.0f * row, 2.0f, 2.0f);

        auto textArea = area.withTrimmedLeft (24.0f).withTrimmedRight (8.0f);
        g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
        g.setColour (juce::Colours::white);
        const auto name = text();
        juce::GlyphArrangement glyphs;
        glyphs.addLineOfText (juce::FontOptions (12.0f, juce::Font::bold), name, 0.0f, 0.0f);
        const auto nameWidth = std::min (textArea.getWidth(), glyphs.getBoundingBox (0, -1, true).getWidth() + 4.0f);
        g.drawText (name, textArea.removeFromLeft (nameWidth), juce::Justification::centredLeft, true);
        g.setFont (juce::FontOptions (12.0f));
        g.setColour (SolColours::violet);
        g.drawText (juce::String::fromUTF8 ("  \xe2\x86\x92 drag on a pad, a track, the Sampler"), textArea, juce::Justification::centredLeft, true);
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
// Il cassetto LIBRARY: i tuoi suoni (MINE) e quelli di Sol Drum (FACTORY), con la loro forma, le famiglie, la ricerca
// e le stelline. Un clic: il suono va sul pad; si trascinano su un pad di Sol Drum; tasto destro: il menu

class DrumEngineView::LibraryDrawer final : public juce::Component,
                                            private juce::ListBoxModel
{
public:
    explicit LibraryDrawer (DrumEngineView& ownerView) : owner (ownerView)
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

        mineButton = chip ("MINE", [this] { showMine = true; reload(); });
        factoryButton = chip ("FACTORY", [this] { showMine = false; reload(); });
        mineButton->setTooltip ("Your sounds, saved with Save sound");
        factoryButton->setTooltip ("All the Sol Drum sounds, machine by machine: a start for your own");

        juce::StringArray families { "ALL" };

        for (const auto& name : DrumDesign::families())
            families.add (name.toUpperCase());

        families.add (juce::String::fromUTF8 ("\xe2\x98\x85"));

        for (const auto& name : families)
            familyButtons.push_back (chip (name, [this, name] { family = name; filter(); }));

        familyButtons.back()->setTooltip ("Only your favourites");

        search.setTextToShowWhenEmpty ("Search", SolColours::textDim);
        search.setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xff0b0c0f));
        search.setColour (juce::TextEditor::outlineColourId, SolColours::outline);
        search.onTextChange = [this] { filter(); };
        addAndMakeVisible (search);

        list.setModel (this);
        list.setRowHeight (26);
        list.setColour (juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
        list.setTooltip ("Click: on the pad. Drag: on a Sol Drum pad. Right-click: more");
        addAndMakeVisible (list);
    }

    // Rilegge la cartella (o i suoni di Sol Drum) e ridisegna le forme
    void reload()
    {
        entries.clear();

        if (showMine)
        {
            for (const auto& file : DrumSounds::mySounds())
                if (auto sound = DrumSounds::readMySound (file))
                    entries.push_back ({ std::move (*sound), file, nullptr, DrumSounds::isFavourite (file), {} });
        }
        else
        {
            for (const auto& sound : DrumSounds::all())
                entries.push_back ({ DrumSounds::customFrom (sound), {}, &sound, false, {} });
        }

        for (auto& entry : entries)
            entry.peaks = peaksOf (entry.sound);

        // I preferiti in cima
        std::stable_sort (entries.begin(), entries.end(), [] (const Entry& a, const Entry& b) { return a.favourite && ! b.favourite; });
        filter();
    }

    void paint (juce::Graphics& g) override
    {
        const auto area = getLocalBounds().toFloat().reduced (0.5f);
        const auto shape = chamfered (area, 10.0f);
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
            g.drawFittedText (showMine && entries.empty() ? "No sounds yet: make one and press Save sound" : "Nothing found",
                              list.getBounds().reduced (12), juce::Justification::centredTop, 3);
        }
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (8);
        area.removeFromTop (4);
        auto top = area.removeFromTop (22);
        mineButton->setBounds (top.removeFromLeft (60).reduced (1, 0));
        factoryButton->setBounds (top.removeFromLeft (72).reduced (1, 0));
        top.removeFromLeft (6);
        search.setBounds (top);
        area.removeFromTop (6);

        // Le famiglie su due righe
        auto rows = area.removeFromTop (42);
        const auto perRow = ((int) familyButtons.size() + 1) / 2;
        const auto chipWidth = rows.getWidth() / perRow;

        for (size_t i = 0; i < familyButtons.size(); ++i)
        {
            const auto row = (int) i / perRow, column = (int) i % perRow;
            familyButtons[i]->setBounds (rows.getX() + column * chipWidth, rows.getY() + row * 21, chipWidth - 2, 19);
        }

        area.removeFromTop (6);
        list.setBounds (area);
    }

private:
    struct Entry
    {
        DrumSounds::Custom sound;
        juce::File file;                         // MINE
        const DrumSounds::Sound* factory = nullptr; // FACTORY
        bool favourite = false;
        std::vector<float> peaks;
    };

    // La forma piccola: 44 picchi del colpo
    static std::vector<float> peaksOf (const DrumSounds::Custom& sound)
    {
        DrumSettings settings;
        settings.sound = DrumKit::Sound::synth;
        settings.recipe = &sound.recipe;
        settings.decaySeconds = sound.decaySeconds;
        juce::AudioBuffer<float> shape;
        DrumVoice::renderShape (settings, 8000.0, 1.5, shape);
        std::vector<float> peaks (44, 0.0f);
        const auto length = shape.getNumSamples();

        for (int i = 0; i < length; ++i)
        {
            auto& peak = peaks[(size_t) std::min (43, i * 44 / std::max (1, length))];
            peak = std::max (peak, std::abs (shape.getSample (0, i)));
        }

        const auto highest = *std::max_element (peaks.begin(), peaks.end());

        for (auto& peak : peaks)
            peak = highest > 0.0f ? peak / highest : 0.0f;

        return peaks;
    }

    void filter()
    {
        shown.clear();
        const auto words = search.getText().trim();
        const auto favourites = family == juce::String::fromUTF8 ("\xe2\x98\x85");

        for (const auto& entry : entries)
        {
            if (favourites && ! entry.favourite)
                continue;

            if (! favourites && family != "ALL" && entry.sound.family.toUpperCase() != family)
                continue;

            if (words.isNotEmpty() && ! entry.sound.name.containsIgnoreCase (words)
                && ! (entry.factory != nullptr && juce::String (entry.factory->machine).containsIgnoreCase (words)))
                continue;

            shown.push_back (&entry);
        }

        mineButton->setToggleState (showMine, juce::dontSendNotification);
        factoryButton->setToggleState (! showMine, juce::dontSendNotification);

        for (auto& button : familyButtons)
            button->setToggleState (button->getButtonText() == family, juce::dontSendNotification);

        familyButtons.back()->setVisible (showMine); // le stelline solo sui tuoi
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

        if (selected)
        {
            g.setColour (SolColours::violetDark.withAlpha (0.8f));
            g.fillRect (area);
        }

        g.setColour (juce::Colour (0xff1b1d22));
        g.drawHorizontalLine (height - 1, 0.0f, (float) width);

        // La stellina (solo i tuoi)
        if (entry.file != juce::File())
        {
            g.setColour (entry.favourite ? juce::Colour (0xffffd27a) : SolColours::outline);
            g.setFont (juce::FontOptions (14.0f));
            g.drawText (juce::String::fromUTF8 (entry.favourite ? "\xe2\x98\x85" : "\xe2\x98\x86"), juce::Rectangle<float> (2.0f, 0.0f, 18.0f, (float) height),
                        juce::Justification::centred, false);
        }

        // La forma
        const auto wave = juce::Rectangle<float> (24.0f, 4.0f, 44.0f, (float) height - 8.0f);
        juce::Path path;

        for (size_t i = 0; i < entry.peaks.size(); ++i)
        {
            const auto x = wave.getX() + (float) i;
            const auto half = entry.peaks[i] * wave.getHeight() * 0.5f;
            path.addRectangle (x, wave.getCentreY() - half, 1.0f, std::max (0.5f, half * 2.0f));
        }

        g.setColour (selected ? juce::Colour (0xffe9dcff) : SolColours::violet);
        g.fillPath (path);

        // Il nome e, a destra, la famiglia (o la macchina)
        const auto tag = entry.factory != nullptr ? juce::String (entry.factory->machine) : entry.sound.family.toUpperCase();
        auto text = area.withTrimmedLeft (76.0f).reduced (4.0f, 0.0f);
        g.setFont (juce::FontOptions (11.0f));
        g.setColour (selected ? SolColours::violet.brighter (0.6f) : SolColours::textDim);
        g.drawText (tag, text.removeFromRight (60.0f), juce::Justification::centredRight, false);
        g.setFont (juce::FontOptions (13.0f));
        g.setColour (selected ? juce::Colours::white : SolColours::text);
        g.drawText (entry.sound.name, text, juce::Justification::centredLeft, true);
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

        // La stellina
        if (entry.file != juce::File() && event.x < 22)
        {
            DrumSounds::setFavourite (entry.file, ! entry.favourite);
            reload();
            return;
        }

        owner.useSound (entry.sound, true);
    }

    juce::var getDragSourceDescription (const juce::SparseSet<int>& rows) override
    {
        if (rows.isEmpty() || ! juce::isPositiveAndBelow (rows[0], (int) shown.size()))
            return {};

        const auto& entry = *shown[(size_t) rows[0]];
        return entry.factory != nullptr ? DrumSounds::dragDescription (*entry.factory) : DrumSounds::dragDescription (entry.file);
    }

    juce::String getTooltipForRow (int row) override
    {
        return juce::isPositiveAndBelow (row, (int) shown.size()) && shown[(size_t) row]->file != juce::File()
                   ? "Click: on the pad. The star: favourite. Drag: on a Sol Drum pad. Right-click: more"
                   : "Click: on the pad. Drag: on a Sol Drum pad. Right-click: Render to WAV";
    }

    void showMenu (const Entry& entry)
    {
        juce::PopupMenu menu;
        const auto sound = entry.sound;
        const auto file = entry.file;
        auto safeThis = juce::Component::SafePointer<LibraryDrawer> (this);

        menu.addItem ("Put on the pad", [safeThis, sound] { if (safeThis != nullptr) safeThis->owner.useSound (sound, true); });
        menu.addItem ("Render to WAV", [safeThis, sound] { if (safeThis != nullptr) safeThis->owner.renderToWav (sound); });

        if (file != juce::File())
        {
            menu.addSeparator();
            menu.addItem ("Rename...", [safeThis, file] { if (safeThis != nullptr) safeThis->rename (file); });
            menu.addItem ("Duplicate", [safeThis, file]
            {
                if (safeThis != nullptr && DrumSounds::duplicateMySound (file) != juce::File())
                    safeThis->reload();
            });
            menu.addItem ("Show in folder", [file] { file.revealToUser(); });
            menu.addItem ("Delete (to the trash)", [safeThis, file]
            {
                if (safeThis != nullptr && DrumSounds::deleteMySound (file))
                    safeThis->reload();
            });
        }

        menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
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

            if (result == 1 && name.isNotEmpty() && DrumSounds::renameMySound (renamed, name))
                reload();
        }));
    }

    DrumEngineView& owner;
    bool showMine = true;
    juce::String family { "ALL" };
    std::unique_ptr<juce::TextButton> mineButton, factoryButton;
    std::vector<std::unique_ptr<juce::TextButton>> familyButtons;
    juce::TextEditor search;
    juce::ListBox list;
    std::vector<Entry> entries;
    std::vector<const Entry*> shown;
    std::unique_ptr<juce::AlertWindow> nameWindow;
};

//==============================================================================

DrumEngineView::DrumEngineView (SolDrumProcessor& drumToEdit, int padToEdit)
    : drum (drumToEdit), pad (juce::jlimit (0, DrumKit::numPads - 1, padToEdit))
{
    using Def = Knob::Def;
    using Chip = Module::Chip;

    titleLabel.setText ("SOL DRUM ENGINE", juce::dontSendNotification);
    titleLabel.setFont (juce::FontOptions (15.0f, juce::Font::bold).withKerningFactor (0.25f));
    titleLabel.setColour (juce::Label::textColourId, juce::Colours::white);
    titleLabel.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (titleLabel);

    padBox.setTooltip ("The pad you are building: ENGINE changes its sound live");
    padBox.onChange = [this]
    {
        const auto chosen = padBox.getSelectedId() - 1;

        if (chosen >= 0 && chosen != pad)
        {
            setPad (chosen);

            if (onPadChosen != nullptr)
                onPadChosen (chosen);
        }
    };
    addAndMakeVisible (padBox);

    nameLabel.setEditable (false, true, false);
    nameLabel.setTooltip ("The name of the sound (double-click to change it)");
    nameLabel.setColour (juce::Label::textColourId, juce::Colour (0xffff9a9e));
    nameLabel.setColour (juce::Label::outlineColourId, SolColours::outline);
    nameLabel.setFont (juce::FontOptions (12.0f));
    nameLabel.onTextChange = [this]
    {
        current.name = nameLabel.getText().trim().substring (0, 60);
        current.shortName = shortNameOf (current.name);
        changed (false);
    };
    addAndMakeVisible (nameLabel);

    playButton.setTooltip ("Play the pad");
    playButton.onClick = [this] { drum.audition (pad); };
    revertButton.setTooltip ("Back to how the kit was when you opened this pad");
    revertButton.onClick = [this] { revert(); };
    saveButton.setTooltip ("Save this sound in your library: right-click on any pad → Sound → Mine");
    saveButton.onClick = [this] { saveSound(); };

    for (auto* button : { &playButton, &revertButton, &saveButton })
    {
        button->setWantsKeyboardFocus (false);
        addAndMakeVisible (*button);
    }

    saveButton.setColour (juce::TextButton::buttonColourId, SolColours::accentDark);

    renderButton = std::make_unique<GlowButton> (juce::String::fromUTF8 ("RENDER \xe2\x96\xbe"), false);
    renderButton->setTooltip ("The hit becomes a WAV file, with its whole tail: on disk, on this pad, in four versions or the whole kit");
    renderButton->onClick = [this] { showRenderMenu(); };
    addAndMakeVisible (*renderButton);

    renderedChip = std::make_unique<RenderedChip>();
    addChildComponent (*renderedChip);

    libraryButton.setTooltip ("Your sounds and all the Sol Drum sounds: click one to hear it on the pad");
    libraryButton.setWantsKeyboardFocus (false);
    libraryButton.setClickingTogglesState (false);
    libraryButton.setColour (juce::TextButton::buttonColourId, SolColours::raised);
    libraryButton.setColour (juce::TextButton::buttonOnColourId, SolColours::violetDark);
    libraryButton.setColour (juce::TextButton::textColourOffId, juce::Colour (0xffe0d0ff));
    libraryButton.setColour (juce::TextButton::textColourOnId, juce::Colours::white);
    libraryButton.onClick = [this] { setLibraryOpen (! library->isVisible()); };
    addAndMakeVisible (libraryButton);

    library = std::make_unique<LibraryDrawer> (*this);
    addChildComponent (*library);
    autoPlay.setToggleState (true, juce::dontSendNotification);
    autoPlay.setTooltip ("When you let go of a knob, the pad plays by itself");
    autoPlay.setWantsKeyboardFocus (false);
    addAndMakeVisible (autoPlay);

    scope = std::make_unique<Scope> (*this);
    addAndMakeVisible (*scope);

    // --- Gli strati ---
    auto wave = [] (const char* text, Wave shape, bool second)
    {
        return Chip { text, [shape, second] (const Custom& s) { return (second ? s.recipe.secondWave : s.recipe.bodyWave) == shape; },
                      [shape, second] (Custom& s) { (second ? s.recipe.secondWave : s.recipe.bodyWave) = shape; } };
    };

    auto level = [] (float DrumSounds::Recipe::* member, double maximum = 1.5)
    {
        return Def { "Level", 0.0, maximum, 0.5, [member] (const Custom& s) { return (double) (s.recipe.*member); },
                     [member] (Custom& s, double v) { s.recipe.*member = (float) v; }, [] (double v) { return percent (v); } };
    };

    auto decay = [] (float DrumSounds::Recipe::* member, const char* zeroText)
    {
        return Def { "Decay", 0.0, 2.0, 0.2, [member] (const Custom& s) { return (double) (s.recipe.*member); },
                     [member] (Custom& s, double v) { s.recipe.*member = v < 0.0015 ? 0.0f : (float) v; },
                     [zeroText] (double v) { return v < 0.0015 ? juce::String (zeroText) : seconds (v); } };
    };

    // L'onda WT: il pulsante con il nome della tabella apre il menu delle tabelle disegnate; tre manopole in più
    auto tableOf = [] (Custom& s, bool second) -> DrumSounds::Recipe::Table& { return second ? s.recipe.secondTable : s.recipe.bodyTable; };
    auto isTable = [] (bool second) { return [second] (const Custom& s) { return (second ? s.recipe.secondWave : s.recipe.bodyWave) == Wave::table; }; };

    auto tableMenu = [this, tableOf] (bool second) -> std::function<void (juce::Component&)>
    {
        return [this, tableOf, second] (juce::Component& under)
        {
            juce::PopupMenu menu;
            const auto chosen = tableOf (current, second).index;

            for (int i = 0; i < DrumWavetables::numTables; ++i)
                menu.addCustomItem (i + 1, std::make_unique<TableMenuItem> (i, i == chosen), nullptr, DrumWavetables::names()[i]);

            const juce::Component::SafePointer<DrumEngineView> safeThis (this); // fuori dalla cattura: Visual Studio non capisce "this" dentro una lambda in una lambda
            menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&under),
                                [safeThis, tableOf, second] (int result)
            {
                if (safeThis == nullptr || result <= 0)
                    return;

                tableOf (safeThis->current, second).index = result - 1;
                safeThis->changed (true);
            });
        };
    };

    auto tableKnobs = [tableOf, isTable] (bool second)
    {
        return std::vector<Def> {
            Def { "Position", 0.0, 1.0, 0.0, [tableOf, second] (const Custom& s) { return (double) tableOf (const_cast<Custom&> (s), second).position; },
                  [tableOf, second] (Custom& s, double v) { tableOf (s, second).position = (float) v; }, percent, {}, 0.0, isTable (second), true },
            Def { "Sweep", -1.0, 1.0, 0.0, [tableOf, second] (const Custom& s) { return (double) tableOf (const_cast<Custom&> (s), second).sweep; },
                  [tableOf, second] (Custom& s, double v) { tableOf (s, second).sweep = std::abs (v) < 0.01 ? 0.0f : (float) v; },
                  [] (double v) { return std::abs (v) < 0.01 ? juce::String ("off") : (v > 0.0 ? "+" : "") + percent (v); }, {}, 0.0, isTable (second) },
            Def { "Sweep time", 0.001, 2.0, 0.15, [tableOf, second] (const Custom& s) { return (double) tableOf (const_cast<Custom&> (s), second).sweepSeconds; },
                  [tableOf, second] (Custom& s, double v) { tableOf (s, second).sweepSeconds = (float) v; }, seconds,
                  [tableOf, second] (const Custom& s) { return std::abs (tableOf (const_cast<Custom&> (s), second).sweep) > 0.0f; }, 0.0, isTable (second) } };
    };

    auto withTable = [] (std::vector<Def> knobs, std::vector<Def> more)
    {
        knobs.insert (knobs.end(), more.begin(), more.end());
        return knobs;
    };

    layers.push_back (std::make_unique<Module> (*this, "TONE 1", toneOne,
        std::vector<Chip> { wave ("SIN", Wave::sine, false), wave ("TRI", Wave::triangle, false), wave ("SQR", Wave::square, false), wave ("SAW", Wave::saw, false),
                            wave ("WT", Wave::table, false) },
        withTable (std::vector<Def> {
            level (&DrumSounds::Recipe::bodyLevel),
            Def { "Pitch", 20.0, 2000.0, 150.0, [] (const Custom& s) { return (double) s.recipe.body; }, [] (Custom& s, double v) { s.recipe.body = (float) v; }, hertz },
            Def { "Drop", 0.0, 12.0, 2.0, [] (const Custom& s) { return (double) s.recipe.drop; }, [] (Custom& s, double v) { s.recipe.drop = (float) v; },
                  [] (double v) { return v < 0.01 ? juce::String ("none") : times (v + 1.0); } },
            Def { "Drop time", 0.001, 0.3, 0.04, [] (const Custom& s) { return (double) s.recipe.dropSeconds; }, [] (Custom& s, double v) { s.recipe.dropSeconds = (float) v; }, seconds },
            decay (&DrumSounds::Recipe::bodySeconds, "Pad"),
            Def { "Drive", 0.0, 10.0, 2.0, [] (const Custom& s) { return (double) s.recipe.drive; }, [] (Custom& s, double v) { s.recipe.drive = (float) v; },
                  [] (double v) { return percent (v / 10.0); } } }, tableKnobs (false)),
        [] (const Custom& s) { return s.recipe.bodyLevel > 0.0f; },
        [this] (Custom& s, bool on)
        {
            if (! on)
            {
                remembered["body"] = s.recipe.bodyLevel;

                // Tone 2 che va con Tone 1 avrebbe smesso anche lui: prende il suo tempo
                if (s.recipe.secondSeconds <= 0.0f)
                    s.recipe.secondSeconds = s.recipe.bodySeconds > 0.0f ? s.recipe.bodySeconds : s.decaySeconds;
            }

            s.recipe.bodyLevel = on ? std::max (0.1f, remembered.count ("body") > 0 ? remembered["body"] : 0.8f) : 0.0f;
        }));

    layers.push_back (std::make_unique<Module> (*this, "TONE 2", toneTwo,
        std::vector<Chip> { wave ("SIN", Wave::sine, true), wave ("TRI", Wave::triangle, true), wave ("SQR", Wave::square, true), wave ("SAW", Wave::saw, true),
                            wave ("WT", Wave::table, true), Chip { "RING", [] (const Custom& s) { return s.recipe.ring; }, [] (Custom& s) { s.recipe.ring = ! s.recipe.ring; } } },
        withTable (std::vector<Def> {
            level (&DrumSounds::Recipe::secondLevel),
            Def { "Pitch", 20.0, 8000.0, 400.0, [] (const Custom& s) { return (double) s.recipe.second; }, [] (Custom& s, double v) { s.recipe.second = (float) v; }, hertz },
            Def { "FM", 0.0, 10.0, 2.0, [] (const Custom& s) { return (double) s.recipe.fm; }, [] (Custom& s, double v) { s.recipe.fm = (float) v; },
                  [] (double v) { return v < 0.01 ? juce::String ("off") : percent (v / 10.0); } },
            decay (&DrumSounds::Recipe::secondSeconds, "Tone 1") }, tableKnobs (true)),
        [] (const Custom& s) { return s.recipe.secondLevel > 0.0f || s.recipe.fm > 0.0f; },
        [this] (Custom& s, bool on)
        {
            if (! on)
            {
                remembered["second"] = s.recipe.secondLevel;
                remembered["fm"] = s.recipe.fm;
            }

            s.recipe.secondLevel = on ? std::max (0.1f, remembered.count ("second") > 0 ? remembered["second"] : 0.5f) : 0.0f;
            s.recipe.fm = on && remembered.count ("fm") > 0 ? remembered["fm"] : 0.0f;
        }));

    // La pila delle onde dentro i due toni, quando suonano una tabella
    layers[0]->setExtra (std::make_unique<TableStackView> (*this, false, tableMenu (false)), 50, isTable (false));
    layers[1]->setExtra (std::make_unique<TableStackView> (*this, true, tableMenu (true)), 50, isTable (true));

    auto noiseFilter = [] (const char* text, char type)
    {
        return Chip { text, [type] (const Custom& s) { return s.recipe.filter == type; }, [type] (Custom& s) { s.recipe.filter = type; } };
    };

    layers.push_back (std::make_unique<Module> (*this, "NOISE", noiseColour,
        std::vector<Chip> { noiseFilter ("LP", 'l'), noiseFilter ("BP", 'b'), noiseFilter ("HP", 'h'),
                            Chip { "DIGI", [] (const Custom& s) { return s.recipe.digital; }, [] (Custom& s) { s.recipe.digital = ! s.recipe.digital; } } },
        std::vector<Def> {
            level (&DrumSounds::Recipe::noise),
            Def { "Color", -1.0, 1.0, 0.0, [] (const Custom& s) { return (double) s.recipe.color; }, [] (Custom& s, double v) { s.recipe.color = std::abs (v) < 0.02 ? 0.0f : (float) v; },
                  [] (double v) { return std::abs (v) < 0.02 ? juce::String ("white") : v < 0.0 ? "dark " + percent (-v) : "bright " + percent (v); } },
            Def { "Cutoff", 20.0, 20000.0, 2000.0, [] (const Custom& s) { return (double) s.recipe.noiseHz; }, [] (Custom& s, double v) { s.recipe.noiseHz = (float) v; }, hertz },
            Def { "Reso", 0.3, 10.0, 1.5, [] (const Custom& s) { return (double) s.recipe.noiseQ; }, [] (Custom& s, double v) { s.recipe.noiseQ = (float) v; },
                  [] (double v) { return juce::String (v, 1); } },
            decay (&DrumSounds::Recipe::noiseSeconds, "Pad"),
            Def { "Metal", 0.0, 1.5, 0.5, [] (const Custom& s) { return (double) s.recipe.metal; }, [] (Custom& s, double v) { s.recipe.metal = (float) v; }, percent },
            Def { "Metal tone", 0.3, 4.0, 1.3, [] (const Custom& s) { return (double) s.recipe.metalScale; }, [] (Custom& s, double v) { s.recipe.metalScale = (float) v; }, times,
                  [] (const Custom& s) { return s.recipe.metal > 0.0f; } } },
        [] (const Custom& s) { return s.recipe.noise > 0.0f || s.recipe.metal > 0.0f; },
        [this] (Custom& s, bool on)
        {
            if (! on)
            {
                remembered["noise"] = s.recipe.noise;
                remembered["metal"] = s.recipe.metal;
            }

            s.recipe.noise = on ? (remembered.count ("noise") > 0 ? remembered["noise"] : 0.8f) : 0.0f;
            s.recipe.metal = on && remembered.count ("metal") > 0 ? remembered["metal"] : 0.0f;

            if (on && s.recipe.noise <= 0.0f && s.recipe.metal <= 0.0f)
                s.recipe.noise = 0.8f;
        }));

    layers.push_back (std::make_unique<Module> (*this, "CLICK", clickColour,
        std::vector<Chip> { Chip { "NOISE", [] (const Custom& s) { return s.recipe.clickHz <= 0.0f; }, [] (Custom& s) { s.recipe.clickHz = 0.0f; } },
                            Chip { "PULSE", [] (const Custom& s) { return s.recipe.clickHz > 0.0f; },
                                   [] (Custom& s) { if (s.recipe.clickHz <= 0.0f) s.recipe.clickHz = 2500.0f; } } },
        std::vector<Def> {
            level (&DrumSounds::Recipe::click, 2.0),
            Def { "Length", 0.0005, 0.05, 0.005, [] (const Custom& s) { return (double) s.recipe.clickSeconds; }, [] (Custom& s, double v) { s.recipe.clickSeconds = (float) v; }, seconds },
            Def { "Tone", 200.0, 12000.0, 2500.0, [] (const Custom& s) { return (double) std::max (200.0f, s.recipe.clickHz); },
                  [] (Custom& s, double v) { s.recipe.clickHz = (float) v; }, hertz, [] (const Custom& s) { return s.recipe.clickHz > 0.0f; } } },
        [] (const Custom& s) { return s.recipe.click > 0.0f; },
        [this] (Custom& s, bool on)
        {
            if (! on)
                remembered["click"] = s.recipe.click;

            s.recipe.click = on ? std::max (0.1f, remembered.count ("click") > 0 ? remembered["click"] : 0.4f) : 0.0f;
        }));

    // --- La catena ---
    chain.push_back (std::make_unique<Module> (*this, "HANDS", SolColours::accent, std::vector<Chip> {},
        std::vector<Def> {
            Def { "Hands", 0.0, 8.0, 0.0, [] (const Custom& s) { return (double) s.recipe.hands; }, [] (Custom& s, double v) { s.recipe.hands = juce::roundToInt (v); },
                  [] (double v) { return juce::roundToInt (v) == 0 ? juce::String ("off") : juce::String (juce::roundToInt (v)); }, {}, 1.0 },
            Def { "Spacing", 0.002, 0.04, 0.01, [] (const Custom& s) { return (double) s.recipe.handSpacing; }, [] (Custom& s, double v) { s.recipe.handSpacing = (float) v; }, seconds,
                  [] (const Custom& s) { return s.recipe.hands > 0; } } }));

    auto postFilter = [] (const char* text, char type)
    {
        return Chip { text, [type] (const Custom& s) { return s.recipe.post == type; }, [type] (Custom& s) { s.recipe.post = type; } };
    };

    auto filterOn = [] (const Custom& s) { return s.recipe.post != 0; };
    auto isComb = [] (bool wanted) { return [wanted] (const Custom& s) { return (s.recipe.post == 'c') == wanted; }; };

    // Il pettine (COMB): al posto di Cutoff e Reso, l'altezza a cui risuona e quanto a lungo
    chain.push_back (std::make_unique<Module> (*this, "FILTER", SolColours::accent,
        std::vector<Chip> { postFilter ("OFF", 0), postFilter ("LP", 'l'), postFilter ("HP", 'h'), postFilter ("BP", 'b'), postFilter ("NOTCH", 'n'),
                            postFilter ("COMB", 'c') },
        std::vector<Def> {
            Def { "Cutoff", 20.0, 20000.0, 2000.0, [] (const Custom& s) { return (double) s.recipe.postHz; }, [] (Custom& s, double v) { s.recipe.postHz = (float) v; }, hertz, filterOn,
                  0.0, isComb (false) },
            Def { "Reso", 0.3, 10.0, 1.5, [] (const Custom& s) { return (double) s.recipe.postQ; }, [] (Custom& s, double v) { s.recipe.postQ = (float) v; },
                  [] (double v) { return juce::String (v, 1); }, filterOn, 0.0, isComb (false) },
            Def { "Pitch", 20.0, 5000.0, 300.0, [] (const Custom& s) { return (double) s.recipe.combHz; }, [] (Custom& s, double v) { s.recipe.combHz = (float) v; }, hertz, {},
                  0.0, isComb (true) },
            Def { "Feedback", 0.0, 0.95, 0.0, [] (const Custom& s) { return (double) s.recipe.combFeedback; }, [] (Custom& s, double v) { s.recipe.combFeedback = (float) v; },
                  percent, {}, 0.0, isComb (true) },
            Def { "Env", -6.0, 6.0, 0.0, [] (const Custom& s) { return (double) s.recipe.postEnv; }, [] (Custom& s, double v) { s.recipe.postEnv = std::abs (v) < 0.05 ? 0.0f : (float) v; },
                  [] (double v) { return std::abs (v) < 0.05 ? juce::String ("off") : (v > 0.0 ? "+" : "") + juce::String (v, 1) + " oct"; }, filterOn },
            Def { "Env time", 0.001, 2.0, 0.1, [] (const Custom& s) { return (double) s.recipe.postEnvSeconds; }, [] (Custom& s, double v) { s.recipe.postEnvSeconds = (float) v; }, seconds,
                  [] (const Custom& s) { return s.recipe.post != 0 && std::abs (s.recipe.postEnv) > 0.0f; } } }));

    chain.push_back (std::make_unique<Module> (*this, "DRIVE", SolColours::accent, std::vector<Chip> {},
        std::vector<Def> {
            Def { "Drive", 0.0, 1.0, 0.0, [] (const Custom& s) { return (double) s.recipe.outDrive; }, [] (Custom& s, double v) { s.recipe.outDrive = (float) v; }, percent },
            Def { "Crush", 0.0, 1.0, 0.0, [] (const Custom& s) { return (double) s.recipe.crush; }, [] (Custom& s, double v) { s.recipe.crush = (float) v; },
                  [] (double v) { return v < 0.005 ? juce::String ("off") : juce::String (juce::roundToInt (16.0 - 13.0 * v)) + " bit"; } } }));

    // Space: un piccolo riverbero o un'eco solo per questo pad. Size: la coda (l'eco: il tempo fra le ripetizioni)
    auto spaceKind = [] (const char* text, DrumSounds::Recipe::Space kind)
    {
        return Chip { text, [kind] (const Custom& s) { return s.recipe.space == kind; }, [kind] (Custom& s) { s.recipe.space = kind; } };
    };

    auto spaceOn = [] (const Custom& s) { return s.recipe.space != DrumSounds::Recipe::Space::off; };

    chain.push_back (std::make_unique<Module> (*this, "SPACE", SolColours::accent,
        std::vector<Chip> { spaceKind ("ROOM", DrumSounds::Recipe::Space::room), spaceKind ("PLATE", DrumSounds::Recipe::Space::plate),
                            spaceKind ("ECHO", DrumSounds::Recipe::Space::echo) },
        std::vector<Def> {
            Def { "Size", 0.0, 1.0, 0.0, [] (const Custom& s) { return (double) s.recipe.spaceSize; }, [] (Custom& s, double v) { s.recipe.spaceSize = (float) v; },
                  [this] (double v)
                  {
                      const auto kind = current.recipe.space == DrumSounds::Recipe::Space::off ? DrumSounds::Recipe::Space::room : current.recipe.space;
                      return kind == DrumSounds::Recipe::Space::echo ? seconds (DrumSpace::echoSeconds ((float) v))
                                                                     : seconds (DrumSpace::reverbSeconds (kind, (float) v));
                  }, spaceOn },
            Def { "Mix", 0.0, 1.0, 0.0, [] (const Custom& s) { return (double) s.recipe.spaceMix; }, [] (Custom& s, double v) { s.recipe.spaceMix = (float) v; },
                  percent, spaceOn } },
        spaceOn,
        [this] (Custom& s, bool on)
        {
            if (! on)
                remembered["space"] = (float) s.recipe.space;

            s.recipe.space = on ? (DrumSounds::Recipe::Space) juce::jlimit (1, 3, remembered.count ("space") > 0 ? (int) remembered["space"] : 1)
                                : DrumSounds::Recipe::Space::off;
        }));

    // Out: il volume del suono, il gate, il Decay del pad (lo stesso della manopola nel pannello) e Width
    chain.push_back (std::make_unique<Module> (*this, "OUT", SolColours::accent, std::vector<Chip> {},
        std::vector<Def> {
            Def { "Level", 0.0, 2.0, 0.6, [] (const Custom& s) { return (double) s.recipe.balance; }, [] (Custom& s, double v) { s.recipe.balance = (float) v; },
                  [] (double v) { return v <= 0.001 ? juce::String ("-inf dB") : juce::String (juce::Decibels::gainToDecibels (v / 0.6), 1) + " dB"; } },
            Def { "Gate", 0.0, 2.0, 0.3, [] (const Custom& s) { return (double) s.recipe.gate; }, [] (Custom& s, double v) { s.recipe.gate = v < 0.002 ? 0.0f : (float) v; },
                  [] (double v) { return v < 0.002 ? juce::String ("off") : seconds (v); } },
            Def { "Decay", 0.01, DrumKit::maxDecaySeconds, 0.4,
                  [this] (const Custom&) { return (double) drum.parameters.getRawParameterValue (DrumKit::parameterId (pad, "decay"))->load(); },
                  [this] (Custom&, double v)
                  {
                      auto* parameter = drum.parameters.getParameter (DrumKit::parameterId (pad, "decay"));
                      parameter->setValueNotifyingHost (parameter->convertTo0to1 ((float) v));
                  },
                  seconds },
            Def { "Width", 0.0, 1.0, 0.0, [] (const Custom& s) { return (double) s.recipe.width; },
                  [] (Custom& s, double v) { s.recipe.width = v < 0.005 ? 0.0f : (float) v; },
                  [] (double v) { return v < 0.005 ? juce::String ("mono") : percent (v); } } }));

    // --- Le due modulazioni ---
    for (int i = 0; i < 2; ++i)
    {
        mods.push_back (std::make_unique<ModModule> (*this, i));
        addAndMakeVisible (*mods.back());
    }

    for (auto& module : layers)
        addAndMakeVisible (*module);

    for (auto& module : chain)
        addAndMakeVisible (*module);

    // --- La barra: le due viste, le famiglie, GENERATE, MUTATE e Amount ---
    for (auto* button : { &simpleButton, &advancedButton })
    {
        button->setWantsKeyboardFocus (false);
        button->setColour (juce::TextButton::buttonColourId, SolColours::raised);
        button->setColour (juce::TextButton::buttonOnColourId, SolColours::accentDark);
        button->setColour (juce::TextButton::textColourOnId, juce::Colours::white);
        button->setColour (juce::TextButton::textColourOffId, SolColours::textDim);
        addAndMakeVisible (*button);
    }

    simpleButton.setTooltip ("Simple: the display and seven big knobs");
    advancedButton.setTooltip ("Advanced: every layer and the whole chain");
    simpleButton.onClick = [this] { setSimple (true); };
    advancedButton.onClick = [this] { setSimple (false); };

    for (const auto& name : DrumDesign::families())
    {
        auto button = std::make_unique<juce::TextButton> (name.toUpperCase());
        button->setTooltip ("A new " + name.toLowerCase() + ": GENERATE makes one of this family");
        button->setWantsKeyboardFocus (false);
        button->setColour (juce::TextButton::buttonColourId, SolColours::raised);
        button->setColour (juce::TextButton::buttonOnColourId, SolColours::violetDark);
        button->setColour (juce::TextButton::textColourOnId, juce::Colours::white);
        button->setColour (juce::TextButton::textColourOffId, SolColours::textDim);
        button->onClick = [this, name]
        {
            family = name;
            generateSound();
        };
        addAndMakeVisible (*button);
        familyButtons.push_back (std::move (button));
    }

    generateButton = std::make_unique<GlowButton> ("GENERATE", true);
    generateButton->setTooltip ("A brand-new sound of the chosen family");
    generateButton->onClick = [this] { generateSound(); };
    addAndMakeVisible (*generateButton);

    mutateButton = std::make_unique<GlowButton> ("MUTATE", false);
    mutateButton->setTooltip ("Changes the sound you have a little, in a new direction (how much: Amount)");
    mutateButton->onClick = [this] { mutateSound(); };
    addAndMakeVisible (*mutateButton);

    amountSlider.setRange (0.05, 1.0, 0.01);
    amountSlider.setValue (0.4, juce::dontSendNotification);
    amountSlider.textFromValueFunction = [] (double value) { return "Amount " + percent (value); };
    amountSlider.setTooltip ("How much MUTATE changes the sound: 10 % a touch, 100 % almost a new sound");
    amountSlider.setColour (juce::Slider::trackColourId, SolColours::accentDark);
    amountSlider.updateText();
    amountSlider.setWantsKeyboardFocus (false);
    addAndMakeVisible (amountSlider);

    // --- La vista Semplice: sei manopole grandi; tornando al centro il suono torna com'era ---
    auto macro = [this] (const char* name, double minimum, double maximum, float DrumDesign::Macros::* member, std::function<juce::String (double)> text)
    {
        return Knob::Def { name, minimum, maximum, 0.0, [this, member] (const Custom&) { return (double) (macros.*member); },
                           [this, member] (Custom&, double v)
                           {
                               macros.*member = std::abs (v) < 0.01 ? 0.0f : (float) v;
                               macroChange = true;
                               current = DrumDesign::withMacros (base, macros);
                           },
                           std::move (text) };
    };

    auto signedPercent = [] (double v) { return std::abs (v) < 0.01 ? juce::String ("0") : (v > 0.0 ? "+" : "") + percent (v); };

    std::vector<Knob::Def> macroDefs {
        macro ("Pitch", -24.0, 24.0, &DrumDesign::Macros::pitch, [] (double v) { return std::abs (v) < 0.05 ? juce::String ("0 st") : (v > 0.0 ? "+" : "") + juce::String (v, 1) + " st"; }),
        macro ("Punch", -1.0, 1.0, &DrumDesign::Macros::punch, signedPercent),
        Knob::Def { "Decay", 0.01, DrumKit::maxDecaySeconds, 0.4,
                    [this] (const Custom&) { return (double) drum.parameters.getRawParameterValue (DrumKit::parameterId (pad, "decay"))->load(); },
                    [this] (Custom&, double v)
                    {
                        auto* parameter = drum.parameters.getParameter (DrumKit::parameterId (pad, "decay"));
                        parameter->setValueNotifyingHost (parameter->convertTo0to1 ((float) v));
                        macroChange = true;
                    },
                    seconds },
        macro ("Tone", -1.0, 1.0, &DrumDesign::Macros::tone, signedPercent),
        macro ("Snap", -1.0, 1.0, &DrumDesign::Macros::snap, signedPercent),
        macro ("Drive", -1.0, 1.0, &DrumDesign::Macros::drive, signedPercent),
        Knob::Def { "Width", 0.0, 1.0, 0.0, [] (const Custom& s) { return (double) s.recipe.width; },
                    [this] (Custom& s, double v)
                    {
                        // Width è lo stesso di Out: resta anche girando le altre manopole
                        s.recipe.width = base.recipe.width = v < 0.005 ? 0.0f : (float) v;
                        macroChange = true;
                    },
                    [] (double v) { return v < 0.005 ? juce::String ("mono") : percent (v); } } };

    for (auto& def : macroDefs)
    {
        macroKnobs.push_back (std::make_unique<Knob> (*this, std::move (def)));
        addChildComponent (*macroKnobs.back());
    }

    setSimple (lastSimple);
    load();
    startTimerHz (20);
}

// La vista scelta l'ultima volta (finché Sol DAW è aperto)
bool DrumEngineView::lastSimple = true;

void DrumEngineView::setSimple (bool shouldBeSimple)
{
    simple = lastSimple = shouldBeSimple;

    for (auto& module : layers)
        module->setVisible (! simple);

    for (auto& module : chain)
        module->setVisible (! simple);

    for (auto& module : mods)
        module->setVisible (! simple);

    for (auto& knob : macroKnobs)
        knob->setVisible (simple);

    refreshToolbar();
    resized();
    repaint();
}

void DrumEngineView::generateSound()
{
    const auto chosen = DrumDesign::families().contains (family) ? family : juce::String ("Perc");
    useSound (DrumDesign::generate (chosen, random), true);
}

void DrumEngineView::mutateSound()
{
    useSound (DrumDesign::mutate (current, (float) amountSlider.getValue(), random), true);
}

// Un suono nuovo sul pad, con le manopole del pad che ripartono da lui (il suo Decay, la chiusura). remember: va fra
// gli ultimi suoni (e la prima volta anche quello da cui sei partito)
void DrumEngineView::useSound (DrumSounds::Custom sound, bool remember)
{
    if (remember && history.empty())
        history.push_back (current);

    current = std::move (sound);
    base = current;
    macros = {};
    macroChange = false;
    family = current.family;

    if (remember)
    {
        history.push_back (current);

        while (history.size() > 8)
            history.erase (history.begin());

        historyIndex = (int) history.size() - 1;
    }

    applied = true;
    drum.setPadCustom (pad, current, true);
    lastSignature = padSignature();
    nameLabel.setText (current.name, juce::dontSendNotification);
    padBox.changeItemText (pad + 1, "Pad " + juce::String (pad + 1) + juce::String::fromUTF8 (" \xc2\xb7 ") + drum.getPadName (pad));
    refreshControls();
    refreshToolbar();
    renderShape();
    played();
}

void DrumEngineView::refreshToolbar()
{
    simpleButton.setToggleState (simple, juce::dontSendNotification);
    advancedButton.setToggleState (! simple, juce::dontSendNotification);

    for (size_t i = 0; i < familyButtons.size(); ++i)
        familyButtons[i]->setToggleState (DrumDesign::families()[(int) i] == family, juce::dontSendNotification);

    // Gli ultimi suoni: un pulsantino per ognuno, acceso quello che suona
    if (historyButtons.size() != history.size())
    {
        historyButtons.clear();

        for (size_t i = 0; i < history.size(); ++i)
        {
            auto button = std::make_unique<juce::TextButton> (juce::String ((int) i + 1));
            button->setTooltip (i == 0 ? "The sound you started from: " + history[i].name : "Back to " + history[i].name);
            button->setWantsKeyboardFocus (false);
            button->setColour (juce::TextButton::buttonColourId, juce::Colour (0xff0b0c0f));
            button->setColour (juce::TextButton::buttonOnColourId, SolColours::violetDark);
            button->setColour (juce::TextButton::textColourOffId, SolColours::textDim);
            button->setColour (juce::TextButton::textColourOnId, juce::Colours::white);
            button->onClick = [this, i]
            {
                if (i < history.size())
                {
                    historyIndex = (int) i;
                    useSound (history[i], false);
                }
            };
            addAndMakeVisible (*button);
            historyButtons.push_back (std::move (button));
        }

        resized();
    }

    for (size_t i = 0; i < historyButtons.size(); ++i)
    {
        historyButtons[i]->setToggleState ((int) i == historyIndex, juce::dontSendNotification);
        historyButtons[i]->setTooltip (i == 0 ? "The sound you started from: " + history[i].name : "Back to " + history[i].name);
    }

    for (auto& knob : macroKnobs)
        knob->refresh();
}

DrumEngineView::~DrumEngineView() = default;

void DrumEngineView::setPad (int newPad)
{
    newPad = juce::jlimit (0, DrumKit::numPads - 1, newPad);

    if (newPad == pad)
        return;

    pad = newPad;
    load();
}

// Il suono del pad: quello di ENGINE se ce l'ha, se no un punto di partenza fatto dal suo suono di Sol Drum (che va sul
// pad solo al primo cambio: aprire ENGINE non cambia niente)
void DrumEngineView::load()
{
    const auto custom = drum.getPadCustom (pad);
    current = custom != nullptr ? *custom : DrumSounds::customFrom (drum.getPadBuiltIn (pad));
    applied = custom != nullptr;

    // Gli strati spenti hanno comunque un tono da cui ripartire
    auto& r = current.recipe;

    if (r.body <= 0.0f)
    {
        r.body = 200.0f;
        r.bodyLevel = 0.0f;
    }

    if (r.second <= 0.0f)
    {
        r.second = r.body * 1.5f;
        r.secondLevel = 0.0f;
    }

    remembered.clear();
    startState = drum.getStateXml();
    lastSignature = padSignature();

    padBox.clear (juce::dontSendNotification);

    for (int i = 0; i < DrumKit::numPads; ++i)
        padBox.addItem ("Pad " + juce::String (i + 1) + juce::String::fromUTF8 (" \xc2\xb7 ") + drum.getPadName (i), i + 1);

    padBox.setSelectedId (pad + 1, juce::dontSendNotification);
    nameLabel.setText (current.name, juce::dontSendNotification);

    // Un pad nuovo: gli ultimi suoni ripartono, le macro sono al centro
    history.clear();
    historyIndex = -1;
    base = current;
    macros = {};
    family = DrumDesign::families().contains (current.family) ? current.family : juce::String ("Perc");

    refreshControls();
    refreshToolbar();
    renderShape();
}

void DrumEngineView::refreshControls()
{
    auto layoutChanged = false;

    for (auto& module : layers)
        layoutChanged = module->refresh() || layoutChanged;

    for (auto& module : chain)
        layoutChanged = module->refresh() || layoutChanged;

    for (auto& module : mods)
        module->refresh();

    // Il wavetable acceso o spento: gli strati diventano più alti o più bassi
    if (layoutChanged)
        resized();
}

void DrumEngineView::changed (bool play)
{
    // Cambiato a mano (non con le macro): da qui ripartono le macro, al centro
    if (! macroChange)
    {
        base = current;
        macros = {};
    }

    macroChange = false;
    applied = true;
    drum.setPadCustom (pad, current, false);
    lastSignature = padSignature();
    padBox.changeItemText (pad + 1, "Pad " + juce::String (pad + 1) + juce::String::fromUTF8 (" \xc2\xb7 ") + drum.getPadName (pad));
    refreshControls();
    refreshToolbar();
    renderShape();

    if (play)
        played();
}

void DrumEngineView::played()
{
    if (autoPlay.getToggleState())
        drum.audition (pad);
}

// Che cosa suona il pad (per accorgersi se è cambiato da fuori: un kit, il menu Sound, Annulla)
juce::String DrumEngineView::padSignature() const
{
    return juce::String ((int) drum.getPadSound (pad)) + drum.getPadSampleFile (pad).getFullPathName() + drum.getPadBuiltIn (pad).id
           + juce::String::toHexString ((juce::pointer_sized_int) drum.getPadCustom (pad).get());
}

void DrumEngineView::timerCallback()
{
    if (padSignature() != lastSignature)
        load();

    // Le manopole del pad (Decay, Tune...) cambiano anche la forma
    static_assert (sizeof (float) == 4);
    const auto settings = drum.settingsFor (pad, 1.0f);
    const std::array<float, 6> now { settings.tuneSemitones, settings.decaySeconds, settings.character, settings.cutoff, settings.start, settings.end };

    if (now != shownKnobs)
    {
        shownKnobs = now;
        shapeDirty = true;
        refreshControls(); // il Decay di Out è quello del pad
    }

    if (shapeDirty)
        renderShape();
}

void DrumEngineView::renderShape()
{
    shapeDirty = false;
    auto settings = drum.settingsFor (pad, 1.0f);

    // Prima del primo cambio il pad suona ancora il suo suono (o un campione): si vede il suono di ENGINE
    if (! applied || settings.sound == DrumKit::Sound::sample || settings.sound == DrumKit::Sound::none)
    {
        settings.sound = DrumKit::Sound::synth;
        settings.recipe = &current.recipe;
        settings.sample = nullptr;
    }

    settings.gain = 1.0f;
    juce::AudioBuffer<float> shape;
    constexpr double rate = 22050.0;
    DrumVoice::renderShape (settings, rate, DrumKit::maxDecaySeconds, shape);
    scope->setShape (std::move (shape), DrumVoice::naturalSeconds (settings) * (settings.end - settings.start));
}

void DrumEngineView::revert()
{
    if (startState != nullptr)
    {
        const auto state = std::make_unique<juce::XmlElement> (*startState);
        drum.setStateXml (*state);
    }

    load();
}

void DrumEngineView::saveSound()
{
    nameWindow = std::make_unique<juce::AlertWindow> ("Save sound", "The name of your sound (you find it in every kit: right-click on a pad, Sound, Mine):",
                                                      juce::MessageBoxIconType::NoIcon, this);
    nameWindow->addTextEditor ("name", current.name, "Name");
    nameWindow->addButton ("Save", 1, juce::KeyPress (juce::KeyPress::returnKey));
    nameWindow->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    nameWindow->enterModalState (true, juce::ModalCallbackFunction::create ([this] (int result)
    {
        const auto name = nameWindow != nullptr ? nameWindow->getTextEditorContents ("name").trim() : juce::String();
        nameWindow.reset();

        if (result != 1 || name.isEmpty())
            return;

        current.name = name.substring (0, 60);
        current.shortName = shortNameOf (current.name);
        nameLabel.setText (current.name, juce::dontSendNotification);
        changed (false);

        juce::File written;

        if (DrumSounds::saveMySound (current, written))
        {
            if (library->isVisible())
                library->reload();
        }
        else
            juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                              .withIconType (juce::MessageBoxIconType::WarningIcon)
                                              .withTitle ("Sound not saved")
                                              .withMessage ("I can't write in " + DrumSounds::soundsFolder().getFullPathName())
                                              .withButton ("OK", 0)
                                              .withAssociatedComponent (this),
                                          nullptr);
    }));
}

//==============================================================================
// RENDER

void DrumEngineView::showRenderMenu()
{
    juce::PopupMenu menu;
    auto safeThis = juce::Component::SafePointer<DrumEngineView> (this);

    menu.addItem ("Render to WAV", [safeThis] { if (safeThis != nullptr) safeThis->renderToWav (safeThis->current); });

    // Sul pad come campione: il suono "congelato" (Undo all lo riporta com'era)
    menu.addItem ("Render to this pad (as a sample)", [safeThis]
    {
        if (safeThis == nullptr)
            return;

        juce::MouseCursor::showWaitCursor();
        const auto file = DrumRender::renderToFile (safeThis->drum, safeThis->pad, &safeThis->current, DrumRender::folder());
        juce::MouseCursor::hideWaitCursor();

        if (file == juce::File() || ! safeThis->drum.loadPadSample (safeThis->pad, file))
        {
            safeThis->renderFailed();
            return;
        }

        safeThis->lastSignature = safeThis->padSignature(); // ENGINE resta sul suono di prima: toccandolo torna dal vivo
        safeThis->padBox.changeItemText (safeThis->pad + 1, "Pad " + juce::String (safeThis->pad + 1) + juce::String::fromUTF8 (" \xc2\xb7 ")
                                                                + safeThis->drum.getPadName (safeThis->pad));
        safeThis->showRendered ({ file });
        safeThis->drum.audition (safeThis->pad);
    });

    menu.addItem ("Render 4 variations (round robin)", [safeThis]
    {
        if (safeThis == nullptr)
            return;

        juce::MouseCursor::showWaitCursor();
        const auto files = DrumRender::renderVariations (safeThis->drum, safeThis->pad, safeThis->current, 4, DrumRender::folder(), safeThis->random);
        juce::MouseCursor::hideWaitCursor();
        files.isEmpty() ? safeThis->renderFailed() : safeThis->showRendered (files);
    });

    menu.addSeparator();
    menu.addItem ("Render the whole kit (one WAV per pad)", [safeThis]
    {
        if (safeThis == nullptr)
            return;

        // Prima il suono di ENGINE va sul pad (se non c'è ancora), così il kit è quello che senti
        if (! safeThis->applied)
            safeThis->changed (false);

        juce::MouseCursor::showWaitCursor();
        const auto files = DrumRender::renderKit (safeThis->drum, DrumRender::folder());
        juce::MouseCursor::hideWaitCursor();
        files.isEmpty() ? safeThis->renderFailed() : safeThis->showRendered (files);
    });

    menu.addSeparator();
    menu.addItem ("Open the folder of the renders", [] { DrumRender::folder().createDirectory(); DrumRender::folder().revealToUser(); });

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (renderButton.get()));
}

void DrumEngineView::renderToWav (const DrumSounds::Custom& sound)
{
    juce::MouseCursor::showWaitCursor();
    const auto file = DrumRender::renderToFile (drum, pad, &sound, DrumRender::folder());
    juce::MouseCursor::hideWaitCursor();
    file == juce::File() ? renderFailed() : showRendered ({ file });
}

void DrumEngineView::showRendered (juce::Array<juce::File> files)
{
    renderedChip->setFiles (std::move (files));
    renderedChip->setVisible (true);
    resized();
    renderedChip->toFront (false);

    if (library->isVisible())
        library->toFront (false);
}

void DrumEngineView::renderFailed()
{
    juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                      .withIconType (juce::MessageBoxIconType::WarningIcon)
                                      .withTitle ("Render not done")
                                      .withMessage ("I can't write in " + DrumRender::folder().getFullPathName())
                                      .withButton ("OK", 0)
                                      .withAssociatedComponent (this),
                                  nullptr);
}

bool DrumEngineView::shouldDropFilesWhenDraggedExternally (const juce::DragAndDropTarget::SourceDetails& details, juce::StringArray& files,
                                                           bool& canMoveFiles)
{
    const auto drag = LibraryPanel::Drag::fromDescription (details.description);

    if (drag.kind != LibraryPanel::Drag::Kind::audio || ! drag.file.existsAsFile())
        return false;

    files.add (drag.file.getFullPathName());
    canMoveFiles = false;
    return true;
}

void DrumEngineView::setLibraryOpen (bool open)
{
    if (open)
    {
        library->reload();
        library->toFront (false);
    }

    library->setVisible (open);
    libraryButton.setToggleState (open, juce::dontSendNotification);
}

void DrumEngineView::paint (juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat();
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff12080a), 0.0f, 0.0f, SolColours::window, 0.0f, 140.0f, false));
    g.fillRect (area);

    // Il titolo con il suo alone rosso
    const auto title = titleLabel.getBounds().toFloat();
    g.setColour (SolColours::accent.withAlpha (0.18f));
    g.fillRoundedRectangle (title.withWidth (title.getWidth() * 0.85f).expanded (4.0f, -4.0f), 6.0f);
    g.setColour (SolColours::accent);
    g.fillRect (title.getX(), title.getBottom() - 2.0f, title.getWidth() * 0.85f, 1.5f);

    // La vista Semplice: le manopole grandi su un pannello con gli angoli tagliati e la riga rossa
    if (simple && ! macroPanel.isEmpty())
    {
        const auto panel = macroPanel.toFloat();
        const auto shape = chamfered (panel, 12.0f);
        g.setGradientFill (juce::ColourGradient (SolColours::raised, 0.0f, panel.getY(), SolColours::panel, 0.0f, panel.getBottom(), false));
        g.fillPath (shape);
        g.setColour (SolColours::accent.withAlpha (0.45f));
        g.strokePath (shape, juce::PathStrokeType (1.0f));
        g.setColour (SolColours::accent.withAlpha (0.3f));
        g.fillRect (panel.getX() + 12.0f, panel.getY(), panel.getWidth() - 12.0f, 4.0f);
        g.setColour (SolColours::accentLight);
        g.fillRect (panel.getX() + 12.0f, panel.getY(), panel.getWidth() - 12.0f, 2.0f);
    }
}

void DrumEngineView::resized()
{
    auto area = getLocalBounds().reduced (10);
    auto header = area.removeFromTop (30);
    titleLabel.setBounds (header.removeFromLeft (190));
    header.removeFromLeft (6);
    padBox.setBounds (header.removeFromLeft (160).reduced (0, 3));
    header.removeFromLeft (8);

    renderButton->setBounds (header.removeFromRight (96));
    header.removeFromRight (4);
    saveButton.setBounds (header.removeFromRight (90).reduced (0, 2));
    header.removeFromRight (6);
    revertButton.setBounds (header.removeFromRight (74).reduced (0, 2));
    header.removeFromRight (6);
    playButton.setBounds (header.removeFromRight (60).reduced (0, 2));
    header.removeFromRight (6);
    autoPlay.setBounds (header.removeFromRight (86));
    header.removeFromRight (6);
    nameLabel.setBounds (header.removeFromLeft (std::min (180, header.getWidth())).reduced (0, 3));
    area.removeFromTop (6);

    // La barra: le viste, le famiglie, GENERATE, MUTATE, Amount
    auto toolbar = area.removeFromTop (28);
    libraryButton.setBounds (toolbar.removeFromLeft (76).reduced (1, 3));
    toolbar.removeFromLeft (6);
    simpleButton.setBounds (toolbar.removeFromLeft (68).reduced (1, 3));
    advancedButton.setBounds (toolbar.removeFromLeft (80).reduced (1, 3));
    toolbar.removeFromLeft (8);

    for (auto& button : familyButtons)
        button->setBounds (toolbar.removeFromLeft (46).reduced (1, 3));

    toolbar.removeFromLeft (8);
    generateButton->setBounds (toolbar.removeFromLeft (104));
    toolbar.removeFromLeft (4);
    mutateButton->setBounds (toolbar.removeFromLeft (90));
    toolbar.removeFromLeft (6);
    amountSlider.setBounds (toolbar.removeFromLeft (std::min (110, toolbar.getWidth())).reduced (0, 4));
    area.removeFromTop (8);

    // Il cassetto LIBRARY: a sinistra, sopra tutto il resto
    library->setBounds (area.withWidth (std::min (310, area.getWidth() / 2)));

    // Gli ultimi suoni: pulsantini in basso a destra sul display; il file del Render in basso a sinistra
    auto placeHistory = [this] (juce::Rectangle<int> display)
    {
        auto bottom = display.reduced (8).removeFromBottom (26);
        renderedChip->setBounds (bottom.withWidth (std::min (renderedChip->idealWidth(), bottom.getWidth() - 8 * 25)));

        auto row = display.reduced (8).removeFromBottom (18);

        for (auto it = historyButtons.rbegin(); it != historyButtons.rend(); ++it)
        {
            (*it)->setBounds (row.removeFromRight (22));
            row.removeFromRight (3);
            (*it)->toFront (false);
        }

        if (library->isVisible())
            library->toFront (false);
    };

    if (simple)
    {
        macroPanel = area.removeFromBottom (118);
        area.removeFromBottom (8);
        scope->setBounds (area);
        placeHistory (area);

        auto knobs = macroPanel.reduced (10, 8).withTrimmedTop (4);
        const auto width = std::min (96, knobs.getWidth() / (int) macroKnobs.size());
        knobs = knobs.withSizeKeepingCentre (width * (int) macroKnobs.size(), knobs.getHeight());

        for (auto& knob : macroKnobs)
            knob->setBounds (knobs.removeFromLeft (width));

        return;
    }

    macroPanel = {};

    // In basso la catena, sopra gli strati; il display prende quello che resta
    const auto layerWidth = (area.getWidth() - 3 * 6) / 4;
    auto layersHeight = 0;

    for (auto& module : layers)
        layersHeight = std::max (layersHeight, module->preferredHeight (layerWidth));

    auto knobsInChain = 0;

    for (auto& module : chain)
        knobsInChain += std::max (1, module->knobCount());

    // In fondo le due modulazioni, una accanto all'altra
    auto modRow = area.removeFromBottom (24 + Knob::height + 6);
    area.removeFromBottom (6);
    const auto modWidth = (modRow.getWidth() - 6) / 2;
    mods[0]->setBounds (modRow.removeFromLeft (modWidth));
    mods[1]->setBounds (modRow.withTrimmedLeft (6));

    const auto chainHeight = 24 + 22 + Knob::height + 6;
    auto chainRow = area.removeFromBottom (chainHeight);
    area.removeFromBottom (6);
    auto layerRow = area.removeFromBottom (layersHeight);
    area.removeFromBottom (8);
    scope->setBounds (area);
    placeHistory (area);

    for (size_t i = 0; i < layers.size(); ++i)
    {
        layers[i]->setBounds (layerRow.removeFromLeft (layerWidth));
        layerRow.removeFromLeft (6);
    }

    // Ogni modulo ha posto per le sue manopole (e i bordi); quello che avanza si divide in proporzione
    auto needed = 6 * ((int) chain.size() - 1);

    for (auto& module : chain)
        needed += module->minimumWidth();

    const auto spare = std::max (0, chainRow.getWidth() - needed) / (double) knobsInChain;

    for (size_t i = 0; i < chain.size(); ++i)
    {
        const auto knobs = std::max (1, chain[i]->knobCount());
        const auto width = i + 1 == chain.size() ? chainRow.getWidth() : chain[i]->minimumWidth() + (int) (spare * knobs);
        chain[i]->setBounds (chainRow.removeFromLeft (width));
        chainRow.removeFromLeft (6);
    }
}

//==============================================================================

namespace
{
    juce::Rectangle<int> lastEngineBounds; // dov'era la finestra l'ultima volta (finché Sol DAW è aperto)
}

DrumEngineWindow::DrumEngineWindow (SolDrumProcessor& drum, int pad, juce::Component& placeNear)
    : juce::DocumentWindow ("Sol Drum ENGINE", SolColours::window, juce::DocumentWindow::closeButton),
      view (drum, pad),
      zoom (ZoomHost::sized (view, 920, 690))
{
    setUsingNativeTitleBar (true);
    setResizable (true, false);
    setResizeLimits (736, 552, 4000, 3000);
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

DrumEngineWindow::~DrumEngineWindow()
{
    lastEngineBounds = getBounds();
}

void DrumEngineWindow::closeButtonPressed()
{
    if (onCloseRequested != nullptr)
        onCloseRequested();
}
