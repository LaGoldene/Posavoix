// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
//
// Diagnostic de la carte son : Posavoix.exe --diagnostic-audio <dossier>
// Ouvre chaque système audio partagé de Windows en silence. Aucun son n'est joué ni enregistré.
#include "Session.h"

namespace
{
    struct Probe  : public juce::AudioIODeviceCallback
    {
        void audioDeviceIOCallbackWithContext (const float* const* in, int numIn, float* const* out, int numOut, int num,
                                               const juce::AudioIODeviceCallbackContext&) override
        {
            for (int i = 0; i < numOut; ++i)
                if (out[i] != nullptr)
                    juce::FloatVectorOperations::clear (out[i], num);

            for (int i = 0; i < numIn; ++i)
                if (in[i] != nullptr)
                    signal = signal || juce::FloatVectorOperations::findMaximum (in[i], num) > 0.0f;

            ++calls;
            samples += num;
        }

        void audioDeviceAboutToStart (juce::AudioIODevice*) override {}
        void audioDeviceStopped() override {}

        std::atomic<int> calls { 0 };
        std::atomic<juce::int64> samples { 0 };
        std::atomic<bool> signal { false };
    };
}

int runAudioCheck (const juce::File& folder)
{
    folder.createDirectory();
    const auto file = folder.getChildFile ("diagnostic-audio.txt");
    file.replaceWithText ({});
    auto log = [&] (const juce::String& s) { file.appendText (s + "\n"); };
    bool anyWorks = false;

    juce::AudioDeviceManager list;
    juce::StringArray types;

    for (auto t : list.getAvailableDeviceTypes())
        if (! t->getTypeName().contains ("Exclusive") && t->getTypeName() != "ASIO")
            types.add (t->getTypeName());

    for (auto& type : types)
    {
        for (const int channels : { 2, 512 })
        {
            juce::AudioDeviceManager manager;
            const auto error = manager.initialise (channels, channels, nullptr, true);
            manager.setCurrentAudioDeviceType (type, true);

            log ("== " + type + (channels == 2 ? " (2 voies)" : " (toutes les voies)"));

            auto device = manager.getCurrentAudioDevice();

            if (error.isNotEmpty() || device == nullptr)
            {
                log ("   erreur : " + (error.isNotEmpty() ? error : juce::String ("aucun appareil")));
                continue;
            }

            const auto setup = manager.getAudioDeviceSetup();
            log ("   systeme : " + manager.getCurrentAudioDeviceType() + " | sortie : " + setup.outputDeviceName + " | entree : " + setup.inputDeviceName);
            log ("   " + juce::String (setup.sampleRate) + " Hz, tampon " + juce::String (setup.bufferSize)
                   + ", voies " + juce::String (device->getActiveInputChannels().countNumberOfSetBits()) + " / "
                   + juce::String (device->getActiveOutputChannels().countNumberOfSetBits()) + ", latence " + juce::String (device->getInputLatencyInSamples()) + " + " + juce::String (device->getOutputLatencyInSamples()));

            Probe probe;
            manager.addAudioCallback (&probe);
            const auto start = juce::Time::getMillisecondCounterHiRes();
            juce::MessageManager::getInstance()->runDispatchLoopUntil (1500);
            const auto seconds = (juce::Time::getMillisecondCounterHiRes() - start) / 1000.0;
            const auto speed = (double) probe.samples / juce::jmax (1.0, setup.sampleRate) / seconds;
            manager.removeAudioCallback (&probe);

            const bool ok = speed > 0.8 && speed < 1.3;
            anyWorks = anyWorks || ok;
            log ("   " + juce::String (probe.calls) + " appels, vitesse " + juce::String (speed, 2) + "x, signal micro : "
                   + (probe.signal ? "oui" : "non") + (ok ? "  -> OK" : "  -> PROBLEME"));
        }
    }

    {
        log ("== Moteur du studio, reglages enregistres");
        te::Engine engine ("Posavoix", std::make_unique<te::UIBehaviour>(), std::make_unique<StudioBehaviour>());
        openSoundCard (engine);
        auto& manager = engine.getDeviceManager().deviceManager;

        if (auto xml = manager.createStateXml())
            log (xml->toString (juce::XmlElement::TextFormat().withoutHeader().singleLine()));

        if (auto device = manager.getCurrentAudioDevice())
        {
            Probe probe;
            manager.addAudioCallback (&probe);
            juce::MessageManager::getInstance()->runDispatchLoopUntil (1500);
            manager.removeAudioCallback (&probe);
            anyWorks = probe.calls > 20;
            log ("   " + device->getName() + ", voies " + juce::String (device->getActiveInputChannels().countNumberOfSetBits()) + " / "
                   + juce::String (device->getActiveOutputChannels().countNumberOfSetBits()) + ", " + juce::String (probe.calls)
                   + " appels, vitesse " + juce::String ((double) probe.samples / device->getCurrentSampleRate() / 1.5, 2) + "x");

            // Lecture de plusieurs pistes avec tous les effets chacune, volume général à zéro.
            const auto project = folder.getNonexistentChildFile ("projet", {}, false);
            project.createDirectory();
            const auto sound = project.getChildFile ("bruit.wav");
            {
                juce::Random random;
                juce::AudioBuffer<float> noise (1, 48000 * 8);

                for (int i = 0; i < noise.getNumSamples(); ++i)
                    noise.setSample (0, i, random.nextFloat() * 0.2f - 0.1f);

                std::unique_ptr<juce::AudioFormatWriter> writer (juce::WavAudioFormat().createWriterFor (sound.createOutputStream().release(), 48000.0, 1, 16, {}, 0));
                writer->writeFromAudioSampleBuffer (noise, 0, noise.getNumSamples());
            }

            Session session (engine);
            session.createProject (project, "Effets");
            session.edit->getMasterVolumePlugin()->setVolumeDb (-100.0f);

            for (const int wanted : { 2, 8 })
            {
                while (session.getTracks().size() < wanted)
                    session.addTrack();

                for (auto track : session.getTracks())
                {
                    if (track->getClips().isEmpty())
                        session.insertClip (*track, sound, "bruit", {});

                    if (Session::getEffects (*track).isEmpty())
                        for (auto& type : getEffectTypes())
                            session.addEffect (*track, type.type);
                }

                session.returnToStart();
                juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
                const auto xrunsBefore = juce::jmax (0, device->getXRunCount());
                session.togglePlay();
                juce::MessageManager::getInstance()->runDispatchLoopUntil (1000);
                const auto from = session.edit->getTransport().getPosition().inSeconds(), began = juce::Time::getMillisecondCounterHiRes();
                juce::MessageManager::getInstance()->runDispatchLoopUntil (4000);
                const auto speed = (session.edit->getTransport().getPosition().inSeconds() - from) * 1000.0 / (juce::Time::getMillisecondCounterHiRes() - began);
                log ("   " + juce::String (wanted) + " pistes avec " + juce::String ((int) getEffectTypes().size()) + " effets chacune : lecture " + juce::String (speed, 2) + "x, charge audio "
                       + juce::String (manager.getCpuUsage() * 100.0, 1) + " %, coupures " + juce::String (juce::jmax (0, device->getXRunCount()) - xrunsBefore)
                       + (std::abs (speed - 1.0) < 0.05 ? "  -> OK" : "  -> PROBLEME"));
                session.togglePlay();
            }

            session.close();
        }
    }

    return anyWorks ? 0 : 1;
}
