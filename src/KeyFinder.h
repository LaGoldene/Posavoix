// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
#pragma once

#include <juce_audio_formats/juce_audio_formats.h>
#include <array>
#include <functional>
#include <vector>

//==============================================================================
/** Une tonalité : 0 à 11 = do majeur à si majeur, 12 à 23 = do mineur à si mineur. */
struct MusicalKey
{
    int root = 0;           // 0 = do ... 11 = si
    bool minor = false;

    static MusicalKey fromIndex (int i)             { return { i % 12, i >= 12 }; }
    int toIndex() const                             { return root + (minor ? 12 : 0); }
    /** L'autre tonalité faite des mêmes notes : la mineur pour do majeur. */
    MusicalKey getRelative() const                  { return { (root + (minor ? 3 : 9)) % 12, ! minor }; }
    bool operator== (const MusicalKey& o) const     { return root == o.root && minor == o.minor; }
    bool operator!= (const MusicalKey& o) const     { return ! operator== (o); }

    juce::String getName() const;                   // « La mineur »
    juce::String getShortName() const;              // « Am », comme dans le nom des beats
};

/** Une chance entre 0 et 1 pour chacune des 24 tonalités. */
using KeyChances = std::array<float, 24>;

/** Un passage du morceau qui garde la même tonalité. */
struct KeySection
{
    double start = 0.0, end = 0.0;      // en secondes
    MusicalKey key;
    KeyChances chances {};
};

//==============================================================================
/** Ce que le studio a compris d'un son. */
struct KeyAnalysis
{
    enum class Status
    {
        sure,               // une seule réponse vraiment crédible
        sameNotes,          // les notes sont sûres, mais pas le choix entre majeur et son relatif mineur
        likely,             // sans doute la bonne, environ trois fois sur quatre : à vérifier à l'oreille
        unsure,             // plusieurs réponses possibles : au musicien de choisir
        noNotes,            // batterie, bruit, parole : pas de notes claires
        tooShort,
        failed              // fichier illisible, ou analyse arrêtée
    };

    Status status = Status::failed;
    KeyChances chances {};              // sur tout le morceau, ou sur le passage le plus long s'il change de tonalité
    std::vector<KeySection> sections;   // au moins une si des notes ont été trouvées
    float tuning = 0.0f;                // écart avec le la 440, en demi-tons
    bool tuningIsClear = false;
    double seconds = 0.0;

    bool hasKey() const                 { return status <= Status::unsure; }
    /** Assez crédible pour servir sans demander. */
    bool isUsable() const               { return status <= Status::likely; }
    /** La plus probable. Quand le morceau change de tonalité, c'est celle du passage le plus long. */
    MusicalKey getBest() const;
    bool changesKey() const             { return sections.size() > 1; }
    /** Les tonalités les plus probables, la meilleure d'abord. */
    std::vector<MusicalKey> getRanking() const;
    /** Pareil, mais une seule fois les mêmes notes : pour l'autotune, une tonalité et sa relative ne changent rien. */
    std::vector<MusicalKey> getChoices (int maxNum) const;
    /** Chance que ces notes-là soient les bonnes, majeur et relatif mineur réunis. */
    static float getNotesChance (const KeyChances&, MusicalKey);
};

//==============================================================================
/** Trouve la tonalité d'un morceau.

    Le son est découpé en blocs de 3 secondes. Dans chacun, on relève les notes qui sonnent (graves, médiums, aigus)
    et les notes jouées au-dessus de chaque basse. Un petit réseau, réglé sur de vrais morceaux, en tire une chance pour
    chaque tonalité. Il traite les douze notes de la même façon : ce qu'il sait de do majeur vaut pour toutes les autres.
*/
class KeyFinder
{
public:
    static constexpr int numChannels = 20;
    static constexpr double blockSeconds = 3.0, shortest = 4.0;

    static constexpr int lowestNote = 28, numNotes = 78;        // du mi grave de la basse au la 7

    /** Les notes qui sonnent à un instant (il y en a un tous les 0,3 seconde), et la part du son faite de notes tenues. */
    struct Moment
    {
        std::array<float, numNotes> notes {};
        float tonal = 0.0f, total = 0.0f;
    };

    /** Ce qui a été relevé dans un bloc. Les blocs s'additionnent. */
    struct Block
    {
        std::array<std::array<float, 12>, numChannels> notes {};
        float tonal = 0.0f, total = 0.0f;
        void add (const Block&);
    };

    struct Measures
    {
        std::vector<Moment> moments;
        float tuning = 0.0f, tuningClarity = 0.0f;
        double seconds = 0.0;
        bool ok = false;
    };

    /** Appelée pendant le travail avec l'avancement (0 à 1). Renvoyer false pour arrêter. */
    using Progress = std::function<bool (float)>;

    static KeyAnalysis analyse (juce::AudioFormatReader&, const Progress& = {});
    static KeyAnalysis analyse (const juce::File&, const Progress& = {});

    // Les étapes, une par une.
    static Measures measure (juce::AudioFormatReader&, const Progress& = {});
    static std::vector<Block> makeBlocks (const Measures&);
    static KeyChances getChances (const Block&);
    static KeyAnalysis decide (const Measures&);
    static KeyAnalysis::Status judge (const KeyChances&);
};
