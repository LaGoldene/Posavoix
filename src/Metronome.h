// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
#pragma once

#include "Common.h"

/** Le métronome et le décompte.

    Celui du moteur part toujours du tout début du projet. Un beat commence rarement pile là : le sien serait décalé, surtout le
    décompte, qui sonne avant le début. Le nôtre tombe sur les temps du beat, avant comme après zéro. Il n'est jamais exporté.
*/
class Metronome  : private te::ModifierTimer
{
public:
    explicit Metronome (te::Engine&);
    ~Metronome() override;

    /** Le projet à suivre, ou nullptr avant de le fermer. */
    void attach (te::Edit*);

    /** beat : la durée d'un temps ; anchor : un instant du projet où un temps tombe. */
    void setGrid (double beatSeconds, double anchor);
    void setOn (bool shouldClick)           { on = shouldClick; }

    /** Les coups à compter avant cet instant. Le premier est plus aigu. */
    void countIn (te::TimePosition start, int numBeats);
    void stopCounting()                     { firstCounted = 0; lastCounted = -1; }
    /** 4, 3, 2, 1 pendant le décompte, sinon 0. */
    int getCount (te::TimePosition now) const;

    /** Le temps le plus proche de cet instant. */
    double getNearestBeat (double seconds) const;

private:
    struct Output;

    void updateStreamTime (te::TimePosition, int numSamples) override;
    void process (juce::AudioBuffer<float>&);
    void prepare (double newSampleRate);
    double getBeatTime (juce::int64 number) const       { return anchor + (double) number * beat; }

    te::Engine& engine;
    te::Edit* edit = nullptr;
    std::atomic<double> beat { 0.5 }, anchor { 0.0 };
    std::atomic<bool> on { false };
    std::atomic<juce::int64> firstCounted { 0 }, lastCounted { -1 };

    // Pour le thread audio seulement.
    static constexpr int ringSize = 1 << 17;            // assez pour le retard des effets les plus lents
    juce::AudioBuffer<float> clicks { 2, 0 };           // aigu, normal
    std::vector<float> ring = std::vector<float> ((size_t) ringSize);
    double sampleRate = 0.0;
    int readPosition = 0, written = 0, latency = 0;
    bool isPlaying = false, isRingEmpty = true;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Metronome)
};
