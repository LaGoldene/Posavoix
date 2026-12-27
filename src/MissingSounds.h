// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
#pragma once

#include "Common.h"

/** Un son du projet dont le fichier n'est plus là. */
struct MissingSound
{
    juce::File file;                // là où il devrait être
    juce::String name;              // celui du clip
    juce::int64 size = 0;           // en octets ; 0 si le projet date d'avant la version 0.6
    double seconds = 0.0;           // le projet en utilise au moins autant
    bool isTake = false;            // une voix enregistrée : deux projets ont souvent un « Voix 1_1.wav »
    bool isHeard = false;           // sur une piste qui n'est pas coupée
};

namespace sounds
{
    /** À faire avant d'enregistrer : la taille de chaque fichier servira à le reconnaître s'il change de nom ou de place. */
    void rememberSizes (te::Edit&);

    std::vector<MissingSound> findMissing (te::Edit&);

    /** Cherche chaque son dans ce dossier, et renvoie un fichier par son, vide s'il n'y est pas. Dans le doute, on ne devine pas :
        un mauvais son mis à la place du bon serait pire qu'un trou. Peut tourner hors du thread principal.
        deep : dans tous les sous-dossiers, sinon seulement ceux du premier niveau. */
    std::vector<juce::File> search (const std::vector<MissingSound>&, const juce::File& folder, const juce::String& projectName, bool deep,
                                    const std::function<bool()>& shouldStop);

    double getSeconds (const juce::File&);

    /** Les clips qui jouaient ce fichier jouent celui-ci. Les deux peuvent être le même, s'il vient de revenir. */
    void replace (te::Edit&, const juce::File& missing, const juce::File& found);

    /** Un projet déplacé ou renommé : un fichier du même nom, pas loin de l'ancien ou dans le dossier des projets, même rangé dans des sous-dossiers. Rend la main en 2 s au plus. */
    juce::File findMovedProject (const juce::File& project, const juce::File& projectsFolder);
    /** « E: » si ce fichier est sur un disque qui n'est pas branché, sinon rien. */
    juce::String getMissingDrive (const juce::File&);
}
