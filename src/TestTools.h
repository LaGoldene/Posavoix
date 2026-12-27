// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
#pragma once

#include "MainComponent.h"

/** Outils partagés par les tests automatiques. */
namespace test
{
    constexpr double rate = 44100.0;
    constexpr int blockSize = 512;

    struct TestStorage  : public te::PropertyStorage
    {
        explicit TestStorage (const juce::File& f) : te::PropertyStorage ("PosavoixTest"), folder (f)
        {
            juce::PropertiesFile::Options o;
            o.millisecondsBeforeSaving = -1;
            file = std::make_unique<juce::PropertiesFile> (folder.getChildFile ("reglages.xml"), o);
        }

        juce::File getAppCacheFolder() override             { return folder.getChildFile ("cache"); }
        juce::File getAppPrefsFolder() override             { return folder; }
        juce::PropertiesFile& getPropertiesFile() override  { return *file; }

        juce::File folder;
        std::unique_ptr<juce::PropertiesFile> file;
    };

    struct Report
    {
        explicit Report (const juce::File& f) : file (f)    { file.replaceWithText ({}); }

        void check (bool ok, const juce::String& what, const juce::String& detail = {})
        {
            failures += ok ? 0 : 1;
            log ((ok ? "OK     " : "ECHEC  ") + what + (detail.isNotEmpty() ? "  [" + detail + "]" : juce::String()));
        }

        void log (const juce::String& s)    { file.appendText (s + "\n"); }

        juce::File file;
        int failures = 0;
    };

    inline void pump (int ms)      { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }

    inline juce::AudioBuffer<float> load (const juce::File& f)
    {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        juce::AudioBuffer<float> b;

        if (std::unique_ptr<juce::AudioFormatReader> r (formats.createReaderFor (f)); r != nullptr)
        {
            b.setSize ((int) r->numChannels, (int) r->lengthInSamples);
            r->read (&b, 0, b.getNumSamples(), 0, true, true);
        }

        return b;
    }

    inline void writeWav (const juce::File& f, const juce::AudioBuffer<float>& b)
    {
        f.deleteFile();
        juce::WavAudioFormat wav;
        auto stream = f.createOutputStream();
        std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (stream.release(), rate, (unsigned int) b.getNumChannels(), 24, {}, 0));
        w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    }

    /** Une seconde de silence puis un "clac" par seconde : idéal pour mesurer un décalage. */
    inline juce::AudioBuffer<float> makeClicks (int seconds)
    {
        juce::AudioBuffer<float> b (1, (int) rate * seconds);
        b.clear();

        for (int s = 1; s < seconds; ++s)
            for (int i = 0; i < 200; ++i)
                b.setSample (0, (int) rate * s + i, 0.8f * std::cos ((float) i * 0.3f) * (1.0f - (float) i / 200.0f));

        return b;
    }

    inline int findFirstAbove (const juce::AudioBuffer<float>& b, float level, int from = 0)
    {
        for (int i = from; i < b.getNumSamples(); ++i)
            if (std::abs (b.getSample (0, i)) > level)
                return i;

        return -1;
    }

    /** Le moteur avec une carte son simulée, dont la sortie est renvoyée dans l'entrée
        comme un micro posé devant une enceinte. */
    struct SimulatedStudio
    {
        explicit SimulatedStudio (const juce::File& folder, int numInputs = 1)
            : engine (std::make_unique<TestStorage> (folder), std::make_unique<StudioUI>(),
                      std::make_unique<StudioBehaviour>()),
              audio (engine.getDeviceManager().getHostedAudioDeviceInterface())
        {
            te::HostedAudioDeviceInterface::Parameters device;
            device.sampleRate = rate;
            device.blockSize = blockSize;
            device.inputChannels = numInputs;      // 0 : aucun micro branché
            device.outputChannels = 2;
            device.inputLatencyNumSamples = 1000;
            device.outputLatencyNumSamples = 250;

            audio.initialise (device);
            audio.prepareToPlay (rate, blockSize);
            engine.getDeviceManager().dispatchPendingUpdates();
            loop.clear();
        }

        void run (double seconds)
        {
            for (int n = juce::roundToInt (seconds * rate / blockSize); --n >= 0;)
            {
                juce::MidiBuffer midi;

                if (inputOffset != 0.0f)
                    for (int ch = 0; ch < loop.getNumChannels(); ++ch)
                        juce::FloatVectorOperations::fill (loop.getWritePointer (ch), inputOffset, loop.getNumSamples());

                audio.processBlock (loop, midi);
                pump (2);
            }
        }

        te::Engine engine;
        te::HostedAudioDeviceInterface& audio;
        juce::AudioBuffer<float> loop { 2, blockSize };
        float inputOffset = 0.0f;       // si différent de 0, le micro n'envoie que ce décalage constant
    };

    inline juce::Result exportAndWait (Session& s, const juce::File& f)
    {
        bool done = false;
        auto outcome = juce::Result::ok();

        if (auto r = s.startExport (f, [&] (const Session::ExportEnd& end) { outcome = end.result; done = true; }); r.failed())
            return r;

        for (int i = 0; i < 1500 && ! done; ++i)
            pump (20);

        return done ? outcome : juce::Result::fail ("delai depasse");
    }
}
