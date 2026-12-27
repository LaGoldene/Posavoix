// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
#pragma once

#include "Common.h"

/** Écrire sur le disque sans jamais abîmer ce qui s'y trouve déjà.

    Tout passe par un fichier préparé à côté, vraiment écrit sur le disque, puis mis en place d'un seul coup :
    une coupure de courant laisse l'ancien fichier ou le nouveau, jamais un mélange des deux.
*/
namespace safefile
{
    /** Attend que Windows ait écrit ce fichier pour de bon, et pas seulement en mémoire. */
    juce::Result flush (const juce::File&);
    /** Met « ready » à la place de « target ». Les deux doivent être sur le même disque. En cas d'échec, target n'a pas bougé. */
    juce::Result replace (const juce::File& ready, const juce::File& target);

    juce::Result write (const juce::File& target, const void* data, size_t size);
    juce::Result write (const juce::File& target, const juce::String& text);
    juce::Result copy (const juce::File& source, const juce::File& target);

    /** Un nom provisoire à côté de ce fichier, sur le même disque. Il reste si Posavoix s'arrête d'un coup : voir removeLeftovers. */
    juce::File getReadyFile (const juce::File& target);
    /** Efface les fichiers provisoires laissés dans ce dossier par un arrêt brutal. */
    void removeLeftovers (const juce::File& folder);

    /** Place libre sur le disque de ce fichier, en octets. */
    juce::int64 getFreeSpace (const juce::File&);
    /** « 1,2 Go », « 350 Mo »… */
    juce::String describeSize (juce::int64 bytes);

    /** Un message pour débutant : disque plein, fichier pris par un autre logiciel, dossier protégé… */
    juce::String explainFailure (const juce::File&);

    /** Pour les tests automatiques : un disque presque plein, sans remplir le vrai. -1 : le vrai disque. */
    struct Trial
    {
        std::atomic<juce::int64> freeSpace { -1 };      // place annoncée
        std::atomic<juce::int64> writable { -1 };       // octets encore acceptés avant que les écritures échouent
    };

    extern Trial trial;

    /** Faux si le faux disque des tests est plein. */
    bool canWrite (juce::int64 bytes);
}
