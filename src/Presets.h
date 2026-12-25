// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
#pragma once

#include "Effects.h"

//==============================================================================
/** Une chaîne d'effets avec ses réglages, sous un nom.

    Un preset est un petit fichier texte (JSON) : il se partage comme n'importe quel fichier.
*/
struct Preset
{
    juce::String name, description;
    juce::var effects;          // liste d'effets, dans l'ordre où le son les traverse
    juce::File file;            // vide pour les presets fournis avec le logiciel
};

class PresetLibrary
{
public:
    explicit PresetLibrary (const juce::File& whereToSave) : folder (whereToSave) {}

    static constexpr const char* fileExtension = ".studiopreset";
    static constexpr int maxEffects = 32;

    /** Presets fournis avec le logiciel. */
    static const std::vector<Preset>& getFactoryPresets();

    /** Presets de l'utilisateur, par ordre alphabétique. Un fichier abîmé est ignoré. */
    std::vector<Preset> getSaved() const;
    bool exists (const juce::String& name) const        { return getFileFor (name).existsAsFile(); }

    juce::Result save (const juce::String& name, const juce::var& effects);
    juce::Result rename (const Preset&, const juce::String& newName);
    /** Range un preset reçu dans la bibliothèque. S'il existe déjà, le nouveau reçoit un numéro. */
    juce::Result importFile (const juce::File&, Preset& result);
    static juce::Result read (const juce::File&, Preset& result);

    /** Lit un texte JSON venu de l'extérieur. Refuse ceux qui sont piégés pour faire planter le lecteur. */
    static juce::Result parse (const juce::String& text, juce::var& json);
    /** Vérifie le contenu d'un preset déjà lu. */
    static juce::Result check (const juce::var& json, Preset& result);
    /** Range un preset sous son nom, ou avec un numéro si ce nom est déjà pris par un autre. */
    juce::Result add (Preset&);

    juce::File folder;

private:
    juce::File getFileFor (const juce::String& name) const;
    juce::Result write (const juce::File&, const juce::String& name, const juce::var& effects) const;
};
