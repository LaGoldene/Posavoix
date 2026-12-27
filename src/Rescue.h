// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
#pragma once

#include "SafeFile.h"

/** Les copies de secours d'un projet, dans son dossier « Secours » :

    - « en-cours.studio » : le travail pas encore enregistré, réécrit pendant qu'on travaille. Il n'existe plus une fois
      le projet fermé normalement : s'il est là à l'ouverture, c'est que Posavoix ou le PC s'est arrêté d'un coup ;
    - « copie.studio » : la jumelle du dernier enregistrement, au cas où le vrai fichier serait abîmé ;
    - des versions datées, pour revenir en arrière.
*/
namespace rescue
{
    constexpr const char* folderName = "Secours";

    juce::File getFolder (const juce::File& projectFile);
    juce::File getLiveFile (const juce::File& projectFile);
    juce::File getTwinFile (const juce::File& projectFile);

    /** Lit un projet. nullptr si le fichier est abîmé, vide ou d'une autre sorte. */
    std::unique_ptr<juce::XmlElement> read (const juce::File&);

    //==============================================================================
    /** La prise qui s'enregistrait au moment de l'arrêt. Notée dans « en-cours.studio ». */
    struct RunningTake
    {
        juce::String file;          // par rapport au dossier du projet
        juce::String track;         // identifiant de la piste
        juce::String trackName;
        double start = 0.0;
    };

    void write (juce::XmlElement& project, const std::vector<RunningTake>&);
    /** Lit les prises notées et les retire du projet. */
    std::vector<RunningTake> takeOut (juce::XmlElement& project);

    //==============================================================================
    /** Ce que Posavoix a pu retrouver après un arrêt brutal. */
    struct Found
    {
        juce::Time time;
        bool hasTake = false;       // une prise s'enregistrait
    };

    /** Vide s'il n'y a rien à récupérer. */
    std::optional<Found> find (const juce::File& projectFile);

    //==============================================================================
    struct Version
    {
        juce::File file;
        juce::Time time;
        juce::String label;         // « Aujourd'hui à 14:32 »
        bool wasSaved = true;       // sinon : un travail qui n'avait pas été enregistré
    };

    /** Les versions qu'on peut essayer de rouvrir, la plus récente d'abord. */
    std::vector<Version> findVersions (const juce::File& projectFile);
    /** La meilleure copie quand le fichier du projet est abîmé ou absent. Un fichier vide s'il n'y en a pas. */
    juce::File findBestCopy (const juce::File& projectFile);

    /** Range une copie datée. wasSaved : elle vient d'un vrai enregistrement. */
    juce::Result keep (const juce::File& source, const juce::File& projectFile, bool wasSaved);
    /** Range « en-cours.studio » avec les versions datées : la personne ne l'a pas voulu, mais elle peut changer d'avis. */
    juce::Result setAside (const juce::File& projectFile);
    /** Garde un fichier de projet abîmé : quelqu'un saura peut-être en tirer quelque chose. */
    void keepDamaged (const juce::File& projectFile);
    /** Vrai si la dernière version enregistrée gardée date d'assez longtemps pour en garder une autre. */
    bool isTimeForAVersion (const juce::File& projectFile);

    juce::String describe (juce::Time);

    //==============================================================================
    /** Protège les réglages du logiciel : reprend leur copie s'ils sont abîmés, sinon en refait une. À appeler au lancement. */
    void protectSettings (const juce::File& settings);
}
