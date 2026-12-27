// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
#pragma once

#include <juce_audio_formats/juce_audio_formats.h>
#include <functional>
#include <optional>

//==============================================================================
/** Ce que le studio a compris du tempo d'un son. */
struct TempoAnalysis
{
    enum class Status { sure, likely, none };   // none : pas de rythme clair (voix seule, nappe, bruit, trop court)

    Status status = Status::none;
    double bpm = 0.0;            // entre 60 et 200, arrondi à l'entier quand il en est très proche, sinon à 0,1 ou 0,01 près selon la précision réelle
    double confidence = 0.0;     // 0 à 1
    double firstBeat = 0.0;      // instant (s) du premier temps, utile pour savoir si le morceau commence pile sur le temps
                                 // (un temps, pas forcément le premier de la mesure ; après un silence, le premier où l'on entend quelque chose)

    bool isUsable() const        { return status != Status::none; }
};

//==============================================================================
/** Trouve le tempo d'un morceau dont la vitesse ne change pas, comme presque tous les beats.

    On relève les attaques (kick, caisse claire, charleys, notes), on cherche tous les combien elles se répètent, puis on suit ce battement
    d'un bout à l'autre du morceau : c'est ce qui donne un tempo exact, et ce qui permet de refuser une voix seule ou un bruit.
    Quand la moitié ou le double est tout aussi crédible (70 ou 140), la réponse est « likely », jamais « sure ».
*/
class TempoFinder
{
public:
    /** Appelée pendant le travail avec l'avancement (0 à 1). Renvoyer false pour arrêter. */
    using Progress = std::function<bool (float)>;

    static constexpr double shortest = 4.0;            // secondes

    static TempoAnalysis analyse (juce::AudioFormatReader&, const Progress& = {});
    static TempoAnalysis analyse (const juce::File&, const Progress& = {});

    /** « Dark trap 142 BPM Am.mp3 » -> 142. Les vendeurs de beats l'écrivent presque toujours. */
    static std::optional<double> fromFileName (const juce::String& nameWithoutExtension);
};
