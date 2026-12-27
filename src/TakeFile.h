// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
#pragma once

#include "SafeFile.h"

//==============================================================================
/** Le format des prises : un WAV ordinaire, écrit pour de bon sur le disque toutes les 3 secondes.

    Un WAV classique annonce « 0 seconde » jusqu'à la fin de l'enregistrement, et ses dernières secondes attendent
    en mémoire : après un plantage, il est illisible. Celui-ci reste lisible à tout moment.
*/
class TakeFormat  : public juce::AudioFormat
{
public:
    static constexpr const char* name = "Posavoix WAV";

    TakeFormat() : juce::AudioFormat (name, ".wav") {}

    juce::Array<int> getPossibleSampleRates() override                                  { return wav.getPossibleSampleRates(); }
    juce::Array<int> getPossibleBitDepths() override                                    { return wav.getPossibleBitDepths(); }
    bool canDoStereo() override                                                         { return true; }
    bool canDoMono() override                                                           { return true; }
    bool isCompressed() override                                                        { return false; }
    juce::AudioFormatReader* createReaderFor (juce::InputStream* s, bool d) override    { return wav.createReaderFor (s, d); }

    juce::AudioFormatWriter* createWriterFor (juce::OutputStream*, double sampleRate, unsigned int numChannels, int bits,
                                              const juce::StringPairArray& metadata, int quality) override;
    using juce::AudioFormat::createWriterFor;

private:
    juce::WavAudioFormat wav;
};

//==============================================================================
/** Tant que cet objet existe, Windows refuse d'effacer le fichier de la prise.

    Quand la carte son change ou disparaît, le moteur audio jette la prise en cours : grâce à ceci, elle reste sur le disque.
*/
class TakeLock
{
public:
    explicit TakeLock (const juce::File&);
    ~TakeLock();

private:
    void* handle = nullptr;
    JUCE_DECLARE_NON_COPYABLE (TakeLock)
};

//==============================================================================
/** Remet en état le fichier d'une prise coupée par un plantage : son en-tête redit sa vraie longueur. */
namespace takefile
{
    /** Durée lisible, 0 si le fichier est vide ou illisible. */
    double getSeconds (const juce::File&);
    /** Vrai si le fichier contient plus de son que ce qu'il annonce. */
    bool isInterrupted (const juce::File&);
    juce::Result repair (const juce::File&);
    /** Écoute la suite d'une prise en cours, à partir de position (en octets), et avance position. Renvoie le nombre de dixièmes de seconde
        plus forts que quietest (dB), ou rien s'il n'y a encore rien de nouveau à lire.
        Certains micros ajoutent un décalage constant, même coupés : ce n'est pas du son, il ne compte pas. */
    std::optional<int> countSounds (const juce::File&, float quietest, juce::int64& position);
    /** Vrai si le fichier commence par un blanc complet d'au moins cette durée : même un micro coupé n'est presque jamais aussi muet. */
    bool startsWithBlank (const juce::File&, double seconds);
}
