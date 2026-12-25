// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
#pragma once

#include "Common.h"
#include "Presets.h"

/** Un preset de la bibliothèque, tel qu'il apparaît dans la liste (sans ses réglages). */
struct OnlinePreset
{
    juce::String id, name, author, description, category;
    juce::StringArray effects;          // noms lisibles, dans l'ordre
    juce::StringArray plugins;          // ceux d'entre eux qui sont des plugins VST3
    int downloads = 0;
    bool hidden = false;                // signalé plusieurs fois : seul son auteur le voit encore
};

//==============================================================================
/** La bibliothèque de presets en ligne.

    Les demandes partent sur un autre thread et les réponses arrivent sur le thread principal.
    Il n'y a pas de compte : à la première publication, le studio tire au hasard une clé secrète
    qui reste sur ce PC, chiffrée par Windows. Elle seule permet de modifier ou de supprimer ses presets.
*/
class OnlineLibrary
{
public:
    explicit OnlineLibrary (juce::PropertiesFile&);
    ~OnlineLibrary();

    struct Category { const char* id; const char* name; };
    static const std::vector<Category>& getCategories();

    struct Page
    {
        std::vector<OnlinePreset> presets;
        bool more = false;              // il y en a d'autres à la page suivante
    };

    void search (const juce::String& words, const juce::String& category, bool recentFirst, int page, std::function<void (juce::Result, Page)>);
    /** Les presets publiés depuis ce PC. */
    void getMine (std::function<void (juce::Result, Page)>);
    void download (const juce::String& id, std::function<void (juce::Result, Preset)>);
    /** Publier à nouveau sous le même nom met le preset à jour. La suite reçoit le message à afficher. */
    void publish (const Preset&, const juce::String& author, const juce::String& category, std::function<void (juce::Result, juce::String)>);
    void remove (const juce::String& id, std::function<void (juce::Result)>);
    void report (const juce::String& id, const juce::String& reason, std::function<void (juce::Result)>);

    juce::String getAuthor() const      { return settings.getValue ("bibliothequePseudo"); }

    juce::String address;               // vide tant que la bibliothèque n'est pas ouverte

private:
    void send (const juce::String& method, const juce::URL&, const juce::String& body, const juce::String& key,
               std::function<void (juce::Result, juce::var)>);
    juce::String getKey() const;
    juce::Result createKey();

    juce::PropertiesFile& settings;
    juce::CriticalSection streamLock;
    juce::Array<juce::WebInputStream*> streams;     // les demandes en cours, pour pouvoir les couper en quittant
    bool closing = false;
    juce::ThreadPool threads { 2 };

    JUCE_DECLARE_WEAK_REFERENCEABLE (OnlineLibrary)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (OnlineLibrary)
};
