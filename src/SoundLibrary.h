// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
#pragma once

#include "Session.h"

/** Un son livré avec Posavoix. */
struct Sound
{
    juce::String id, name, category, words;     // les mots servent à la recherche
    double seconds = 0.0;
    bool loops = false;                         // la fin s'enchaîne avec le début
    std::vector<float> shape;                   // forme d'onde simplifiée, de 0 à 1
};

//==============================================================================
/** Les sons livrés avec Posavoix. Ils sont dans le logiciel lui-même : rien à télécharger, et ils marchent sans internet. */
class SoundLibrary
{
public:
    struct Category { juce::String id, name; };

    static const std::vector<Category>& getCategories();
    static const std::vector<Sound>& getSounds();
    static const Sound* find (const juce::String& id);

    /** category vide : toutes. La recherche ignore les accents et les majuscules, et chaque mot tapé doit se retrouver. */
    static std::vector<const Sound*> search (const juce::String& words, const juce::String& category);

    /** Décode un son. Un tampon vide veut dire que le son est illisible. */
    static juce::AudioBuffer<float> load (const Sound&, double& sampleRate);
    /** Copie le son en WAV dans un dossier, ou retrouve la copie déjà faite. */
    static juce::Result copyInto (const Sound&, const juce::File& folder, juce::File& result);

    /** Pose un son dans le projet, en un seul Ctrl+Z. Sans piste choisie, il va sur une piste « Sons » qui a de la place.
        Si la piste choisie est déjà occupée à cet endroit, il va aussi sur une piste « Sons » : jamais de superposition. */
    static juce::Result addTo (Session&, const Sound&, te::AudioTrack* wanted, te::TimePosition, te::Clip::Ptr& added);
    /** Vrai pour un clip qui vient d'ici : un bruitage ne dit rien de la tonalité du morceau. */
    static bool isFromLibrary (const te::Clip&);
    /** Vrai pour les pistes « Sons », créées pour accueillir les bruitages. */
    static bool isSoundTrack (const te::Track&);
    static te::AudioTrack* addSoundTrack (Session&);

    /** Ce que contient un son tiré avec la souris. */
    static juce::String toDragText (const Sound& s)         { return "posavoix-son:" + s.id; }
    static const Sound* fromDragText (const juce::String& t){ return t.startsWith ("posavoix-son:") ? find (t.fromFirstOccurrenceOf (":", false, false)) : nullptr; }
};
