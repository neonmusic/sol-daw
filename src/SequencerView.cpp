#include "SequencerView.h"
#include <set>
#include "FileDialogs.h"
#include "SolColours.h"

namespace
{
    const juce::Colour headerRed { 0xff4a1014 }; // la testa degli strumenti speciali, come Sol Drum
    const juce::Colour bottomRed { 0xff140a0b };

    constexpr float drumGate = 1.0f;  // un colpo di batteria: tutto lo step (un Release corto non lo taglia)
    constexpr float notesGate = 0.75f;

    // Il colore di un pad dal suo nome: cassa rossa, rullante e clap ambra, charleston e piatti viola...
    juce::Colour padColour (const juce::String& name)
    {
        const auto lower = name.toLowerCase();
        const auto has = [&] (std::initializer_list<const char*> words)
        {
            for (auto* word : words)
                if (lower.contains (word))
                    return true;

            return false;
        };

        if (lower == "empty")                                   return juce::Colour (0xff4a4d55);
        if (has ({ "kick", "bd", "bass drum" }))                return juce::Colour (0xffe0465a);
        if (has ({ "snare", "clap", "rim", "sd" }))             return juce::Colour (0xffe8a040);
        if (has ({ "hat", "hh" }))                              return juce::Colour (0xffb07cff);
        if (has ({ "crash", "ride", "cym", "splash", "china" })) return juce::Colour (0xff8a8cff);
        if (has ({ "tom", "conga", "bongo" }))                  return juce::Colour (0xffd0643c);
        return juce::Colour (0xffd4537e);
    }

    juce::String percent (float value)
    {
        return juce::String (juce::roundToInt (value * 100.0f)) + "%";
    }
}

//==============================================================================
// La griglia dei quadratini: a sinistra il nome della riga con M e S, poi 16 step (la pagina)

class SequencerView::Grid final : public juce::Component
{
public:
    explicit Grid (SequencerView& owner) : view (owner) {}

    static constexpr int nameWidth = 120, rowHeight = 18, rowGap = 2;
    static constexpr float cellGap = 2.0f, groupGap = 5.0f;

    struct Row
    {
        int pitch;
        juce::String name;
        juce::Colour colour;
        bool strong = false;   // la tonica: la riga si vede un po' di più
        bool offScale = false; // una nota fuori scala che ha dei quadratini accesi
    };

    std::vector<Row> rows;
    int playingStep = -1;

    int heightFor() const { return std::max (1, (int) rows.size()) * (rowHeight + rowGap); }

    // Dove sta la colonna c (0-15) in una griglia larga width: x e larghezza. La usa anche il righello
    static std::pair<float, float> column (int width, int c)
    {
        const auto left = (float) nameWidth + 4.0f;
        const auto cell = ((float) width - left - 15.0f * cellGap - 3.0f * groupGap - 2.0f) / 16.0f;
        return { left + (float) c * (cell + cellGap) + (float) (c / 4) * groupGap, cell };
    }

    juce::Rectangle<float> cellArea (int c, int r) const
    {
        const auto [x, w] = column (getWidth(), c);
        return { x, (float) (r * (rowHeight + rowGap)) + 1.0f, w, (float) rowHeight };
    }

    int rowAt (int y) const
    {
        const auto r = y / (rowHeight + rowGap);
        return juce::isPositiveAndBelow (r, (int) rows.size()) ? r : -1;
    }

    int columnAt (float x) const
    {
        for (int c = 0; c < Steps::pageSteps; ++c)
        {
            const auto [left, w] = column (getWidth(), c);

            if (x >= left - cellGap * 0.5f && x < left + w + cellGap * 0.5f + (c % 4 == 3 ? groupGap : 0.0f))
                return c;
        }

        return -1;
    }

    juce::Rectangle<float> muteArea (int r) const  { return { (float) nameWidth - 38.0f, (float) (r * (rowHeight + rowGap)) + 3.0f, 16.0f, 14.0f }; }
    juce::Rectangle<float> soloArea (int r) const  { return { (float) nameWidth - 19.0f, (float) (r * (rowHeight + rowGap)) + 3.0f, 16.0f, 14.0f }; }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (SolColours::panel);
        auto* sequencer = view.sequencer();

        if (sequencer == nullptr)
            return;

        const auto& state = sequencer->getState();
        const auto& pattern = view.shownPattern();
        const auto& original = state.current();
        const auto evolving = &pattern != &original;
        const auto anySolo = ! state.soloed.empty();

        for (int r = 0; r < (int) rows.size(); ++r)
        {
            const auto& row = rows[(size_t) r];
            const auto muted = state.isMuted (row.pitch) || (anySolo && ! state.isSoloed (row.pitch));
            const auto colour = muted ? row.colour.withSaturation (0.15f).darker (0.4f) : row.colour;

            // Il nome, con la sua striscia di colore, M e S
            const juce::Rectangle<float> name (0.0f, (float) (r * (rowHeight + rowGap)) + 1.0f, (float) nameWidth, (float) rowHeight);
            g.setColour (row.strong ? SolColours::raisedLight : SolColours::raised);
            g.fillRect (name);
            g.setColour (row.colour);
            g.fillRect (name.withWidth (3.0f));
            g.setColour (row.offScale ? SolColours::textDim : (row.strong ? juce::Colours::white : row.colour.brighter (0.3f)));
            g.setFont (juce::FontOptions (11.5f, row.strong ? juce::Font::bold : juce::Font::plain));
            g.drawFittedText (row.name, name.withTrimmedLeft (8.0f).withTrimmedRight (42.0f).toNearestInt(), juce::Justification::centredLeft, 1);

            const auto drawSwitch = [&] (juce::Rectangle<float> area, const char* letter, bool on, juce::Colour onColour)
            {
                g.setColour (on ? onColour : SolColours::panel);
                g.fillRoundedRectangle (area, 2.0f);
                g.setColour (on ? juce::Colours::white : SolColours::textDim);
                g.setFont (juce::FontOptions (10.0f, juce::Font::bold));
                g.drawText (letter, area, juce::Justification::centred);
            };

            drawSwitch (muteArea (r), "M", state.isMuted (row.pitch), SolColours::accent);
            drawSwitch (soloArea (r), "S", state.isSoloed (row.pitch), SolColours::violetDark);

            for (int c = 0; c < Steps::pageSteps; ++c)
            {
                const auto step = view.page * Steps::pageSteps + c;
                const auto cell = cellArea (c, r);

                if (step >= pattern.steps)
                {
                    g.setColour (SolColours::gridLine);
                    g.drawRoundedRectangle (cell.reduced (0.5f), 2.0f, 1.0f);
                    continue;
                }

                const auto playing = step == playingStep;
                auto empty = c % 4 == 0 ? SolColours::raisedLight : SolColours::raised;

                if (row.strong)
                    empty = empty.brighter (0.08f);

                if (playing)
                    empty = empty.brighter (0.25f);

                const auto* hit = pattern.find (step, row.pitch);

                if (hit == nullptr)
                {
                    g.setColour (empty);
                    g.fillRoundedRectangle (cell, 2.0f);

                    // Evolution l'ha tolto: un contorno viola leggero dove c'era
                    if (evolving && original.find (step, row.pitch) != nullptr)
                    {
                        g.setColour (SolColours::violet.withAlpha (0.45f));
                        g.drawRoundedRectangle (cell.reduced (1.0f), 2.0f, 1.0f);
                    }

                    continue;
                }

                drawHit (g, *hit, cell, playing ? colour.brighter (0.5f) : colour, empty);

                // Evolution l'ha cambiato o aggiunto: il contorno viola che brilla
                if (evolving)
                {
                    const auto* before = original.find (step, row.pitch);

                    if (before == nullptr || before->velocity != hit->velocity || before->repeats != hit->repeats)
                    {
                        g.setColour (SolColours::magenta.withAlpha (0.35f));
                        g.drawRoundedRectangle (cell.expanded (1.5f), 3.0f, 2.0f);
                        g.setColour (SolColours::magenta);
                        g.drawRoundedRectangle (cell, 2.0f, 1.2f);
                    }
                }

                // Il chiodo: un pallino bianco con l'anello viola
                if (hit->pinned)
                {
                    const juce::Rectangle<float> pin (cell.getX() + 3.0f, cell.getY() + 3.0f, 5.0f, 5.0f);
                    g.setColour (SolColours::violetDark);
                    g.fillEllipse (pin.expanded (1.5f));
                    g.setColour (juce::Colours::white);
                    g.fillEllipse (pin);
                }
            }
        }

        // Chord: le altre note dell'accordo di ogni quadratino acceso, come contorni nelle loro righe
        if (state.voice == Steps::Voice::chord && ! view.drumView())
        {
            for (const auto& hit : pattern.hits)
            {
                const auto c = hit.step - view.page * Steps::pageSteps;

                if (! juce::isPositiveAndBelow (c, Steps::pageSteps) || hit.step >= pattern.steps)
                    continue;

                std::array<int, 4> tones {};
                const auto count = Steps::chordTones (state, hit.pitch, tones);

                for (int t = 1; t < count; ++t)
                    for (int r = 0; r < (int) rows.size(); ++r)
                        if (rows[(size_t) r].pitch == tones[(size_t) t] && pattern.find (hit.step, tones[(size_t) t]) == nullptr)
                        {
                            g.setColour (rows[(size_t) r].colour.withAlpha (0.75f));
                            g.drawRoundedRectangle (cellArea (c, r).reduced (1.0f), 2.0f, 1.5f);
                        }
            }
        }

