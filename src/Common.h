// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
#pragma once

#include <JuceHeader.h>

namespace te = tracktion;
using namespace std::literals;

/** Texte français écrit en UTF-8 dans le code source. */
inline juce::String U (const char* utf8)            { return juce::String::fromUTF8 (utf8); }

/** Le style « console de studio » : un boîtier graphite, des touches en relief et des voyants ambre. */
namespace theme
{
    const juce::Colour background   { 0xff141312 };     // le fond, derrière tout le reste
    const juce::Colour panel        { 0xff262321 };     // le boîtier : barres, réglages, fenêtres
    const juce::Colour raised       { 0xff3a3632 };     // les touches
    const juce::Colour lane         { 0xff1b1918 };     // les pistes
    const juce::Colour selected     { 0xff322e2a };
    const juce::Colour line         { 0xff45403b };
    const juce::Colour groove       { 0xff0e0d0c };     // les creux : écrans, rainures, champs de texte
    const juce::Colour text         { 0xfff1ede6 };
    const juce::Colour dimText      { 0xffaaa298 };
    const juce::Colour accent       { 0xffffa133 };     // ambre : ce qui est allumé
    const juce::Colour lcd          { 0xffffb65c };     // chiffres de l'afficheur
    const juce::Colour record       { 0xffff524a };
    const juce::Colour solo         { 0xfff7e35c };
    const juce::Colour mute         { 0xff6cb0ff };
    const juce::Colour good         { 0xff5bd07f };     // voyants verts

    /** Couleurs proposées pour les pistes. */
    inline const juce::Array<juce::Colour>& trackColours()
    {
        static const juce::Array<juce::Colour> colours
        {
            juce::Colour (0xff5ce1c6), juce::Colour (0xffff8a5b), juce::Colour (0xff8f7bff), juce::Colour (0xffffc857),
            juce::Colour (0xff4fb3ff), juce::Colour (0xffff6fae), juce::Colour (0xff8ddc6a), juce::Colour (0xffff5a5f),
            juce::Colour (0xffc58bff), juce::Colour (0xff3ecfe0), juce::Colour (0xffe3a25f), juce::Colour (0xffa9b4d0)
        };
        return colours;
    }

    //==============================================================================
    /** L'écriture des façades de console : titres, touches et chiffres. Les textes à lire restent en Segoe UI. */
    juce::Font label (float height, bool bold = false);
    /** En majuscules, accents compris. */
    juce::String inCapitals (const juce::String&);
    /** Petit titre gravé, en capitales espacées. */
    void drawEngraved (juce::Graphics&, const juce::String&, juce::Rectangle<int>, juce::Justification = juce::Justification::centredLeft, float height = 11.5f);

    /** La façade d'un boîtier : un métal très légèrement éclairé par le haut. */
    void drawPanel (juce::Graphics&, juce::Rectangle<int>);
    /** Un creux sombre : écran, rainure, liste. */
    void drawWell (juce::Graphics&, juce::Rectangle<float>, float corner = 3.0f);
    /** Une touche en relief. lit : elle est allumée. */
    void drawKey (juce::Graphics&, juce::Rectangle<float>, juce::Colour, bool highlighted, bool down, bool lit, float corner = 3.5f);
    /** Un petit voyant rond. */
    void drawLed (juce::Graphics&, juce::Point<float> centre, float radius, juce::Colour, bool on);
    /** Des segments de lumière, vert puis jaune puis rouge. proportion et peak vont de 0 à 1. */
    void drawMeter (juce::Graphics&, juce::Rectangle<float>, float proportion, float peak, bool clipped, bool enabled = true);

    /** Met la barre de titre de Windows en sombre, comme le reste du studio. */
    void darkenTitleBar (juce::Component&);
}
