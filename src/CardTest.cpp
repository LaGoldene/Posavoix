// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
//
// Test avec la vraie carte son de l'ordinateur : Posavoix.exe --selftest-carte <dossier>
// Il enregistre quelques secondes de micro dans son dossier, puis change ou retire l'appareil en pleine prise. Rien n'est joué dans le casque.
#include "MainComponent.h"
#include "TestTools.h"

using namespace test;

int runCardTest (const juce::File& folder)
{
    folder.deleteRecursively();
    folder.createDirectory();
    Report report (folder.getChildFile ("resultats.txt"));

    te::Engine engine (std::make_unique<TestStorage> (folder), std::make_unique<StudioUI>(), std::make_unique<StudioBehaviour>());
    openSoundCard (engine);
    auto& devices = engine.getDeviceManager().deviceManager;
    const auto describe = [&]
    {
        const auto d = devices.getCurrentAudioDevice();
        const auto s = devices.getAudioDeviceSetup();
        return d == nullptr ? juce::String ("aucun appareil")
                            : d->getTypeName() + ", sortie " + s.outputDeviceName + ", micro " + s.inputDeviceName + ", " + juce::String (d->getCurrentSampleRate(), 0) + " Hz";
    };

    report.check (devices.getCurrentAudioDevice() != nullptr, "la vraie carte son s'ouvre", describe());

    if (devices.getCurrentAudioDevice() == nullptr)
        return report.failures;

    MainComponent main (engine);
    main.setBounds (0, 0, 1240, 760);
    auto& session = main.getSession();
    session.createProject (folder, "Carte");
    pump (500);

    std::vector<Session::TakeEnd> interrupted;
    const auto original = session.onTakeInterrupted;
    session.onTakeInterrupted = [&] (const Session::TakeEnd& e) { interrupted.push_back (e); original (e); };
    int number = 0;

    /** Une prise sur une piste neuve. during est appelé au bout de seconds : s'il existe, c'est lui qui doit arrêter la prise. */
    const auto record = [&] (const juce::String& what, double seconds, std::function<void()> during)
    {
        interrupted.clear();
        session.returnToStart();
        auto track = session.addTrack();
        pump (300);
        session.setArmed (*track, true);        // sinon la piste déjà armée garde la main, comme dans l'application
        pump (100);
        auto r = session.armForRecording (track);
        pump (300);

        if (r.wasOk())
            r = session.toggleRecord();

        pump ((int) (seconds * 1000.0));
        const bool was = session.isRecording();

        if (during)
        {
            during();
            pump (3500);
            report.check (was && ! session.isRecording() && interrupted.size() == 1, what + " : la prise s'arrete et le studio le dit",
                          interrupted.empty() ? "aucun message, " + r.getErrorMessage() : interrupted[0].explain().replace ("\n", " "));
        }
        else
        {
            session.toggleRecord();
            pump (300);
            report.check (was && interrupted.empty(), what + " : enregistre normalement", r.getErrorMessage());
        }

        const auto length = track->getClips().isEmpty() ? 0.0 : track->getClips()[0]->getPosition().getLength().inSeconds();
        const auto file = track->getClips().isEmpty() ? 0.0 : te::AudioFile (engine, dynamic_cast<te::WaveAudioClip&> (*track->getClips()[0]).getCurrentSourceFile()).getLength();
        report.check (track->getClips().size() == 1 && length > seconds - 0.6 && file > seconds - 0.6, what + " : la prise est gardee",
                      juce::String (length, 2) + " s sur " + juce::String (seconds, 1));
        juce::ModalComponentManager::getInstance()->cancelAllModalComponents();
        pump (300);
        ++number;
    };

    record ("sans rien toucher", 2.5, nullptr);

    // Le premier geste d'un débutant : R, sans avoir armé de piste. La piste est armée et la prise part dans la même seconde, avec un décompte.
    for (auto from : { 0.0, 6.0 })
    {
        interrupted.clear();
        session.setCountIn (true);
        auto track = session.addTrack();

        if (auto old = session.getArmedTrack())
            session.setArmed (*old, false);

        pump (300);
        session.edit->getTransport().setPosition (te::TimePosition::fromSeconds (from));
        pump (300);

        if (auto r = session.armForRecording (track); r.wasOk())
            session.toggleRecord();

        pump (600);
        const auto live = rescue::read (rescue::getLiveFile (session.getProjectFile()));
        const auto running = live != nullptr ? rescue::takeOut (*live) : std::vector<rescue::RunningTake>();
        pump (3400);        // deux secondes de décompte à 120, puis deux secondes de prise
        session.toggleRecord();
        pump (300);
        auto clip = track->getClips().getFirst();
        const auto where = "depart a " + juce::String (from, 0) + " s";
        report.check (clip != nullptr && std::abs (clip->getPosition().getStart().inSeconds() - from) < 0.002 && std::abs (clip->getPosition().getLength().inSeconds() - 2.0) < 0.35 && interrupted.empty(),
                      "piste armee au dernier moment, avec decompte, " + where, clip == nullptr ? juce::String ("aucune prise") : "commence a " + juce::String (clip->getPosition().getStart().inSeconds(), 3) + ", dure " + juce::String (clip->getPosition().getLength().inSeconds(), 2));
        const auto file = clip == nullptr ? juce::File() : dynamic_cast<te::WaveAudioClip&> (*clip).getCurrentSourceFile();
        report.check (running.size() == 1 && std::abs (running[0].start - from) < 0.002 && running[0].file.endsWith (file.getFileName()), "et en cas de plantage, elle serait remise au bon endroit",
                      running.empty() ? juce::String ("rien") : running[0].file + " a " + juce::String (running[0].start, 3));
        number += track->getClips().size();
        juce::ModalComponentManager::getInstance()->cancelAllModalComponents();

        // Changer d'avis pendant le décompte.
        auto other = session.addTrack();
        const auto files = session.getAudioFolder().getNumberOfChildFiles (juce::File::findFiles);
        session.setArmed (*track, false);
        pump (300);
        session.edit->getTransport().setPosition (te::TimePosition::fromSeconds (from));
        session.armForRecording (other);
        session.toggleRecord();
        pump (1200);
        session.toggleRecord();
        pump (300);
        report.check (other->getClips().isEmpty() && interrupted.empty() && session.getAudioFolder().getNumberOfChildFiles (juce::File::findFiles) == files, "arreter pendant le decompte ne laisse rien, " + where,
                      juce::String (other->getClips().size()) + " clip(s)");
        juce::ModalComponentManager::getInstance()->cancelAllModalComponents();
        session.setCountIn (false);
    }
    // R pendant que la musique joue, toujours sans piste armée.
    {
        interrupted.clear();
        auto track = session.addTrack();

        if (auto old = session.getArmedTrack())
            session.setArmed (*old, false);

        pump (300);
        session.edit->getTransport().setPosition (te::TimePosition::fromSeconds (2.0));
        session.togglePlay();
        pump (1000);
        const auto from = session.edit->getTransport().getPosition().inSeconds();
        session.armForRecording (track);
        session.toggleRecord();
        pump (700);
        const auto live = rescue::read (rescue::getLiveFile (session.getProjectFile()));
        const auto running = live != nullptr ? rescue::takeOut (*live) : std::vector<rescue::RunningTake>();
        pump (1300);
        session.toggleRecord();
        pump (300);
        auto clip = track->getClips().getFirst();
        const auto start = clip == nullptr ? -1.0 : clip->getPosition().getStart().inSeconds();
        report.check (track->getClips().size() == 1 && start > from - 0.002 && start < from + 0.5 && clip->getPosition().getLength().inSeconds() > 1.7 && interrupted.empty(), "enregistrer pendant la lecture : une seule prise, au bon endroit",
                      juce::String (track->getClips().size()) + " clip(s), demande a " + juce::String (from, 3) + ", commence a " + juce::String (start, 3));
        report.check (clip != nullptr && running.size() == 1 && std::abs (running[0].start - start) < 0.01 && running[0].file.endsWith (dynamic_cast<te::WaveAudioClip&> (*clip).getCurrentSourceFile().getFileName()),
                      "et en cas de plantage, elle serait remise au bon endroit", running.empty() ? juce::String ("rien") : running[0].file + " a " + juce::String (running[0].start, 3));
        number += track->getClips().size();
        juce::ModalComponentManager::getInstance()->cancelAllModalComponents();
    }

    const auto normal = devices.getAudioDeviceSetup();

    // Windows passe sur un autre casque.
    auto other = normal;

    for (auto& name : devices.getCurrentDeviceTypeObject()->getDeviceNames (false))
        if (name != normal.outputDeviceName && other.outputDeviceName == normal.outputDeviceName)
            other.outputDeviceName = name;

    if (other.outputDeviceName != normal.outputDeviceName)
    {
        record ("autre casque", 3.0, [&] { report.log ("   " + devices.setAudioDeviceSetup (other, false)); });
        report.log ("   " + describe());
        devices.setAudioDeviceSetup (normal, false);
        pump (800);
        record ("casque remis", 2.0, nullptr);
    }

    // Le micro est débranché, le casque reste.
    record ("micro debranche", 3.0, [&]
    {
        auto s = normal;
        s.inputDeviceName = {};
        devices.setAudioDeviceSetup (s, false);
    });

    devices.setAudioDeviceSetup (normal, false);
    pump (800);
    record ("micro rebranche", 2.0, nullptr);

    // Tout l'appareil disparaît.
    record ("casque debranche", 3.0, [&] { devices.closeAudioDevice(); });
    report.log ("   " + describe());
    devices.setAudioDeviceSetup (normal, false);
    pump (800);
    record ("casque rebranche", 2.0, nullptr);
    report.log ("   " + describe());

    // Tout ce qui précède se retrouve à la réouverture.
    session.save();
    session.openProject (session.getProjectFile());
    pump (300);
    int takes = 0;

    for (auto t : session.getTracks())
        takes += t->getClips().size();

    report.check (takes == number, "toutes les prises sont la a la reouverture", juce::String (takes) + " sur " + juce::String (number));
    report.log (report.failures == 0 ? "TOUT EST BON" : juce::String (report.failures) + " ECHEC(S)");
    return report.failures;
}
