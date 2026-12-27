// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
#pragma once

#include "Common.h"
#include "KeyFinder.h"

//==============================================================================
/** La tonalité du projet, écrite dans le fichier du projet.

    Elle vient d'une analyse ou du musicien, et le choix du musicien passe toujours devant. Un morceau peut en avoir plusieurs, l'une après
    l'autre. Les anciennes versions de Posavoix ignorent simplement ces informations.
*/
struct ProjectKey
{
    struct Step
    {
        double start = 0.0;         // en secondes, sur la ligne de temps du projet
        MusicalKey key;
        bool operator== (const Step& o) const   { return key == o.key && std::abs (start - o.start) < 0.001; }
    };

    /** Rangée par ordre de temps, la première commence à 0. Vide tant qu'aucune tonalité n'est connue. */
    using Timeline = std::vector<Step>;

    static const juce::Identifier type;                     // la branche « TONALITE » du projet
    static constexpr int maxSteps = 64;

    /** Ce que l'autotune doit suivre. */
    static Timeline getTimeline (const te::Edit&);
    static const Step* getStepAt (const Timeline&, double time);
    static std::optional<MusicalKey> getKeyAt (const te::Edit&, double time);

    static bool isChosenByHand (const te::Edit&);
    /** Une liste vide efface le choix et revient à l'analyse. S'annule avec Ctrl+Z. */
    static void setByHand (te::Edit&, Timeline);
    /** Vrai si le son pour lequel le musicien avait choisi la tonalité n'est plus dans le projet : le beat a sans doute changé. */
    static bool isChoiceOutdated (const te::Edit&);

    /** Une analyse est gardée par son. Celle qui compte est celle d'un son toujours présent sur les pistes : enlever le beat enlève
        sa tonalité, et Ctrl+Z ramène les deux. */
    static std::optional<KeyAnalysis> getAnalysis (const te::Edit&);
    static std::optional<KeyAnalysis> getAnalysisOf (const te::Edit&, const juce::String& fileName);
    /** Nom du fichier dont vient la tonalité, dans le dossier Audio du projet. */
    static juce::String getAnalysedFile (const te::Edit&);
    /** N'entre pas dans « Annuler » : ce n'est pas une action du musicien. wanted : le musicien a demandé ce son-là, il passe devant les autres. */
    static void setAnalysis (te::Edit&, const KeyAnalysis&, const juce::String& fileName, bool wanted = false);
    /** Vrai s'il manque une tonalité crédible parmi les sons présents. */
    static bool needsAnalysis (const te::Edit&);

    /** Les clips qui jouent ce fichier, par ordre de temps. */
    static juce::Array<te::WaveAudioClip*> findClips (const te::Edit&, const juce::String& fileName);
    static bool hasClip (const te::Edit&, const juce::String& fileName);
};
