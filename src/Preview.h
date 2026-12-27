// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
#pragma once

#include "Common.h"
#include "KeyFinder.h"

//==============================================================================
/** Fait écouter un petit son par-dessus le projet, sans l'y ajouter. Il commence et s'arrête toujours en douceur. */
class PreviewPlayer  : private juce::AudioIODeviceCallback
{
public:
    explicit PreviewPlayer (juce::AudioDeviceManager&);
    ~PreviewPlayer() override;

    /** Remplace le son en cours. */
    void play (juce::AudioBuffer<float>, double sampleRate);
    void stop();
    bool isPlaying() const;
    /** Où en est l'écoute, entre 0 et 1. */
    double getPosition() const;
    void setVolumeDb (float);

    /** Prépare quelques échantillons ; les contrôles s'en servent sans carte son. */
    void fill (float* const* outputs, int numOutputs, int numSamples, double deviceRate);

    /** L'accord de la tonalité, note par note puis ensemble : de quoi la comparer au beat à l'oreille. */
    static juce::AudioBuffer<float> makeChord (MusicalKey, double sampleRate);

private:
    struct Sound
    {
        juce::AudioBuffer<float> samples;
        double rate = 44100.0, position = 0.0;
        float gain = 0.0f;
        bool stopping = false;
    };

    void audioDeviceIOCallbackWithContext (const float* const*, int, float* const* outputs, int numOutputs, int numSamples,
                                           const juce::AudioIODeviceCallbackContext&) override;
    void audioDeviceAboutToStart (juce::AudioIODevice*) override;
    void audioDeviceStopped() override      { running = false; playing = false; }
    void addSound (Sound&, float* const* outputs, int numOutputs, int numSamples, double deviceRate);

    juce::AudioDeviceManager& device;
    mutable juce::SpinLock lock;            // tenu un instant, juste le temps d'échanger les sons
    std::unique_ptr<Sound> now, before;     // le son précédent finit de s'éteindre pendant que le nouveau commence
    std::atomic<double> rate { 44100.0 }, progress { 0.0 };
    std::atomic<float> volume { 1.0f };
    std::atomic<bool> playing { false }, running { false };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PreviewPlayer)
};