        // La colonna che suona: un contorno viola che brilla
        if (playingStep >= 0 && playingStep / Steps::pageSteps == view.page && ! rows.empty())
        {
            const auto c = playingStep % Steps::pageSteps;
            const auto top = cellArea (c, 0), bottom = cellArea (c, (int) rows.size() - 1);
            const auto band = top.getUnion (bottom).expanded (1.5f, 0.0f);

            for (int i = 3; i >= 1; --i)
            {
                g.setColour (SolColours::violet.withAlpha (0.12f));
                g.drawRoundedRectangle (band.expanded ((float) i), 3.0f, 2.0f);
            }

            g.setColour (SolColours::violet);
            g.drawRoundedRectangle (band, 2.5f, 1.2f);
        }
    }

    void drawHit (juce::Graphics& g, const Steps::Hit& hit, juce::Rectangle<float> cell, juce::Colour colour, juce::Colour empty)
    {
        const auto drawValue = [&] (const juce::String& text)
        {
            if (cell.getWidth() < 24.0f)
                return;

            g.setColour (juce::Colours::white.withAlpha (0.9f));
            g.setFont (juce::FontOptions (10.0f, juce::Font::bold));
            g.drawText (text, cell, juce::Justification::centred);
        };

        switch (view.mode)
        {
            case Mode::note:
            {
                // Acceso: il suo colore che brilla, più forte con una velocity alta
                g.setColour (colour.withAlpha (0.22f));
                g.fillRoundedRectangle (cell.expanded (1.5f), 3.0f);
                g.setColour (colour.withMultipliedBrightness (0.65f + 0.35f * (float) hit.velocity / 127.0f));
                g.fillRoundedRectangle (cell, 2.0f);
                g.setColour (colour.brighter (0.6f).withAlpha (0.8f));
                g.fillRect (cell.reduced (2.0f, 0.0f).withHeight (1.5f).translated (0.0f, 1.0f));

                // Chance sotto il 100%: un angolino scuro
                if (hit.chance < 1.0f)
                {
                    juce::Path corner;
                    corner.addTriangle (cell.getRight() - 7.0f, cell.getBottom(), cell.getRight(), cell.getBottom(), cell.getRight(), cell.getBottom() - 7.0f);
                    g.setColour (SolColours::window.withAlpha (0.7f));
                    g.fillPath (corner);
                }

                // Repeat: le righine che lo dividono; Nudge: un segno in alto, spostato
                for (int k = 1; k < hit.repeats; ++k)
                {
                    g.setColour (SolColours::window.withAlpha (0.6f));
                    g.fillRect (cell.getX() + cell.getWidth() * (float) k / (float) hit.repeats - 0.75f, cell.getY() + 3.0f, 1.5f, cell.getHeight() - 6.0f);
                }

                if (! juce::exactlyEqual (hit.nudge, 0.0f))
                {
                    g.setColour (juce::Colours::white.withAlpha (0.85f));
                    g.fillRect (cell.getCentreX() + hit.nudge * cell.getWidth() - 1.0f, cell.getY(), 2.0f, 4.0f);
                }

                return;
            }

            case Mode::velocity:
            {
                g.setColour (colour.withAlpha (0.25f).overlaidWith (empty.withAlpha (0.4f)));
                g.fillRoundedRectangle (cell, 2.0f);
                const auto height = cell.getHeight() * (float) hit.velocity / 127.0f;
                g.setColour (colour);
                g.fillRoundedRectangle (cell.withTop (cell.getBottom() - height), 2.0f);
                drawValue (juce::String (hit.velocity));
                return;
            }

            case Mode::gate:
            {
                g.setColour (colour.withAlpha (0.25f).overlaidWith (empty.withAlpha (0.4f)));
                g.fillRoundedRectangle (cell, 2.0f);
                g.setColour (colour);
                g.fillRoundedRectangle (cell.withWidth (cell.getWidth() * hit.gate), 2.0f);
                drawValue (percent (hit.gate));
                return;
            }

            case Mode::chance:
            {
                g.setColour (empty);
                g.fillRoundedRectangle (cell, 2.0f);
                g.setColour (colour.withAlpha (0.2f + 0.8f * hit.chance));
                g.fillRoundedRectangle (cell, 2.0f);
                drawValue (percent (hit.chance));
                return;
            }

            case Mode::repeat:
            {
                // Tanti blocchetti quanti i colpi
                g.setColour (colour.withAlpha (0.25f).overlaidWith (empty.withAlpha (0.4f)));
                g.fillRoundedRectangle (cell, 2.0f);
                const auto inner = cell.reduced (2.0f, 3.0f);
                const auto piece = inner.getWidth() / (float) hit.repeats;
                g.setColour (colour);

                for (int k = 0; k < hit.repeats; ++k)
                    g.fillRoundedRectangle (inner.withX (inner.getX() + piece * (float) k).withWidth (std::max (1.0f, piece - 1.5f)), 1.5f);

                if (hit.repeats > 1)
                    drawValue (juce::String::fromUTF8 ("\xc3\x97") + juce::String (hit.repeats));

                return;
            }

            case Mode::nudge:
            {
                // Il blocchetto spostato dal centro: a sinistra prima, a destra dopo
                g.setColour (colour.withAlpha (0.25f).overlaidWith (empty.withAlpha (0.4f)));
                g.fillRoundedRectangle (cell, 2.0f);
                g.setColour (juce::Colours::white.withAlpha (0.2f));
                g.fillRect (cell.getCentreX() - 0.5f, cell.getY() + 2.0f, 1.0f, cell.getHeight() - 4.0f);

                const auto width = cell.getWidth() * 0.3f;
                const auto x = cell.getCentreX() - width * 0.5f + hit.nudge * cell.getWidth();
                g.setColour (colour);
                g.fillRoundedRectangle (juce::Rectangle<float> (x, cell.getY() + 2.0f, width, cell.getHeight() - 4.0f).getIntersection (cell), 1.5f);

                if (! juce::exactlyEqual (hit.nudge, 0.0f))
                    drawValue ((hit.nudge > 0.0f ? "+" : "") + juce::String (juce::roundToInt (hit.nudge * 100.0f)) + "%");

                return;
            }
        }
    }

    void mouseDown (const juce::MouseEvent& event) override
    {
        auto* sequencer = view.sequencer();
        const auto r = rowAt (event.y);

        if (sequencer == nullptr || r < 0)
            return;

        const auto& row = rows[(size_t) r];

        // La colonna dei nomi: M, S, ascoltare la riga, o il suo menu
        if (event.x < nameWidth)
        {
            if (event.mods.isPopupMenu())
            {
                juce::PopupMenu menu;
                menu.addSectionHeader (row.name);
                view.addRowItems (menu, row.pitch, row.name);
                menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition());
            }
            else if (muteArea (r).contains (event.position))
            {
                view.edit ([pitch = row.pitch] (Steps::State& s)
                {
                    if (s.isMuted (pitch)) s.muted.erase (std::find (s.muted.begin(), s.muted.end(), pitch));
                    else                   s.muted.push_back (pitch);
                });
            }
            else if (soloArea (r).contains (event.position))
            {
                view.edit ([pitch = row.pitch] (Steps::State& s)
                {
                    if (s.isSoloed (pitch)) s.soloed.erase (std::find (s.soloed.begin(), s.soloed.end(), pitch));
                    else                    s.soloed.push_back (pitch);
                });
            }
            else
            {
                view.audition (row.pitch);
            }

            return;
        }

        const auto c = columnAt (event.position.x);
        const auto step = view.page * Steps::pageSteps + c;

        if (c < 0 || step >= sequencer->getState().current().steps)
            return;

        if (event.mods.isPopupMenu())
        {
            showCellMenu (step, r);
            return;
        }

        const auto* hit = sequencer->getState().current().find (step, row.pitch);
        sequencer->beginEdit();
        dragging = true;

        if (view.mode == Mode::note)
        {
            paintOn = hit == nullptr;
            lastCell = { -1, -1 };
            paintCell (step, r);

            if (paintOn)
                view.audition (row.pitch);
        }
        else
        {
            // Negli altri modi un quadratino spento si accende, e trascinando si cambia subito il suo valore; un clic
            // secco su uno acceso lo spegne (vedi mouseUp)
            turnOffOnClick = hit != nullptr;

            if (hit == nullptr)
            {
                paintOn = true;
                lastCell = { -1, -1 };
                paintCell (step, r);
                view.audition (row.pitch);
                hit = sequencer->getState().current().find (step, row.pitch);

                if (hit == nullptr)
                {
                    dragging = false;
                    return;
                }
            }

            dragStep = step;
            dragPitch = row.pitch;
            dragStart = view.mode == Mode::velocity ? (float) hit->velocity / 127.0f
                      : view.mode == Mode::gate     ? hit->gate
                      : view.mode == Mode::chance   ? hit->chance
                      : view.mode == Mode::repeat   ? (float) (hit->repeats - 1) / 7.0f
                                                    : hit->nudge;
        }
    }

    void mouseDrag (const juce::MouseEvent& event) override
    {
        auto* sequencer = view.sequencer();

        if (sequencer == nullptr || ! dragging)
            return;

        if (view.mode == Mode::note)
        {
            const auto r = rowAt (juce::jlimit (0, getHeight() - 1, event.y));
            const auto c = columnAt (event.position.x);

            if (r >= 0 && c >= 0)
                paintCell (view.page * Steps::pageSteps + c, r);

            return;
        }

        if (dragStep < 0)
            return;

        if (event.getDistanceFromDragStart() > 2)
            turnOffOnClick = false;

        // In su di più, in giù di meno: 120 punti per tutta la corsa. Nudge si trascina di lato: la larghezza di un
        // quadratino è uno step intero
        const auto value = juce::jlimit (0.0f, 1.0f, dragStart - (float) event.getDistanceFromDragStartY() / 120.0f);
        auto state = sequencer->getState();

        if (auto* hit = state.current().find (dragStep, dragPitch))
        {
            if (view.mode == Mode::velocity)    hit->velocity = juce::jlimit (1, 127, juce::roundToInt (value * 127.0f));
            else if (view.mode == Mode::gate)   hit->gate = juce::jlimit (0.05f, 1.0f, value);
            else if (view.mode == Mode::chance) hit->chance = juce::jlimit (0.01f, 1.0f, value);
            else if (view.mode == Mode::repeat) hit->repeats = 1 + juce::roundToInt (value * 7.0f);
            else
            {
                const auto cellWidth = column (getWidth(), 0).second;
                const auto nudge = dragStart + (float) event.getDistanceFromDragStartX() / std::max (1.0f, cellWidth);
                hit->nudge = juce::jlimit (-0.5f, 0.5f, (float) juce::roundToInt (nudge * 100.0f) / 100.0f);
            }

            sequencer->setState (std::move (state));
            repaint();
        }
    }

    void mouseUp (const juce::MouseEvent& event) override
    {
        // Un clic senza trascinare su un quadratino che era acceso: si spegne (lo stesso passo di Annulla del clic)
        if (turnOffOnClick && dragStep >= 0 && event.getDistanceFromDragStart() <= 2)
            if (auto* sequencer = view.sequencer())
            {
                auto state = sequencer->getState();
                state.current().remove (dragStep, dragPitch);
                sequencer->setState (std::move (state));
                view.refresh();
            }

        turnOffOnClick = false;
        dragging = false;
        dragStep = -1;
        view.updateControls();
    }

    void mouseDoubleClick (const juce::MouseEvent& event) override
    {
        // Negli altri modi il doppio clic riporta il quadratino al suo valore di partenza
        const auto r = rowAt (event.y);
        const auto c = columnAt (event.position.x);

        if (view.mode == Mode::note || r < 0 || c < 0)
            return;

        const auto step = view.page * Steps::pageSteps + c;
        const auto gate = view.drumView() ? drumGate : notesGate;

        view.edit ([step, pitch = rows[(size_t) r].pitch, mode = view.mode, gate] (Steps::State& s)
        {
            if (auto* hit = s.current().find (step, pitch))
            {
                if (mode == Mode::velocity)    hit->velocity = 100;
                else if (mode == Mode::gate)   hit->gate = gate;
                else if (mode == Mode::chance) hit->chance = 1.0f;
                else if (mode == Mode::repeat) hit->repeats = 1;
                else                           hit->nudge = 0.0f;
            }
        });
    }

