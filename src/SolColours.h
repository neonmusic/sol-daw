#pragma once

#include <juce_graphics/juce_graphics.h>

// I colori di Sol DAW, tutti qui: nero e antracite con il rosso come accento.
// Per cambiare l'aspetto basta cambiare questi valori.
namespace SolColours
{
    // Fondi, dal più scuro al più chiaro
    inline const juce::Colour window      { 0xff08090b }; // fondo della finestra, quasi nero
    inline const juce::Colour panel       { 0xff0f1114 }; // pannelli, vista tracce, piano roll
    inline const juce::Colour raised      { 0xff16181c }; // pulsanti, intestazioni delle tracce
    inline const juce::Colour raisedLight { 0xff1f2228 }; // pulsanti sotto il mouse, traccia scelta
    inline const juce::Colour outline     { 0xff262a31 }; // linee sottili tra le parti
    inline const juce::Colour gridLine    { 0xff1a1d22 }; // linee della griglia, appena visibili

    // Scritte
    inline const juce::Colour text    { 0xffd9dbe0 };
    inline const juce::Colour textDim { 0xff7c818b };

    // Accento rosso: Play, Rec, traccia armata, vista attiva, posizione, loop, note
    inline const juce::Colour accent      { 0xffd8343c };
    inline const juce::Colour accentLight { 0xffff5a60 };
    inline const juce::Colour accentDark  { 0xff7e1c22 };

    // Un tocco leggero di synthwave: violetto per la linea di ascolto, la traccia e il clip scelti, i meter
    inline const juce::Colour violet      { 0xffb07cff };
    inline const juce::Colour violetDark  { 0xff6b4bd6 };
    inline const juce::Colour magenta     { 0xffe07cff };

    inline const juce::Colour playhead    { violet };
    inline const juce::Colour pasteMarker { 0xffe8e8ea }; // dove finisce "Incolla"

    // Più la nota è forte, più il rosso è acceso
    inline juce::Colour forVelocity (int velocity)
    {
        return juce::Colour (0xff6e1a20).interpolatedWith (juce::Colour (0xffff6066), (float) velocity / 127.0f);
    }

    // Sfumatura leggera dall'alto in basso: un po' più chiara sopra
    inline juce::ColourGradient verticalShade (juce::Colour base, juce::Rectangle<float> area, float amount = 0.05f)
    {
        return juce::ColourGradient (base.brighter (amount), area.getX(), area.getY(),
                                     base.darker (amount), area.getX(), area.getBottom(), false);
    }
}
