// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
#pragma once

#include <juce_audio_formats/juce_audio_formats.h>
#include <functional>

//==============================================================================
/** Ce que Windows sait déjà lire et écrire : M4A, AAC, et le MP3 à l'export.

    Tout peut être appelé depuis n'importe quel thread, mais prend du temps : jamais depuis le thread principal.
    Le son est écrit dans un fichier provisoire, à côté du vrai, qui ne prend sa place qu'une fois complet. Après un
    échec ou un arrêt il ne reste rien, et un ancien fichier du même nom est toujours là, intact.
*/
class MediaCodec
{
public:
    using Progress = std::function<bool (float)>;      // 0 à 1 ; renvoyer false pour arrêter

    /** Extensions à proposer en plus de celles que JUCE lit, séparées par des points-virgules. */
    static juce::String getReadableExtensions();

    /** Décode n'importe quel son que Windows sait lire vers un WAV 24 bits, à la même fréquence que la source.
        1 ou 2 voies ; au-delà, le son est mélangé en stéréo. */
    static juce::Result decodeToWav (const juce::File& source, const juce::File& target, const Progress& = {});

    /** Faux sur les Windows « N » sans le pack multimédia. */
    static bool canWriteMp3();

    /** Écrit un MP3 à débit constant (44,1 ou 48 kHz), en multipliant le son par gain et en le limitant à ±1.
        Au-dessus de 128 kbps, Windows n'écrit que de la stéréo : un son mono y est mis à l'identique des deux côtés. */
    static juce::Result writeMp3 (juce::AudioFormatReader& source, float gain, const juce::File& target, int kbps, const Progress& = {});
};