private:
    // Accende o spegne il quadratino (durante il trascinamento: una volta sola per quadratino)
    void paintCell (int step, int r)
    {
        auto* sequencer = view.sequencer();

        if (sequencer == nullptr || std::pair (step, r) == lastCell || step >= sequencer->getState().current().steps)
            return;

        lastCell = { step, r };
        auto state = sequencer->getState();
        const auto pitch = rows[(size_t) r].pitch;

        if (paintOn)
        {
            if (state.current().find (step, pitch) != nullptr)
                return;

            // Il primo quadratino di un sequencer spento e vuoto lo accende
            if (! state.on && state.isEmpty())
                state.on = true;

            // Mono: una nota per step, la nuova prende il posto delle altre
            if (state.voice == Steps::Voice::mono && ! view.drumView())
                state.current().hits.erase (std::remove_if (state.current().hits.begin(), state.current().hits.end(),
                                                            [step] (const Steps::Hit& h) { return h.step == step; }),
                                            state.current().hits.end());

            Steps::Hit hit;
            hit.step = step;
            hit.pitch = pitch;
            hit.gate = view.drumView() ? drumGate : notesGate;
            state.current().set (hit);
        }
        else
        {
            state.current().remove (step, pitch);
        }

        sequencer->setState (std::move (state));
        view.refresh();
    }

    void showCellMenu (int step, int r)
    {
        auto* sequencer = view.sequencer();
        const auto row = rows[(size_t) r];
        const auto* hit = sequencer->getState().current().find (step, row.pitch);
        const auto lit = hit != nullptr;
        const auto gate = view.drumView() ? drumGate : notesGate;

        juce::PopupMenu menu;
        menu.addSectionHeader ("Step " + juce::String (step + 1) + " - " + row.name);

        menu.addItem (lit ? "Turn it off" : "Light it", [this, step, pitch = row.pitch, lit, gate, mono = ! view.drumView()]
        {
            view.edit ([=] (Steps::State& s)
            {
                if (lit)
                {
                    s.current().remove (step, pitch);
                    return;
                }

                if (! s.on && s.isEmpty())
                    s.on = true;

                if (mono && s.voice == Steps::Voice::mono)
                    s.current().hits.erase (std::remove_if (s.current().hits.begin(), s.current().hits.end(),
                                                            [step] (const Steps::Hit& h) { return h.step == step; }),
                                            s.current().hits.end());

                Steps::Hit newHit;
                newHit.step = step;
                newHit.pitch = pitch;
                newHit.gate = gate;
                s.current().set (newHit);
            });
        });

        if (lit)
        {
            const auto setter = [this, step, pitch = row.pitch] (std::function<void (Steps::Hit&)> change)
            {
                return [this, step, pitch, change]
                {
                    view.edit ([=] (Steps::State& s)
                    {
                        if (auto* h = s.current().find (step, pitch))
                            change (*h);
                    });
                };
            };

            juce::PopupMenu velocity, gates, chance, repeats, nudges;

            for (auto value : { 127, 110, 100, 80, 60, 40, 20 })
                velocity.addItem (juce::String (value) + (value == 127 ? " (max)" : ""), true, hit->velocity == value,
                                  setter ([value] (Steps::Hit& h) { h.velocity = value; }));

            for (auto value : { 1.0f, 0.75f, 0.5f, 0.25f, 0.1f })
                gates.addItem (percent (value), true, std::abs (hit->gate - value) < 0.005f, setter ([value] (Steps::Hit& h) { h.gate = value; }));

            for (auto value : { 1.0f, 0.75f, 0.5f, 0.25f, 0.1f })
                chance.addItem (percent (value), true, std::abs (hit->chance - value) < 0.005f, setter ([value] (Steps::Hit& h) { h.chance = value; }));

            for (auto value : { 1, 2, 3, 4, 6, 8 })
                repeats.addItem (value == 1 ? juce::String ("1 (once)") : juce::String::fromUTF8 ("\xc3\x97") + juce::String (value), true,
                                 hit->repeats == value, setter ([value] (Steps::Hit& h) { h.repeats = value; }));

            for (auto value : { -0.5f, -0.25f, -0.1f, 0.0f, 0.1f, 0.25f, 0.5f })
                nudges.addItem (value < 0.0f ? percent (-value) + " earlier" : value > 0.0f ? percent (value) + " later" : juce::String ("On the step"), true,
                                std::abs (hit->nudge - value) < 0.005f, setter ([value] (Steps::Hit& h) { h.nudge = value; }));

            menu.addSubMenu ("Velocity", velocity);
            menu.addSubMenu ("Gate (how long it lasts)", gates);
            menu.addSubMenu ("Chance (how often it plays)", chance);
            menu.addSubMenu ("Repeat (hits in the step)", repeats);
            menu.addSubMenu ("Nudge (a little earlier or later)", nudges);
            menu.addItem (juce::String (hit->pinned ? "Pinned" : "Pin") + " (Evolution and Variation never change it)", true, hit->pinned,
                          setter ([] (Steps::Hit& h) { h.pinned = ! h.pinned; }));
        }

        menu.addSeparator();
        juce::PopupMenu rowMenu, patternMenu;
        view.addRowItems (rowMenu, row.pitch, row.name);
        view.addPatternItems (patternMenu);
        menu.addSubMenu ("Row \"" + row.name + "\"", rowMenu);
        menu.addSubMenu ("Pattern " + juce::String::charToString ((juce::juce_wchar) ('A' + sequencer->getState().pattern)), patternMenu);
        menu.addSeparator();
        menu.addItem ("Undo", sequencer->canUndo(), false, [this] { if (auto* s = view.sequencer()) { s->undo(); view.refresh(); } });
        menu.addItem ("Redo", sequencer->canRedo(), false, [this] { if (auto* s = view.sequencer()) { s->redo(); view.refresh(); } });
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition());
    }

    SequencerView& view;
    bool dragging = false, paintOn = true, turnOffOnClick = false;
    std::pair<int, int> lastCell { -1, -1 };
    int dragStep = -1, dragPitch = 0;
    float dragStart = 0.0f;
};

//==============================================================================
// Il righello sopra la griglia: i numeri degli step della pagina, quello che suona in viola

class SequencerView::Ruler final : public juce::Component
{
public:
    explicit Ruler (SequencerView& owner) : view (owner) {}

    int playingStep = -1;

    void paint (juce::Graphics& g) override
    {
        auto* sequencer = view.sequencer();

        if (sequencer == nullptr)
            return;

        const auto steps = sequencer->getState().current().steps;
        g.setFont (juce::FontOptions (11.0f));

        for (int c = 0; c < Steps::pageSteps; ++c)
        {
            const auto step = view.page * Steps::pageSteps + c;
            const auto [x, w] = Grid::column (getWidth(), c);
            const juce::Rectangle<float> area (x, 0.0f, w, (float) getHeight());

            g.setColour (step == playingStep ? SolColours::violet
                         : step >= steps     ? SolColours::outline
                         : c % 4 == 0        ? SolColours::text
                                             : SolColours::textDim);
            g.drawText (juce::String (step + 1), area, juce::Justification::centred);
        }
    }

private:
    SequencerView& view;
};

//==============================================================================

