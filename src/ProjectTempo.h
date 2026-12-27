// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
#pragma once

#include "Common.h"
#include "TempoFinder.h"

/** Le BPM du projet : trouvé dans le beat, ou choisi par le musicien, dont le choix passe toujours devant.

    Changer le BPM ne déplace jamais les sons : il règle le métronome, le décompte et les échos.
*/
struct ProjectTempo
{
    struct Found
    {
        TempoAnalysis analysis;
        juce::String fileName;      // dans le dossier Audio du projet
        double anchor = 0.0;        // un instant du projet où tombe un temps du beat
    };

    static const juce::Identifier type;                     // la branche « RYTHME » du projet
    static constexpr double slowest = 30.0, fastest = 300.0;

    /** Le rythme du plus long son présent sur les pistes, parmi ceux qui ont été écoutés. */
    static std::optional<Found> getFound (const te::Edit&);
    static std::optional<TempoAnalysis> getAnalysisOf (const te::Edit&, const juce::String& fileName);
    /** N'entre pas dans « Annuler ». wanted : le musicien a demandé ce son-là. */
    static void setAnalysis (te::Edit&, const TempoAnalysis&, const juce::String& fileName, double seconds, bool wanted = false);

    static std::optional<double> getManual (const te::Edit&);
    /** S'annule avec Ctrl+Z. Sans valeur : revient au BPM trouvé. */
    static void setManual (te::Edit&, std::optional<double>);
    /** Vrai si le beat pour lequel le BPM avait été choisi n'est plus là. */
    static bool isChoiceOutdated (const te::Edit&);

    /** Règle le métronome du moteur. Renvoie vrai si quelque chose a changé. Un ancien projet, où rien n'a été cherché ni choisi, reste tel quel. */
    static bool apply (te::Edit&);
    /** Vrai si apply() changerait quelque chose. */
    static bool isPending (const te::Edit&);

    static double getBpm (const te::Edit&);
    /** Un instant du projet où tombe un temps du beat : 0 s'il n'y en a pas. */
    static double getAnchor (const te::Edit&);
    /** « 142 » ou « 92,5 » */
    static juce::String describe (double bpm);

    /** Complète l'écoute avec le BPM écrit dans le nom du fichier, s'il y en a un. */
    static TempoAnalysis combine (TempoAnalysis, std::optional<double> written);
};
