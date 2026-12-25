// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
#pragma once

#include <JuceHeader.h>

namespace te = tracktion;
using namespace std::literals;

/** Texte français écrit en UTF-8 dans le code source. */
inline juce::String U (const char* utf8)            { return juce::String::fromUTF8 (utf8); }

namespace theme
{
    const juce::Colour background   { 0xff12141b };
    const juce::Colour panel        { 0xff1a1d27 };
    const juce::Colour raised       { 0xff242836 };
    const juce::Colour lane         { 0xff161922 };
    const juce::Colour selected     { 0xff222634 };
    const juce::Colour line         { 0xff2c3142 };
    const juce::Colour text         { 0xffe8eaf2 };
    const juce::Colour dimText      { 0xff8d94a9 };
    const juce::Colour accent       { 0xff5ce1c6 };
    const juce::Colour record       { 0xffff5a5f };
    const juce::Colour solo         { 0xffffc857 };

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
}