SequencerView::SequencerView (AudioEngine& engineToUse) : engine (engineToUse)
{
    grid = std::make_unique<Grid> (*this);
    ruler = std::make_unique<Ruler> (*this);

    const auto setUpButton = [this] (juce::TextButton& button, const juce::String& tip)
    {
        button.setWantsKeyboardFocus (false);
        button.setTooltip (tip);
        button.setColour (juce::TextButton::buttonOnColourId, SolColours::accent);
        addAndMakeVisible (button);
    };

    setUpButton (powerButton, "Turn Sol Sequencer on or off: when it's on it plays this track's instrument, together with the clips");
    powerButton.onClick = [this] { edit ([] (Steps::State& s) { s.on = ! s.on; }); };

    for (int i = 0; i < Steps::numPatterns; ++i)
    {
        auto& button = patternButtons[(size_t) i];
        button.setButtonText (juce::String::charToString ((juce::juce_wchar) ('A' + i)));
        setUpButton (button, "Pattern " + button.getButtonText() + ": click to play it. Right-click: copy, clear");
        button.onClick = [this, i]
        {
            if (juce::ModifierKeys::getCurrentModifiers().isPopupMenu())
                return;

            if (auto* s = sequencer())
            {
                auto state = s->getState();
                state.pattern = i;
                s->setState (std::move (state));
                page = 0;
                refresh();
            }
        };
        button.addMouseListener (this, false);
    }

    const std::array<const char*, 6> modeNames { "Note", "Velocity", "Gate", "Chance", "Repeat", "Nudge" };
    const std::array<const char*, 6> modeTips { "Click a square to light it or turn it off; drag to light many",
                                                "How hard each note plays: drag a lit square up or down",
                                                "How long each note lasts (a part of the step): drag a lit square up or down",
                                                "How often each note plays: at 50% it plays one time out of two. Drag a lit square up or down",
                                                "How many hits in the step (ratchet): drag a lit square up or down",
                                                "A little earlier or later than the step: drag a lit square left or right" };

    for (size_t i = 0; i < modeButtons.size(); ++i)
    {
        modeButtons[i].setButtonText (modeNames[i]);
        setUpButton (modeButtons[i], modeTips[i]);
        modeButtons[i].setColour (juce::TextButton::buttonOnColourId, SolColours::violetDark);
        modeButtons[i].onClick = [this, i] { setMode ((Mode) i); };
    }

    setUpButton (undoButton, "Undo the last change to the sequencer");
    undoButton.onClick = [this] { if (auto* s = sequencer()) { s->undo(); refresh(); } };
    setUpButton (redoButton, "Redo");
    redoButton.onClick = [this] { if (auto* s = sequencer()) { s->redo(); refresh(); } };

    for (size_t i = 0; i < pageButtons.size(); ++i)
    {
        pageButtons[i].setButtonText (juce::String ((int) i + 1));
        setUpButton (pageButtons[i], "Steps " + juce::String ((int) i * 16 + 1) + "-" + juce::String ((int) i * 16 + 16));
        pageButtons[i].setColour (juce::TextButton::buttonOnColourId, SolColours::violetDark);
        pageButtons[i].onClick = [this, i]
        {
            follow = false;
            showPage ((int) i);
        };
    }

    setUpButton (followButton, "While it plays, the page follows the step that plays");
    followButton.setColour (juce::TextButton::buttonOnColourId, SolColours::violetDark);
    followButton.onClick = [this] { follow = ! follow; updateControls(); };

    setUpButton (stepsButton, "How many steps the pattern has (1 to 64)");
    stepsButton.onClick = [this] { showStepsMenu(); };
    setUpButton (rateButton, "How long each step is");
    rateButton.onClick = [this] { showRateMenu(); };
    setUpButton (scaleButton, "The scale: the rows are its notes. Changing it, the notes follow");
    scaleButton.onClick = [this] { showScaleMenu(); };
    setUpButton (voiceButton, "Poly: every lit square plays. Mono: one note per step. Chord: every square plays a chord of the scale");
    voiceButton.onClick = [this] { showVoiceMenu(); };
    setUpButton (chainButton, "Chain: patterns played one after the other, like A A B A");
    chainButton.onClick = [this] { showChainMenu(); };

    for (auto* label : { &pageLabel, &viewLabel, &swingLabel })
    {
        label->setColour (juce::Label::textColourId, SolColours::textDim);
        label->setFont (juce::FontOptions (12.0f));
        addAndMakeVisible (*label);
    }

    pageLabel.setText ("Page", juce::dontSendNotification);
    pageLabel.setJustificationType (juce::Justification::centredRight);
    viewLabel.setJustificationType (juce::Justification::centredRight);

    swingKnob.setRange (0.5, 0.75, 0.01);
    swingKnob.setDoubleClickReturnValue (true, 0.5);
    swingKnob.setTooltip ("Swing: the even steps arrive a little late, like a shuffle. 50% = straight");
    swingKnob.onDragStart = [this] { if (auto* s = sequencer()) s->beginEdit(); swingDragging = true; };
    swingKnob.onDragEnd = [this] { swingDragging = false; };
    swingKnob.onValueChange = [this]
    {
        const auto swing = (float) swingKnob.getValue();
        swingLabel.setText ("Swing " + percent (swing), juce::dontSendNotification);

        if (auto* s = sequencer())
        {
            if (swingDragging)
            {
                auto state = s->getState();
                state.swing = swing;
                s->setState (std::move (state));
            }
            else
            {
                s->edit ([swing] (Steps::State& state) { state.swing = swing; });
            }
        }
    };
    addAndMakeVisible (swingKnob);

    // La fascia di Evolution
    const auto setUpViolet = [this, &setUpButton] (juce::TextButton& button, const juce::String& tip)
    {
        setUpButton (button, tip);
        button.setColour (juce::TextButton::buttonOnColourId, SolColours::violetDark);
    };

    setUpViolet (evolveButton, "Evolution: every few bars the pattern changes a little, and stays recognisable");
    evolveButton.onClick = [this] { edit ([] (Steps::State& s) { s.evolution.on = ! s.evolution.on; }); };
    setUpViolet (everyButton, "Every how many bars a new generation comes");
    everyButton.onClick = [this] { showEveryMenu(); };
    setUpViolet (homeButton, "After how many generations it goes back to the original and starts again");
    homeButton.onClick = [this] { showHomeMenu(); };

    const std::array<const char*, 4> kindNames { "Notes", "Velocity", "Rhythm", "Repeat" };
    const std::array<const char*, 4> kindTips { "A note moves up or down a step of the scale",
                                                "Hits get harder or softer",
                                                "A hit moves, a soft one is added, or one disappears",
                                                "A roll appears (or goes away)" };

    for (size_t i = 0; i < kindButtons.size(); ++i)
    {
        kindButtons[i].setButtonText (kindNames[i]);
        setUpViolet (kindButtons[i], kindTips[i]);
        kindButtons[i].onClick = [this, i]
        {
            edit ([i] (Steps::State& s)
            {
                auto& e = s.evolution;
                auto& flag = i == 0 ? e.notes : i == 1 ? e.velocity : i == 2 ? e.rhythm : e.repeats;
                flag = ! flag;
            });
        };
    }

    const auto setUpKnob = [this] (juce::Slider& knob, juce::Label& label, const juce::String& tip, std::function<void (Steps::State&, float)> apply)
    {
        knob.setRange (0.0, 1.0, 0.01);
        knob.setTooltip (tip);
        knob.setColour (juce::Slider::rotarySliderFillColourId, SolColours::violet);
        knob.onDragStart = [this] { if (auto* s = sequencer()) s->beginEdit(); knobDragging = true; };
        knob.onDragEnd = [this] { knobDragging = false; updateControls(); };
        knob.onValueChange = [this, &knob, apply]
        {
            const auto value = (float) knob.getValue();

            if (auto* s = sequencer())
            {
                if (knobDragging)
                {
                    auto state = s->getState();
                    apply (state, value);
                    s->setState (std::move (state));
                }
                else
                {
                    s->edit ([apply, value] (Steps::State& state) { apply (state, value); });
                }

                updateControls();
            }
        };
        addAndMakeVisible (knob);

        label.setColour (juce::Label::textColourId, SolColours::textDim);
        label.setFont (juce::FontOptions (12.0f));
        addAndMakeVisible (label);
    };

    setUpKnob (amountKnob, amountLabel, "Amount: how much changes at every generation", [] (Steps::State& s, float v) { s.evolution.amount = v; });
    setUpKnob (identityKnob, identityLabel, "Identity: how close it stays to the original. High = it varies but you always recognise it",
               [] (Steps::State& s, float v) { s.evolution.identity = v; });
    amountKnob.setDoubleClickReturnValue (true, 0.25);
    identityKnob.setDoubleClickReturnValue (true, 0.7);

    generationLabel.setColour (juce::Label::textColourId, SolColours::magenta);
    generationLabel.setFont (juce::FontOptions (12.5f, juce::Font::bold));
    generationLabel.setTooltip ("The generation that plays now: 1 is the original");
    addAndMakeVisible (generationLabel);

    setUpViolet (generateButton, "Generate: a new pattern made with sense, for a style (the pinned squares stay)");
    generateButton.setButtonText ("Generate" + juce::String::fromUTF8 (" \xe2\x96\xbe"));
    generateButton.onClick = [this] { showGenerateMenu(); };
    setUpViolet (regenerateButton, {});
    regenerateButton.onClick = [this]
    {
        if (! juce::ModifierKeys::getCurrentModifiers().isPopupMenu())
            regenerate();
    };
    regenerateButton.addMouseListener (this, false);
    setUpViolet (variationButton, "Variation: a changed copy of this pattern on another letter (light, strong, or a fill at the end)");
    variationButton.setButtonText ("Variation" + juce::String::fromUTF8 (" \xe2\x96\xbe"));
    variationButton.onClick = [this] { showVariationMenu(); };

    evolutionTitle.setText ("EVOLUTION", juce::dontSendNotification);
    evolutionTitle.setColour (juce::Label::textColourId, SolColours::violet);
    evolutionTitle.setFont (juce::FontOptions (12.5f, juce::Font::bold));
    addAndMakeVisible (evolutionTitle);

    setUpButton (clearButton, "Clear the squares of this pattern, or of all the patterns");
    clearButton.setButtonText ("Clear" + juce::String::fromUTF8 (" \xe2\x96\xbe"));
    clearButton.onClick = [this] { showClearMenu(); };
    setUpButton (resetButton, "Reset: everything back to zero, like a new sequencer (Undo brings it back)");
    resetButton.onClick = [this]
    {
        edit ([] (Steps::State& st)
        {
            Steps::State fresh;
            fresh.seed = (juce::uint32) juce::Random::getSystemRandom().nextInt();
            st = fresh;
        });
        page = 0;
        follow = true;
        setMode (Mode::note);
        centreRows();
    };

    setUpButton (printButton, "Print: write what the sequencer plays as a MIDI clip on the track. Only when you ask for it");
    printButton.setButtonText (juce::String::fromUTF8 ("Print\xe2\x80\xa6"));
    printButton.setColour (juce::TextButton::buttonColourId, SolColours::violetDark.darker (0.3f));
    printButton.onClick = [this] { showPrintWindow(); };
    setUpButton (alsoPlaysButton, "Also plays: the same notes play on other MIDI tracks too, each with its own instrument");
    alsoPlaysButton.onClick = [this] { showAlsoPlaysMenu(); };

    setUpButton (modeMenuButton, "What the squares show");
    modeMenuButton.setColour (juce::TextButton::buttonColourId, SolColours::violetDark);
    modeMenuButton.onClick = [this] { showModeMenu(); };

    audioLabel.setText ("It's an audio track: Sol Sequencer plays notes. Choose a MIDI track.", juce::dontSendNotification);
    audioLabel.setJustificationType (juce::Justification::centred);
    audioLabel.setColour (juce::Label::textColourId, SolColours::textDim);
    addChildComponent (audioLabel);

    viewport.setViewedComponent (grid.get(), false);
    viewport.setScrollBarsShown (true, false);
    viewport.setScrollBarThickness (8);
    viewport.setWantsKeyboardFocus (false);
    addAndMakeVisible (viewport);
    addAndMakeVisible (*ruler);
}

SequencerView::~SequencerView()
{
    for (auto& button : patternButtons)
        button.removeMouseListener (this);
}

AudioEngine::Track* SequencerView::track()
{
    auto* selected = engine.findTrack (engine.getSelectedTrackId());
    return selected != nullptr && ! selected->isAudio ? selected : nullptr;
}

StepSequencer* SequencerView::sequencer()
{
    auto* selected = track();
    return selected != nullptr ? &selected->steps : nullptr;
}

bool SequencerView::drumView()
{
    auto* selected = track();
    return selected != nullptr && selected->getInstrumentKind() == AudioEngine::InstrumentKind::drum;
}

void SequencerView::setMode (Mode newMode)
{
    mode = newMode;
    updateControls();
    grid->repaint();
}

void SequencerView::showPage (int newPage)
{
    page = juce::jlimit (0, (int) pageButtons.size() - 1, newPage);
    updateControls();
    grid->repaint();
    ruler->repaint();
}

void SequencerView::visibilityChanged()
{
    if (isVisible())
    {
        shownTrackId = -2; // da rifare: il pannello era nascosto
        timerCallback();
        startTimerHz (30);
    }
    else
    {
        stopTimer();
    }
}

void SequencerView::timerCallback()
{
    const auto* selected = track();
    const auto trackId = engine.getSelectedTrackId();
    const auto kind = selected != nullptr ? selected->getInstrumentKind() : AudioEngine::InstrumentKind::synth;

    if (trackId != shownTrackId || kind != shownKind)
    {
        shownTrackId = trackId;
        shownKind = kind;
        page = 0;
        refresh();
        centreRows();
    }

    // Il pattern e lo step che suonano (lo stesso calcolo del thread audio, senza lo swing). Con Follow la griglia va
    // al pattern della catena e alla pagina che suonano
    Steps::Position position;

    if (auto* s = sequencer(); s != nullptr && s->getState().on && engine.transport.isPlaying())
    {
        position = Steps::positionAt (s->getState(), engine.transport.getPositionInBeats());

        if (follow && position.pattern >= 0 && position.pattern != s->getState().pattern)
        {
            auto state = s->getState();
            state.pattern = position.pattern;
            s->setState (std::move (state));
            refresh();
        }
    }

    const auto playing = position.pattern >= 0 && sequencer() != nullptr && position.pattern == sequencer()->getState().pattern ? position.step : -1;

    // La generazione di Evolution che suona: la griglia la mostra
    const auto generation = position.pattern >= 0 ? Steps::generationAt (sequencer()->getState(), engine.transport.getPositionInBeats()) : 0;

    if (generation != shownGeneration)
    {
        shownGeneration = generation;
        grid->repaint();
        updateControls();
    }

    if (playing != grid->playingStep || position.pattern != playingPattern)
    {
        grid->playingStep = playing;
        ruler->playingStep = playing;
        playingPattern = position.pattern;

        if (follow && playing >= 0 && playing / Steps::pageSteps != page)
            showPage (playing / Steps::pageSteps);

        grid->repaint();
        ruler->repaint();
        updateControls();
    }

    // I nomi dei pad cambiano quando si carica un campione su Sol Drum
    if (++ticks % 15 == 0 && drumView())
    {
        auto* drumTrack = track();

        for (size_t i = 0; i < grid->rows.size() && i < (size_t) DrumKit::numPads; ++i)
            if (grid->rows[i].name != drumTrack->drum.getPadName ((int) i))
            {
                refresh();
                break;
            }
    }
}

void SequencerView::refresh()
{
    auto* selected = track();
    std::vector<Grid::Row> rows;

    if (selected != nullptr)
    {
        const auto& state = selected->steps.getState();
        std::vector<int> used;

        for (const auto& hit : state.current().hits)
            if (std::find (used.begin(), used.end(), hit.pitch) == used.end())
                used.push_back (hit.pitch);

        const auto listed = [&] (int pitch)
        {
            return std::any_of (rows.begin(), rows.end(), [pitch] (const Grid::Row& row) { return row.pitch == pitch; });
        };

        if (drumView())
        {
            // I 16 pad, il primo in alto; sotto le note accese che non sono pad
            for (int pad = 0; pad < DrumKit::numPads; ++pad)
            {
                const auto name = selected->drum.getPadName (pad);
                rows.push_back ({ DrumKit::firstNote + pad, name, padColour (name) });
            }

            std::sort (used.begin(), used.end());

            for (auto pitch : used)
                if (! listed (pitch))
                    rows.push_back ({ pitch, Steps::noteName (pitch), SolColours::textDim, false, true });
        }
        else
        {
            for (auto pitch : Steps::scaleRows (state.root, state.scale))
            {
                const auto isRoot = (pitch - state.root) % 12 == 0;
                rows.push_back ({ pitch, Steps::noteName (pitch), isRoot ? SolColours::accentLight : SolColours::accent, isRoot });
            }

            // Le note fuori scala (o fuori dalle righe) che hanno quadratini accesi: al loro posto, in grigio
            for (auto pitch : used)
            {
                if (listed (pitch))
                    continue;

                const auto at = std::find_if (rows.begin(), rows.end(), [pitch] (const Grid::Row& row) { return row.pitch < pitch; });
                rows.insert (at, { pitch, Steps::noteName (pitch), SolColours::textDim, false, true });
            }
        }
    }

    grid->rows = std::move (rows);
    grid->setSize (std::max (100, viewport.getWidth() - viewport.getScrollBarThickness()), grid->heightFor());

    const auto pages = selected != nullptr ? (selected->steps.getState().current().steps + Steps::pageSteps - 1) / Steps::pageSteps : 1;
    page = juce::jlimit (0, pages - 1, page);

    updateControls();
    grid->repaint();
    ruler->repaint();
}

