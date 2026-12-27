// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
#include "Preview.h"

PreviewPlayer::PreviewPlayer (juce::AudioDeviceManager& d) : device (d)     { device.addAudioCallback (this); }
PreviewPlayer::~PreviewPlayer()                                             { device.removeAudioCallback (this); }

void PreviewPlayer::play (juce::AudioBuffer<float> samples, double sampleRate)
{
    if (samples.getNumSamples() == 0 || samples.getNumChannels() == 0 || sampleRate <= 0.0)
        return stop();

    auto sound = std::make_unique<Sound>();
    sound->samples = std::move (samples);
    sound->rate = sampleRate;
    sound->gain = 1.0f;     // nos sons commencent déjà par un silence
    std::unique_ptr<Sound> old;

    {
        const juce::SpinLock::ScopedLockType hold (lock);
        old = std::move (before);
        before = std::move (now);
        now = std::move (sound);
        progress = 0.0;
        playing = running.load();      // sans carte son, rien ne s'écoute : ne pas faire semblant
    }
}

void PreviewPlayer::stop()
{
    const juce::SpinLock::ScopedLockType hold (lock);

    if (now != nullptr)
        now->stopping = true;
}

bool PreviewPlayer::isPlaying() const       { return playing; }
double PreviewPlayer::getPosition() const   { return progress; }
void PreviewPlayer::setVolumeDb (float db)  { volume = juce::Decibels::decibelsToGain (db, -60.0f); }

void PreviewPlayer::audioDeviceAboutToStart (juce::AudioIODevice* d)
{
    rate = d->getCurrentSampleRate() > 0.0 ? d->getCurrentSampleRate() : 44100.0;
    running = true;
}

void PreviewPlayer::audioDeviceIOCallbackWithContext (const float* const*, int, float* const* outputs, int numOutputs, int numSamples,
                                                      const juce::AudioIODeviceCallbackContext&)
{
    fill (outputs, numOutputs, numSamples, rate);
}

void PreviewPlayer::fill (float* const* outputs, int numOutputs, int numSamples, double deviceRate)
{
    for (int c = 0; c < numOutputs; ++c)
        if (outputs[c] != nullptr)
            juce::FloatVectorOperations::clear (outputs[c], numSamples);

    const juce::SpinLock::ScopedTryLockType hold (lock);

    if (! hold.isLocked())
        return;

    if (before != nullptr)
    {
        before->stopping = true;
        addSound (*before, outputs, numOutputs, numSamples, deviceRate);
    }

    if (now != nullptr && playing)
    {
        addSound (*now, outputs, numOutputs, numSamples, deviceRate);
        progress = juce::jlimit (0.0, 1.0, now->position / now->samples.getNumSamples());
        playing = now->position < now->samples.getNumSamples() && now->gain > 0.0f;
    }
}

void PreviewPlayer::addSound (Sound& s, float* const* outputs, int numOutputs, int numSamples, double deviceRate)
{
    const auto step = s.rate / deviceRate;
    const auto fade = (float) (1.0 / (0.02 * deviceRate));
    const auto length = s.samples.getNumSamples();
    const auto level = volume.load();

    for (int i = 0; i < numSamples && s.gain > 0.0f && s.position < length; ++i, s.position += step)
    {
        if (s.stopping)
            s.gain = juce::jmax (0.0f, s.gain - fade);

        // Interpolation sur quatre points : largement assez propre pour une écoute.
        const auto n = (int) s.position;
        const auto t = (float) (s.position - n);

        for (int c = 0; c < juce::jmin (2, numOutputs); ++c)
        {
            if (outputs[c] == nullptr)
                continue;

            const auto d = s.samples.getReadPointer (juce::jmin (c, s.samples.getNumChannels() - 1));
            const auto at = [&] (int k) { return k >= 0 && k < length ? d[k] : 0.0f; };
            const auto a = at (n - 1), b = at (n), e = at (n + 1), f = at (n + 2);
            const auto v = b + 0.5f * t * (e - a + t * (2.0f * a - 5.0f * b + 4.0f * e - f + t * (3.0f * (b - e) + f - a)));
            outputs[c][i] += v * s.gain * level;
        }
    }
}

juce::AudioBuffer<float> PreviewPlayer::makeChord (MusicalKey key, double sampleRate)
{
    juce::AudioBuffer<float> chord (2, juce::roundToInt (3.4 * sampleRate));
    chord.clear();
    const auto root = 48 + key.root;        // autour du do du milieu
    const int notes[] = { root, root + 12, root + 12 + (key.minor ? 3 : 4), root + 19, root + 24 };
    const double starts[] = { 0.02, 0.02, 0.34, 0.66, 0.98 };

    for (int n = 0; n < 5; ++n)
    {
        const auto frequency = 440.0 * std::pow (2.0, (notes[n] - 69) / 12.0);
        const auto first = juce::roundToInt (starts[n] * sampleRate);

        for (int i = first; i < chord.getNumSamples(); ++i)
        {
            const auto t = (i - first) / sampleRate, left = (chord.getNumSamples() - i) / sampleRate;
            double v = 0.0;

            for (int h = 1; h <= 6; ++h)
                v += std::sin (juce::MathConstants<double>::twoPi * frequency * h * t) * std::pow (0.45, h - 1) * std::exp (-t * (0.9 + 0.7 * h));

            v *= 0.13 * juce::jmin (1.0, t / 0.006) * juce::jmin (1.0, left / 0.25);

            for (int c = 0; c < 2; ++c)
                chord.addSample (c, i, (float) (v * (1.0 + (c == 0 ? -0.12 : 0.12) * (n - 2))));
        }
    }

    return chord;
}