void SequencerView::centreRows()
{
    if (drumView())
    {
        viewport.setViewPosition (0, 0);
        return;
    }

    // A metà le note accese (la loro media); se non ce ne sono, la tonica della terza ottava (il La 3)
    auto* s = sequencer();

    if (s == nullptr)
        return;

    const auto& hits = s->getState().current().hits;
    auto target = 48 + s->getState().root;

    if (! hits.empty())
    {
        auto sum = 0;

        for (const auto& hit : hits)
            sum += hit.pitch;

        target = juce::roundToInt ((float) sum / (float) hits.size());
    }
    auto index = 0;

    for (size_t i = 0; i < grid->rows.size(); ++i)
        if (grid->rows[i].pitch >= target)
            index = (int) i;

    const auto y = index * (Grid::rowHeight + Grid::rowGap) - viewport.getHeight() / 2;
    viewport.setViewPosition (0, std::max (0, y));
}

void SequencerView::updateControls()
{
    updateRegenerateButton();

    auto* s = sequencer();
    const auto midiTrack = s != nullptr;

    audioLabel.setVisible (! midiTrack);

    for (juce::Component* child : { (juce::Component*) &powerButton, (juce::Component*) &undoButton, (juce::Component*) &redoButton,
                                    (juce::Component*) &followButton, (juce::Component*) &stepsButton, (juce::Component*) &rateButton,
                                    (juce::Component*) &pageLabel, (juce::Component*) &viewLabel, (juce::Component*) &swingLabel,
                                    (juce::Component*) &swingKnob, (juce::Component*) &viewport, (juce::Component*) ruler.get() })
        child->setVisible (midiTrack);

    for (auto& button : patternButtons)
        button.setVisible (midiTrack);

    modeMenuButton.setButtonText (modeButtons[(size_t) mode].getButtonText() + juce::String::fromUTF8 (" \xe2\x96\xbe"));

    scaleButton.setVisible (midiTrack && ! drumView());
    voiceButton.setVisible (midiTrack && ! drumView());
    chainButton.setVisible (midiTrack);

    for (juce::Component* child : { (juce::Component*) &evolveButton, (juce::Component*) &everyButton, (juce::Component*) &homeButton,
                                    (juce::Component*) &generateButton, (juce::Component*) &regenerateButton, (juce::Component*) &variationButton, (juce::Component*) &amountKnob,
                                    (juce::Component*) &identityKnob, (juce::Component*) &amountLabel, (juce::Component*) &identityLabel,
                                    (juce::Component*) &generationLabel, (juce::Component*) &evolutionTitle, (juce::Component*) &clearButton,
                                    (juce::Component*) &resetButton, (juce::Component*) &printButton, (juce::Component*) &alsoPlaysButton })
        child->setVisible (midiTrack);

    for (size_t i = 0; i < kindButtons.size(); ++i)
        kindButtons[i].setVisible (midiTrack && (i != 0 || ! drumView())); // nella batteria le note sono i pad

    if (! midiTrack)
    {
        for (auto& button : pageButtons)
            button.setVisible (false);

        repaint();
        return;
    }

    const auto& state = s->getState();
    const auto& pattern = state.current();

    powerButton.setButtonText (state.on ? "On" : "Off");
    powerButton.setToggleState (state.on, juce::dontSendNotification);

    for (int i = 0; i < Steps::numPatterns; ++i)
    {
        auto& button = patternButtons[(size_t) i];
        const auto used = ! state.patterns[(size_t) i].hits.empty();
        button.setToggleState (i == state.pattern, juce::dontSendNotification);
        button.setColour (juce::TextButton::textColourOffId, i == playingPattern ? SolColours::violet : used ? SolColours::accentLight : SolColours::textDim);
        button.setColour (juce::TextButton::textColourOnId, i == playingPattern && ! state.chain.empty() ? SolColours::violet : juce::Colours::white);
    }

    for (size_t i = 0; i < modeButtons.size(); ++i)
        modeButtons[i].setToggleState ((int) i == (int) mode, juce::dontSendNotification);

    const auto pages = (pattern.steps + Steps::pageSteps - 1) / Steps::pageSteps;
    const auto playingPage = grid->playingStep >= 0 ? grid->playingStep / Steps::pageSteps : -1;

    for (int i = 0; i < (int) pageButtons.size(); ++i)
    {
        auto& button = pageButtons[(size_t) i];
        button.setVisible (i < pages);
        button.setToggleState (i == page, juce::dontSendNotification);
        button.setColour (juce::TextButton::textColourOffId, i == playingPage ? SolColours::violet : SolColours::text);
    }

    followButton.setToggleState (follow, juce::dontSendNotification);
    stepsButton.setButtonText ("Steps " + juce::String (pattern.steps) + juce::String::fromUTF8 (" \xe2\x96\xbe"));
    rateButton.setButtonText ("Rate " + Steps::nameOf (state.rate) + juce::String::fromUTF8 (" \xe2\x96\xbe"));
    scaleButton.setButtonText (Steps::rootName (state.root) + " " + Steps::scaleName (state.scale).toLowerCase()
                               + juce::String::fromUTF8 (" \xe2\x96\xbe"));
    voiceButton.setButtonText ((state.voice == Steps::Voice::chord ? "Chord: " + Steps::chordName (state.chord).upToFirstOccurrenceOf (" ", false, false).toLowerCase()
                                                                   : Steps::voiceName (state.voice))
                               + juce::String::fromUTF8 (" \xe2\x96\xbe"));

    juce::String chain;

    for (size_t i = 0; i < state.chain.size() && i < 6; ++i)
        chain << " " << juce::String::charToString ((juce::juce_wchar) ('A' + state.chain[i]));

    if (state.chain.size() > 6)
        chain << juce::String::fromUTF8 (" \xe2\x80\xa6");

    chainButton.setButtonText ((state.chain.empty() ? juce::String ("Chain off") : "Chain" + chain) + juce::String::fromUTF8 (" \xe2\x96\xbe"));
    chainButton.setToggleState (! state.chain.empty(), juce::dontSendNotification);
    const auto& e = state.evolution;
    evolveButton.setButtonText (e.on ? "On" : "Off");
    evolveButton.setToggleState (e.on, juce::dontSendNotification);
    everyButton.setButtonText ("Every " + juce::String (e.everyBars) + (e.everyBars == 1 ? " bar" : " bars") + juce::String::fromUTF8 (" \xe2\x96\xbe"));
    homeButton.setButtonText ("Home after " + juce::String (e.generations) + juce::String::fromUTF8 (" \xe2\x96\xbe"));

    const std::array<bool, 4> kinds { e.notes, e.velocity, e.rhythm, e.repeats };

    for (size_t i = 0; i < kindButtons.size(); ++i)
        kindButtons[i].setToggleState (kinds[i], juce::dontSendNotification);

    if (! knobDragging)
    {
        amountKnob.setValue (e.amount, juce::dontSendNotification);
        identityKnob.setValue (e.identity, juce::dontSendNotification);
    }

    amountLabel.setText ("Amount " + percent (e.amount), juce::dontSendNotification);
    identityLabel.setText ("Identity " + percent (e.identity), juce::dontSendNotification);
    generationLabel.setText (e.on ? "Gen " + juce::String (shownGeneration + 1) + "/" + juce::String (e.generations) : juce::String(),
                             juce::dontSendNotification);

    // Also plays: i nomi delle tracce (quelle che ci sono ancora)
    juce::StringArray targets;

    for (auto id : state.alsoPlays)
        if (const auto* target = std::as_const (engine).findTrack (id); target != nullptr && ! target->isAudio)
            targets.add (target->midi.name);

    alsoPlaysButton.setButtonText ("Also plays: " + (targets.isEmpty() ? juce::String ("none") : targets.size() == 1 ? targets[0] : juce::String (targets.size()) + " tracks")
                                   + juce::String::fromUTF8 (" \xe2\x96\xbe"));
    alsoPlaysButton.setToggleState (! targets.isEmpty(), juce::dontSendNotification);

    undoButton.setEnabled (s->canUndo());
    redoButton.setEnabled (s->canRedo());

    if (! swingDragging)
        swingKnob.setValue (state.swing, juce::dontSendNotification);

    swingLabel.setText ("Swing " + percent (state.swing), juce::dontSendNotification);

    if (auto* selected = track())
    {
        const auto kind = selected->getInstrumentKind();
        viewLabel.setText (juce::String (drumView() ? "Drum view" : "Notes view") + ", plays "
                               + (kind == AudioEngine::InstrumentKind::drum ? "Sol Drum" : kind == AudioEngine::InstrumentKind::sampler ? "Sol Sampler"
                                  : kind == AudioEngine::InstrumentKind::pad ? "Sol Pad"
                                  : kind == AudioEngine::InstrumentKind::plugin ? selected->pluginInstrument.getName() : juce::String ("Sol Synth")),
                           juce::dontSendNotification);
    }

    resized();
    repaint();
}

void SequencerView::edit (const std::function<void (Steps::State&)>& change)
{
    if (auto* s = sequencer())
    {
        s->edit (change);
        refresh();
    }
}

void SequencerView::audition (int pitch)
{
    if (engine.transport.isPlaying())
        return;

    const auto trackId = engine.getSelectedTrackId();
    engine.previewNote (trackId, pitch, true);
    juce::Timer::callAfterDelay (250, [target = &engine, trackId, pitch] { target->previewNote (trackId, pitch, false); });
}

//==============================================================================
// I menu

void SequencerView::showStepsMenu()
{
    auto* s = sequencer();

    if (s == nullptr)
        return;

    const auto current = s->getState().current().steps;
    const auto choose = [this] (int steps)
    {
        return [this, steps] { edit ([steps] (Steps::State& state) { state.current().steps = steps; }); };
    };

    juce::PopupMenu menu;
    menu.addSectionHeader ("Steps in the pattern");

    for (auto steps : { 4, 8, 12, 16, 24, 32, 48, 64 })
        menu.addItem (juce::String (steps), true, steps == current, choose (steps));

    juce::PopupMenu other;

    for (int from = 1; from <= Steps::maxSteps; from += 16)
    {
        juce::PopupMenu group;

        for (auto steps = from; steps < from + 16; ++steps)
            group.addItem (juce::String (steps), true, steps == current, choose (steps));

        other.addSubMenu (juce::String (from) + "-" + juce::String (from + 15), group);
    }

    menu.addSubMenu ("Other", other);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&stepsButton));
}

void SequencerView::showRateMenu()
{
    auto* s = sequencer();

    if (s == nullptr)
        return;

    juce::PopupMenu menu;
    menu.addSectionHeader ("How long a step is");

    for (int i = 0; i < Steps::numRates; ++i)
        menu.addItem (Steps::nameOf ((Steps::Rate) i), true, (int) s->getState().rate == i,
                      [this, i] { edit ([i] (Steps::State& state) { state.rate = (Steps::Rate) i; }); });

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&rateButton));
}

void SequencerView::showScaleMenu()
{
    auto* s = sequencer();

    if (s == nullptr)
        return;

    const auto& state = s->getState();
    juce::PopupMenu menu, roots;

    for (int root = 0; root < 12; ++root)
        roots.addItem (Steps::rootName (root), true, root == state.root,
                       [this, root] { edit ([root] (Steps::State& st) { Steps::changeScale (st, root, st.scale); }); });

    menu.addSubMenu ("Root: " + Steps::rootName (state.root), roots);
    menu.addSectionHeader ("Scale");

    for (int scale = 0; scale < Steps::numScales; ++scale)
        menu.addItem (Steps::scaleName (scale), true, scale == state.scale,
                      [this, scale] { edit ([scale] (Steps::State& st) { Steps::changeScale (st, st.root, scale); }); });

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&scaleButton));
}

void SequencerView::showVoiceMenu()
{
    auto* s = sequencer();

    if (s == nullptr)
        return;

    const auto& state = s->getState();
    juce::PopupMenu menu;
    menu.addSectionHeader ("How the lit squares play");
    menu.addItem ("Poly: every lit square plays", true, state.voice == Steps::Voice::poly,
                  [this] { edit ([] (Steps::State& st) { st.voice = Steps::Voice::poly; }); });
    menu.addItem ("Mono: one note per step (the highest)", true, state.voice == Steps::Voice::mono,
                  [this] { edit ([] (Steps::State& st) { st.voice = Steps::Voice::mono; }); });
    menu.addSeparator();
    menu.addSectionHeader ("Chord: every square plays a chord of the scale");

    for (int i = 0; i < Steps::numChords; ++i)
        menu.addItem (Steps::chordName ((Steps::Chord) i), true, state.voice == Steps::Voice::chord && (int) state.chord == i, [this, i]
        {
            edit ([i] (Steps::State& st)
            {
                st.voice = Steps::Voice::chord;
                st.chord = (Steps::Chord) i;
            });
        });

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&voiceButton));
}

void SequencerView::showChainMenu()
{
    auto* s = sequencer();

    if (s == nullptr)
        return;

    const auto& state = s->getState();
    const auto letter = [] (int index) { return juce::String::charToString ((juce::juce_wchar) ('A' + index)); };
    const auto setChain = [this] (std::vector<int> chain)
    {
        return [this, chain] { edit ([chain] (Steps::State& st) { st.chain = chain; }); };
    };

    juce::PopupMenu menu, add;
    menu.addSectionHeader ("Patterns played one after the other");
    menu.addItem ("Off: play the chosen pattern", true, state.chain.empty(), setChain ({}));

    for (int i = 0; i < Steps::numPatterns; ++i)
        add.addItem (letter (i) + (state.patterns[(size_t) i].hits.empty() ? " (empty)" : ""), (int) state.chain.size() < Steps::maxChain, false,
                     [this, i] { edit ([i] (Steps::State& st) { st.chain.push_back (i); }); });

    menu.addSubMenu ("Add at the end", add);
    menu.addItem ("Remove the last one", ! state.chain.empty(), false, [this] { edit ([] (Steps::State& st) { st.chain.pop_back(); }); });
    menu.addSeparator();
    menu.addSectionHeader ("Ready-made");

    for (const auto& chain : std::vector<std::vector<int>> { { 0, 1 }, { 0, 0, 0, 1 }, { 0, 0, 1, 0 }, { 0, 1, 0, 2 }, { 0, 1, 2, 3 } })
    {
        juce::String name;

        for (auto index : chain)
            name << (name.isEmpty() ? "" : " ") << letter (index);

        menu.addItem (name, true, state.chain == chain, setChain (chain));
    }

    std::vector<int> used;

    for (int i = 0; i < Steps::numPatterns; ++i)
        if (! state.patterns[(size_t) i].hits.empty())
            used.push_back (i);

    menu.addItem ("All the patterns with notes, in order", used.size() > 1, false, setChain (used));
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&chainButton));
}

const Steps::Pattern& SequencerView::shownPattern()
{
    auto* s = sequencer();
    jassert (s != nullptr);
    const auto& state = s->getState();
    const auto& generations = s->getEvolved().generations;

    if (shownGeneration > 0 && shownGeneration < (int) generations.size())
        return generations[(size_t) shownGeneration][(size_t) juce::jlimit (0, Steps::numPatterns - 1, state.pattern)];

    return state.current();
}

void SequencerView::showEveryMenu()
{
    auto* s = sequencer();

    if (s == nullptr)
        return;

    juce::PopupMenu menu;
    menu.addSectionHeader ("A new generation every");

    for (auto bars : { 1, 2, 4, 8, 16 })
        menu.addItem (juce::String (bars) + (bars == 1 ? " bar" : " bars"), true, s->getState().evolution.everyBars == bars,
                      [this, bars] { edit ([bars] (Steps::State& st) { st.evolution.everyBars = bars; }); });

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&everyButton));
}

void SequencerView::showHomeMenu()
{
    auto* s = sequencer();

    if (s == nullptr)
        return;

    juce::PopupMenu menu;
    menu.addSectionHeader ("Back to the original after");

    for (auto generations : { 4, 8, 16, 32 })
        menu.addItem (juce::String (generations) + " generations", true, s->getState().evolution.generations == generations,
                      [this, generations] { edit ([generations] (Steps::State& st) { st.evolution.generations = generations; }); });

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&homeButton));
}

void SequencerView::showGenerateMenu()
{
    auto* s = sequencer();
    auto* selected = track();

    if (s == nullptr || selected == nullptr)
        return;

    juce::PopupMenu menu;

    if (drumView())
    {
        menu.addSectionHeader ("A new drum pattern");

        for (int family = 0; family < Steps::numFamilies; ++family)
        {
            juce::PopupMenu styles;

            for (const auto style : Steps::drumStylesIn (family))
            {
                juce::PopupMenu versions;

                for (int f = 0; f < Steps::numFlavours; ++f)
                    versions.addItem (Steps::drumFlavourName (f), true, lastDrumStyle == style && lastFlavour == f,
                                      [this, style, f] { generateDrums (style, f, Steps::presetSeed ((int) style, f)); });

                styles.addSubMenu (Steps::styleName (style), versions, true, nullptr, lastDrumStyle == style);
            }

            menu.addSubMenu (Steps::familyName (family), styles);
        }
    }
    else
    {
        menu.addSectionHeader ("A new line in " + Steps::rootName (s->getState().root) + " " + Steps::scaleName (s->getState().scale).toLowerCase());

        for (int family = 0; family < Steps::numFamilies; ++family)
        {
            juce::PopupMenu lines;

            for (const auto line : Steps::linesIn (family))
            {
                juce::PopupMenu versions;

                for (int f = 0; f < Steps::numFlavours; ++f)
                    versions.addItem (Steps::lineFlavourName (f), true, lastLine == line && lastFlavour == f,
                                      [this, line, f] { generateLine (line, f, Steps::presetSeed (100 + (int) line, f)); });

                lines.addSubMenu (Steps::lineName (line), versions, true, nullptr, lastLine == line);
            }

            menu.addSubMenu (Steps::familyName (family), lines);
        }
    }

    menu.addSeparator();
    menu.addItem ("Each version is always the same pattern; the arrow button makes new ones. Undo goes back", false, false, [] {});
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&generateButton));
}

void SequencerView::generateDrums (Steps::DrumStyle style, int flavour, juce::uint32 seed)
{
    auto* s = sequencer();
    auto* selected = track();

    if (s == nullptr || selected == nullptr)
        return;

    std::array<juce::String, 16> pads;

    for (int i = 0; i < DrumKit::numPads; ++i)
        pads[(size_t) i] = selected->drum.getPadName (i);

    lastDrumStyle = style;
    lastFlavour = flavour;
    applyGenerated (Steps::generateDrums (style, flavour, pads, DrumKit::firstNote, s->getState().current().steps, seed));
}

void SequencerView::generateLine (Steps::Line line, int flavour, juce::uint32 seed)
{
    auto* s = sequencer();

    if (s == nullptr)
        return;

    lastLine = line;
    lastFlavour = flavour;
    applyGenerated (Steps::generateLine (line, flavour, s->getState(), s->getState().current().steps, seed));
}

// Il pattern nuovo prende il posto di quello che si vede; i quadratini con il chiodo restano
void SequencerView::applyGenerated (const Steps::Pattern& made)
{
    edit ([made] (Steps::State& st)
    {
        auto result = made;

        for (const auto& hit : st.current().hits)
            if (hit.pinned)
                result.set (hit);

        // Gli accordi: in Mono suonerebbe solo la nota più alta
        std::set<int> steps;
        auto chords = false;

        for (const auto& hit : made.hits)
            chords = chords || ! steps.insert (hit.step).second;

        if (chords && st.voice == Steps::Voice::mono)
            st.voice = Steps::Voice::poly;

        st.current() = result;
        st.on = true;
    });

    updateRegenerateButton();
}

void SequencerView::regenerate()
{
    if (drumView() && lastDrumStyle.has_value())
        generateDrums (*lastDrumStyle, lastFlavour, (juce::uint32) juce::Random::getSystemRandom().nextInt());
    else if (! drumView() && lastLine.has_value())
        generateLine (*lastLine, lastFlavour, (juce::uint32) juce::Random::getSystemRandom().nextInt());
    else
        showGenerateMenu();
}

void SequencerView::updateRegenerateButton()
{
    const auto arrow = juce::String::fromUTF8 ("\xe2\x86\xbb ");
    auto name = drumView() ? (lastDrumStyle.has_value() ? Steps::styleName (*lastDrumStyle) : juce::String())
                           : (lastLine.has_value() ? Steps::lineName (*lastLine) : juce::String());

    if (name.isNotEmpty() && lastFlavour > 0)
        name << " " << (drumView() ? Steps::drumFlavourName (lastFlavour) : Steps::lineFlavourName (lastFlavour));

    regenerateButton.setButtonText (arrow + (name.isNotEmpty() ? name : juce::String ("Regenerate")));
    regenerateButton.setTooltip (name.isNotEmpty()
                                     ? "A new " + name + " pattern, different every click (the pinned squares stay, Undo goes back). "
                                       "Right-click: choose another style"
                                     : "Regenerate: choose a style in Generate first, then every click makes a new one");
}

void SequencerView::showVariationMenu()
{
    auto* s = sequencer();

    if (s == nullptr)
        return;

    const auto& state = s->getState();
    const auto current = state.pattern;
    const auto letter = [] (int index) { return juce::String::charToString ((juce::juce_wchar) ('A' + index)); };

    // Dove va: la prima lettera vuota dopo questa, se no quella dopo
    auto target = (current + 1) % Steps::numPatterns;

    for (int k = 1; k < Steps::numPatterns; ++k)
        if (const auto i = (current + k) % Steps::numPatterns; state.patterns[(size_t) i].hits.empty())
        {
            target = i;
            break;
        }

    const auto make = [this] (Steps::Variation how, int into)
    {
        return [this, how, into]
        {
            const auto drums = drumView();

            edit ([how, into, drums] (Steps::State& st)
            {
                st.patterns[(size_t) into] = Steps::vary (st.current(), how, st, drums, (juce::uint32) juce::Random::getSystemRandom().nextInt());
            });
        };
    };

    const std::array<std::pair<Steps::Variation, const char*>, 3> kinds {{ { Steps::Variation::light, "Light variation" },
                                                                          { Steps::Variation::strong, "Strong variation" },
                                                                          { Steps::Variation::fill, "Fill (the last 4 steps)" } }};
    const auto empty = state.current().hits.empty();

    juce::PopupMenu menu;
    menu.addSectionHeader ("A changed copy of " + letter (current));

    for (const auto& [how, name] : kinds)
        menu.addItem (juce::String (name) + ", into " + letter (target)
                          + (state.patterns[(size_t) target].hits.empty() ? "" : " (replaces it)"),
                      ! empty, false, make (how, target));

    menu.addSeparator();

    for (const auto& [how, name] : kinds)
    {
        juce::PopupMenu into;

        for (int i = 0; i < Steps::numPatterns; ++i)
            if (i != current)
                into.addItem (letter (i) + (state.patterns[(size_t) i].hits.empty() ? "" : " (replaces it)"), ! empty, false, make (how, i));

        menu.addSubMenu (juce::String (name) + " into", into);
    }

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&variationButton));
}

void SequencerView::showClearMenu()
{
    auto* s = sequencer();

    if (s == nullptr)
        return;

    const auto letter = juce::String::charToString ((juce::juce_wchar) ('A' + s->getState().pattern));
    juce::PopupMenu menu;
    menu.addItem ("Clear pattern " + letter + " (all its squares)", ! s->getState().current().hits.empty(), false,
                  [this] { edit ([] (Steps::State& st) { st.current().hits.clear(); }); });
    menu.addItem ("Clear all the patterns (A to H)", ! s->getState().isEmpty(), false, [this]
    {
        edit ([] (Steps::State& st)
        {
            for (auto& pattern : st.patterns)
                pattern.hits.clear();
        });
    });
    menu.addSeparator();
    menu.addItem ("Undo brings them back", false, false, [] {});
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&clearButton));
}

// La finestrella di Print: quale tratto (il loop, un giro completo, da una battuta per tante battute), se spegnere il
// sequencer dopo, se mettere la clip su una traccia nuova
class SequencerView::PrintChoices final : public juce::Component
{
public:
    PrintChoices (const juce::String& loopText, const juce::String& cycleText, int cycleBars)
    {
        for (auto* button : { &loop, &cycle, &range })
        {
            button->setRadioGroupId (1);
            button->setColour (juce::ToggleButton::tickColourId, SolColours::accent);
            addAndMakeVisible (*button);
        }

        loop.setButtonText (loopText);
        cycle.setButtonText (cycleText);
        range.setButtonText ("From bar");
        cycle.setToggleState (true, juce::dontSendNotification);

        for (auto* editor : { &fromBar, &bars })
        {
            editor->setInputRestrictions (4, "0123456789");
            editor->setJustification (juce::Justification::centred);
            editor->onTextChange = [this] { range.setToggleState (true, juce::dontSendNotification); };
            addAndMakeVisible (*editor);
        }

        fromBar.setText ("1", false);
        bars.setText (juce::String (cycleBars), false);
        forLabel.setText ("for", juce::dontSendNotification);
        barsLabel.setText ("bars", juce::dontSendNotification);
        addAndMakeVisible (forLabel);
        addAndMakeVisible (barsLabel);

        turnOff.setButtonText ("Turn the sequencer off afterwards (so it doesn't play twice)");
        turnOff.setToggleState (true, juce::dontSendNotification);
        newTrack.setButtonText ("Put the clip on a new track (a copy of this one)");

        for (auto* button : { &turnOff, &newTrack })
        {
            button->setColour (juce::ToggleButton::tickColourId, SolColours::accent);
            addAndMakeVisible (*button);
        }

        setSize (380, 150);
    }

    void resized() override
    {
        auto area = getLocalBounds();
        loop.setBounds (area.removeFromTop (24));
        cycle.setBounds (area.removeFromTop (24));
        auto row = area.removeFromTop (26);
        range.setBounds (row.removeFromLeft (92));
        fromBar.setBounds (row.removeFromLeft (46).reduced (0, 2));
        forLabel.setBounds (row.removeFromLeft (30));
        bars.setBounds (row.removeFromLeft (46).reduced (0, 2));
        barsLabel.setBounds (row.removeFromLeft (40));
        area.removeFromTop (8);
        turnOff.setBounds (area.removeFromTop (24));
        newTrack.setBounds (area.removeFromTop (24));
    }

    juce::ToggleButton loop, cycle, range, turnOff, newTrack;
    juce::TextEditor fromBar, bars;
    juce::Label forLabel, barsLabel;
};

void SequencerView::showPrintWindow()
{
    auto* s = sequencer();

    if (s == nullptr)
        return;

    const auto loopStart = engine.transport.getLoopStart();
    const auto loopLength = engine.transport.getLoopLengthBeats();
    const auto cycle = Steps::cycleBeats (s->getState());
    const auto barText = [] (double beats) { return juce::String (juce::roundToInt (beats / 4.0)); };

    auto choices = std::make_shared<PrintChoices> (
        "The loop (bars " + juce::String (juce::roundToInt (loopStart / 4.0) + 1) + "-" + barText (loopStart + loopLength) + ")",
        "A whole cycle (" + barText (cycle) + (juce::roundToInt (cycle / 4.0) == 1 ? " bar" : " bars")
            + (s->getState().evolution.on ? ", all the generations of Evolution)" : s->getState().chain.empty() ? ")" : ", the whole chain)"),
        juce::roundToInt (cycle / 4.0));

    printWindow = std::make_unique<juce::AlertWindow> ("Print to timeline",
                                                       "Writes what the sequencer plays as a MIDI clip on this track, with Chance and Evolution just as you hear them. "
                                                       "Nothing is written until you press Print.",
                                                       juce::MessageBoxIconType::NoIcon, this);
    printWindow->addCustomComponent (choices.get());
    printWindow->addButton ("Print", 1, juce::KeyPress (juce::KeyPress::returnKey));
    printWindow->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    FileDialogs::placeInside (*printWindow, this);

    printWindow->enterModalState (true, juce::ModalCallbackFunction::create (
        [safeThis = juce::Component::SafePointer<SequencerView> (this), choices, loopStart, loopLength, cycle] (int result)
    {
        if (safeThis == nullptr || safeThis->printWindow == nullptr)
            return;

        safeThis->printWindow->setVisible (false);
        auto* sequencer = safeThis->sequencer();

        if (result != 1 || sequencer == nullptr)
            return;

        // Il tratto scelto, in battiti
        auto start = 0.0, length = cycle;

        if (choices->loop.getToggleState())
        {
            start = loopStart;
            length = loopLength;
        }
        else if (choices->range.getToggleState())
        {
            start = 4.0 * (std::max (1, choices->fromBar.getText().getIntValue()) - 1);
            length = 4.0 * juce::jlimit (1, 1024, choices->bars.getText().getIntValue());
        }

        auto clip = Steps::printClip (sequencer->getState(), sequencer->getEvolved(), start, length);

        if (clip.notes.empty())
        {
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::NoIcon, "Nothing to print",
                                                    "In that stretch the sequencer plays no notes: nothing was written.");
            return;
        }

        if (safeThis->onPrint != nullptr)
            safeThis->onPrint (safeThis->engine.getSelectedTrackId(), std::move (clip), choices->newTrack.getToggleState());

        if (choices->turnOff.getToggleState())
            safeThis->edit ([] (Steps::State& st) { st.on = false; });
    }));
}

void SequencerView::showAlsoPlaysMenu()
{
    auto* s = sequencer();

    if (s == nullptr)
        return;

    const auto ownId = engine.getSelectedTrackId();
    const auto& targets = s->getState().alsoPlays;
    juce::PopupMenu menu;
    menu.addSectionHeader ("The notes also play on");
    auto any = false;

    for (int i = 0; i < engine.getNumTracks(); ++i)
    {
        const auto& other = std::as_const (engine).getTrack (i);
        const auto id = other.midi.getId();

        if (other.isAudio || id == ownId)
            continue;

        any = true;
        const auto ticked = std::find (targets.begin(), targets.end(), id) != targets.end();
        menu.addItem (other.midi.name, ticked || (int) targets.size() < Steps::maxTargets, ticked, [this, id]
        {
            edit ([id] (Steps::State& st)
            {
                auto& list = st.alsoPlays;

                if (const auto at = std::find (list.begin(), list.end(), id); at != list.end())
                    list.erase (at);
                else if ((int) list.size() < Steps::maxTargets)
                    list.push_back (id);
            });
        });
    }

    if (! any)
        menu.addItem ("There are no other MIDI tracks", false, false, [] {});

    menu.addSeparator();
    menu.addItem ("None (only this track)", ! targets.empty(), false, [this] { edit ([] (Steps::State& st) { st.alsoPlays.clear(); }); });
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&alsoPlaysButton));
}

void SequencerView::showModeMenu()
{
    juce::PopupMenu menu;
    menu.addSectionHeader ("What the squares show");

    for (size_t i = 0; i < modeButtons.size(); ++i)
        menu.addItem (modeButtons[i].getButtonText(), true, (int) i == (int) mode, [this, i] { setMode ((Mode) i); });

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&modeMenuButton));
}

void SequencerView::addRowItems (juce::PopupMenu& menu, int pitch, const juce::String& name)
{
    auto* s = sequencer();

    if (s == nullptr)
        return;

    const auto gate = drumView() ? drumGate : notesGate;
    const auto fill = [this, pitch, gate] (int every)
    {
        return [this, pitch, gate, every]
        {
            edit ([=] (Steps::State& state)
            {
                Steps::Hit like;
                like.gate = gate;
                Steps::fillRow (state.current(), pitch, every, like);

                if (! state.on)
                    state.on = true;
            });
        };
    };

    juce::PopupMenu fillMenu;
    fillMenu.addItem ("Every step", fill (1));
    fillMenu.addItem ("Every 2 steps", fill (2));
    fillMenu.addItem ("Every 4 steps", fill (4));
    fillMenu.addItem ("Every 8 steps", fill (8));
    menu.addSubMenu ("Fill row", fillMenu);
    menu.addItem ("Shift row left", [this, pitch] { edit ([pitch] (Steps::State& st) { Steps::shiftRow (st.current(), pitch, -1); }); });
    menu.addItem ("Shift row right", [this, pitch] { edit ([pitch] (Steps::State& st) { Steps::shiftRow (st.current(), pitch, 1); }); });
    menu.addItem ("Clear row", [this, pitch] { edit ([pitch] (Steps::State& st) { Steps::clearRow (st.current(), pitch); }); });

    const auto& hits = s->getState().current().hits;
    const auto anyInRow = std::any_of (hits.begin(), hits.end(), [pitch] (const Steps::Hit& h) { return h.pitch == pitch; });
    const auto allPinned = anyInRow && std::all_of (hits.begin(), hits.end(), [pitch] (const Steps::Hit& h) { return h.pitch != pitch || h.pinned; });

    menu.addItem (allPinned ? "Unpin the whole row" : "Pin the whole row (Evolution never changes it)", anyInRow, false, [this, pitch, allPinned]
    {
        edit ([pitch, allPinned] (Steps::State& st)
        {
            for (auto& hit : st.current().hits)
                if (hit.pitch == pitch)
                    hit.pinned = ! allPinned;
        });
    });
    menu.addSeparator();

    const auto& state = s->getState();
    menu.addItem ("Mute \"" + name + "\"", true, state.isMuted (pitch), [this, pitch]
    {
        edit ([pitch] (Steps::State& st)
        {
            if (st.isMuted (pitch)) st.muted.erase (std::find (st.muted.begin(), st.muted.end(), pitch));
            else                    st.muted.push_back (pitch);
        });
    });
    menu.addItem ("Solo \"" + name + "\"", true, state.isSoloed (pitch), [this, pitch]
    {
        edit ([pitch] (Steps::State& st)
        {
            if (st.isSoloed (pitch)) st.soloed.erase (std::find (st.soloed.begin(), st.soloed.end(), pitch));
            else                     st.soloed.push_back (pitch);
        });
    });
    menu.addItem ("Listen", [this, pitch] { audition (pitch); });
}

void SequencerView::addPatternItems (juce::PopupMenu& menu)
{
    auto* s = sequencer();

    if (s == nullptr)
        return;

    const auto current = s->getState().pattern;
    menu.addItem ("Shift pattern left", [this] { edit ([] (Steps::State& st) { Steps::shiftPattern (st.current(), -1); }); });
    menu.addItem ("Shift pattern right", [this] { edit ([] (Steps::State& st) { Steps::shiftPattern (st.current(), 1); }); });

    juce::PopupMenu copyTo;

    for (int i = 0; i < Steps::numPatterns; ++i)
        if (i != current)
            copyTo.addItem (juce::String::charToString ((juce::juce_wchar) ('A' + i))
                                + (s->getState().patterns[(size_t) i].hits.empty() ? "" : " (replaces it)"),
                            [this, i] { edit ([i] (Steps::State& st) { st.patterns[(size_t) i] = st.current(); }); });

    menu.addSubMenu ("Copy pattern to", copyTo);
    menu.addItem ("Clear pattern", ! s->getState().current().hits.empty(), false,
                  [this] { edit ([] (Steps::State& st) { st.current().hits.clear(); }); });
}

void SequencerView::showPatternMenu (int index)
{
    auto* s = sequencer();

    if (s == nullptr)
        return;

    // Il menu parla del pattern cliccato: prima lo si sceglie
    auto state = s->getState();
    state.pattern = index;
    s->setState (std::move (state));
    page = 0;
    refresh();

    juce::PopupMenu menu;
    menu.addSectionHeader ("Pattern " + juce::String::charToString ((juce::juce_wchar) ('A' + index)));
    addPatternItems (menu);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&patternButtons[(size_t) index]));
}

void SequencerView::mouseDown (const juce::MouseEvent& event)
{
    if (! event.mods.isPopupMenu())
        return;

    for (int i = 0; i < Steps::numPatterns; ++i)
        if (event.eventComponent == &patternButtons[(size_t) i])
            showPatternMenu (i);

    if (event.eventComponent == &regenerateButton)
        showGenerateMenu();
}

//==============================================================================

void SequencerView::paint (juce::Graphics& g)
{
    g.fillAll (SolColours::panel);

    if (sequencer() == nullptr)
        return;

    // La testa rosso scuro con la linea rossa, come Sol Drum: è uno strumento speciale
    g.setGradientFill (SolColours::verticalShade (headerRed, headerArea.toFloat(), 0.12f));
    g.fillRect (headerArea);
    g.setColour (SolColours::accent);
    g.fillRect (headerArea.getX(), headerArea.getBottom() - 2, headerArea.getWidth(), 2);

    if (showTitle)
    {
        g.setColour (juce::Colours::white);
        g.setFont (juce::FontOptions (15.0f, juce::Font::bold));
        g.drawText ("SOL SEQUENCER", headerArea.withTrimmedLeft (12).withWidth (140).withTrimmedBottom (2), juce::Justification::centredLeft);
    }

    g.setColour (bottomRed);
    g.fillRect (bottomArea);
    g.setColour (headerRed);
    g.fillRect (bottomArea.getX(), bottomArea.getY(), bottomArea.getWidth(), 1);

    // La fascia viola di Evolution
    g.setColour (juce::Colour (0xff1a1230));
    g.fillRect (evolutionArea);
    g.setColour (SolColours::violetDark);
    g.fillRect (evolutionArea.getX(), evolutionArea.getY(), evolutionArea.getWidth(), 1);
}

void SequencerView::resized()
{
    auto area = getLocalBounds();
    audioLabel.setBounds (area.withSizeKeepingCentre (std::min (area.getWidth(), 620), 40));
    headerArea = area.removeFromTop (headerHeight);

    // La testa: titolo, acceso/spento, i pattern, la catena; a destra i modi, Annulla e Ripeti. Se non c'è posto
    // il titolo sparisce, e poi i modi diventano un menu
    auto header = headerArea.reduced (8, 5).withTrimmedBottom (2);
    const auto fixed = 44 + 10 + Steps::numPatterns * 26 + 6 + 118 + 12 + 48 + 2 + 48 + 12;
    showTitle = header.getWidth() >= 140 + fixed + (int) modeButtons.size() * 52;

    // Senza titolo, tutto un po' più stretto
    const auto letterWidth = showTitle ? 24 : 22, chainWidth = showTitle ? 118 : 96, undoWidth = showTitle ? 48 : 44;
    const auto compact = 44 + 8 + Steps::numPatterns * (letterWidth + 2) + 6 + chainWidth + 10 + 2 * undoWidth + 2 + 10;
    const auto modesAsMenu = header.getWidth() < compact + (int) modeButtons.size() * 46;

    if (showTitle)
        header.removeFromLeft (140);

    powerButton.setBounds (header.removeFromLeft (44));
    header.removeFromLeft (showTitle ? 10 : 8);

    for (auto& button : patternButtons)
    {
        button.setBounds (header.removeFromLeft (letterWidth));
        header.removeFromLeft (2);
    }

    header.removeFromLeft (6);
    chainButton.setBounds (header.removeFromLeft (chainWidth));

    redoButton.setBounds (header.removeFromRight (undoWidth));
    header.removeFromRight (2);
    undoButton.setBounds (header.removeFromRight (undoWidth));
    header.removeFromRight (showTitle ? 12 : 10);

    const auto midiTrack = sequencer() != nullptr;
    modeMenuButton.setVisible (midiTrack && modesAsMenu);

    for (auto& button : modeButtons)
        button.setVisible (midiTrack && ! modesAsMenu);

    if (modesAsMenu)
    {
        modeMenuButton.setBounds (header.removeFromRight (std::min (96, header.getWidth())));
    }
    else
    {
        const auto modeWidth = juce::jlimit (46, 80, (header.getWidth() - 12) / (int) modeButtons.size());

        for (int i = (int) modeButtons.size() - 1; i >= 0; --i)
        {
            modeButtons[(size_t) i].setBounds (header.removeFromRight (modeWidth));
            header.removeFromRight (2);
        }
    }

    // In basso due fasce che vanno a capo se non c'è posto: quella viola di Evolution (con Generate e Variation) e quella
    // in fondo (pagine, Steps, Rate, scala, Voice, Clear, Reset, Swing). Ogni pezzo ha la sua larghezza; i pezzi
    // "se c'è posto" (la scritta della vista) saltano invece di andare a capo
    struct Piece
    {
        std::vector<std::pair<juce::Component*, int>> parts;
        bool optional = false;

        int width() const // solo i pezzi che si vedono
        {
            auto total = 0;

            for (const auto& part : parts)
                if (part.first->isVisible())
                    total += part.second;

            return total;
        }
    };

    const auto flow = [] (const std::vector<Piece>& pieces, int width, juce::Rectangle<int>* rows) // rows nullptr: conta e basta
    {
        auto count = 1, x = 0;

        for (const auto& piece : pieces)
        {
            if (piece.width() == 0)
                continue;

            if (x > 0 && x + piece.width() > width)
            {
                if (piece.optional)
                {
                    for (const auto& part : piece.parts)
                        part.first->setBounds ({});

                    continue;
                }

                ++count;
                x = 0;
            }

            if (rows != nullptr)
            {
                auto px = x;

                for (const auto& [component, w] : piece.parts)
                {
                    if (! component->isVisible())
                        continue;

                    const auto row = rows[count - 1];
                    component->setBounds (juce::Rectangle<int> (row.getX() + px, row.getY(), w - 4, row.getHeight()));
                    px += w;
                }
            }

            x += piece.width();
        }

        return count;
    };

    std::vector<Piece> evolutionPieces {
        { { { &evolutionTitle, 88 }, { &evolveButton, 46 } } },
        { { { &everyButton, 94 } } },
        { { { &kindButtons[0], 62 }, { &kindButtons[1], 62 }, { &kindButtons[2], 62 }, { &kindButtons[3], 62 } } },
        { { { &amountKnob, 28 }, { &amountLabel, 80 } } },
        { { { &identityKnob, 28 }, { &identityLabel, 84 } } },
        { { { &homeButton, 100 } } },
        { { { &generationLabel, 58 } } },
        { { { &generateButton, 88 }, { &regenerateButton, 120 }, { &variationButton, 88 } } }
    };

    std::vector<Piece> bottomPieces {
        { { { &pageLabel, 40 } } },
        { { { &followButton, 60 } } },
        { { { &stepsButton, 88 }, { &rateButton, 122 } } },
        { { { &scaleButton, 154 }, { &voiceButton, 122 } } },
        { { { &clearButton, 76 }, { &resetButton, 60 } } },
        { { { &printButton, 70 }, { &alsoPlaysButton, 158 } } },
        { { { &swingKnob, 30 }, { &swingLabel, 82 } } },
        { { { &viewLabel, 180 } }, true }
    };

    // Le pagine stanno insieme alla scritta Page
    for (auto& button : pageButtons)
        if (button.isVisible())
            bottomPieces[0].parts.push_back ({ &button, 26 });

    const auto width = area.getWidth() - 16;
    const auto evolutionRows = flow (evolutionPieces, width, nullptr);
    const auto bottomRows = flow (bottomPieces, width, nullptr);
    static constexpr auto rowHeight = 30;

    bottomArea = area.removeFromBottom (bottomRows * rowHeight + 4);
    evolutionArea = area.removeFromBottom (evolutionRows * rowHeight + 4);

    const auto rowsOf = [] (juce::Rectangle<int> band, int count)
    {
        std::vector<juce::Rectangle<int>> rows;
        auto inner = band.reduced (8, 2);

        for (int i = 0; i < count; ++i)
            rows.push_back (inner.removeFromTop (rowHeight).reduced (0, 3));

        return rows;
    };

    auto evolutionRects = rowsOf (evolutionArea, evolutionRows);
    auto bottomRects = rowsOf (bottomArea, bottomRows);
    flow (evolutionPieces, width, evolutionRects.data());
    flow (bottomPieces, width, bottomRects.data());

    // In mezzo il righello e la griglia, che scorre in su e in giù
    area.removeFromTop (2);
    const auto rulerArea = area.removeFromTop (rulerHeight);
    viewport.setBounds (area.reduced (6, 0).withTrimmedBottom (2));
    const auto gridWidth = std::max (100, viewport.getWidth() - viewport.getScrollBarThickness());
    ruler->setBounds (viewport.getX(), rulerArea.getY(), gridWidth, rulerHeight);

    if (grid->getWidth() != gridWidth)
        grid->setSize (gridWidth, grid->heightFor());
}
