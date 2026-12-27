// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
//
// Test automatique : Posavoix.exe --selftest-import <dossier>
// Les fichiers M4A sont fabriqués par Windows lui-même, comme ceux d'un téléphone ou d'un logiciel de montage.
#include "SafeFile.h"
#include "TestTools.h"

#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl/client.h>

#pragma comment (lib, "mfplat.lib")
#pragma comment (lib, "mfreadwrite.lib")
#pragma comment (lib, "mfuuid.lib")

using namespace test;
using Microsoft::WRL::ComPtr;

namespace
{
    /** Écrit un vrai fichier M4A (AAC, 192 kbps) avec l'encodeur de Windows. */
    bool writeM4a (const juce::File& f, const juce::AudioBuffer<float>& b)
    {
        f.deleteFile();
        const auto channels = (UINT32) b.getNumChannels();
        constexpr auto sampleRate = (UINT32) rate;
        ComPtr<IMFSinkWriter> writer;
        ComPtr<IMFMediaType> out, in;
        DWORD stream = 0;

        if (FAILED (MFCreateSinkWriterFromURL (f.getFullPathName().toWideCharPointer(), nullptr, nullptr, &writer)))
            return false;

        MFCreateMediaType (&out);
        MFCreateMediaType (&in);

        for (auto t : { out.Get(), in.Get() })
        {
            t->SetGUID (MF_MT_MAJOR_TYPE, MFMediaType_Audio);
            t->SetUINT32 (MF_MT_AUDIO_SAMPLES_PER_SECOND, sampleRate);
            t->SetUINT32 (MF_MT_AUDIO_NUM_CHANNELS, channels);
            t->SetUINT32 (MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
        }

        out->SetGUID (MF_MT_SUBTYPE, MFAudioFormat_AAC);
        out->SetUINT32 (MF_MT_AUDIO_AVG_BYTES_PER_SECOND, 24000);
        in->SetGUID (MF_MT_SUBTYPE, MFAudioFormat_PCM);
        in->SetUINT32 (MF_MT_AUDIO_BLOCK_ALIGNMENT, channels * 2);
        in->SetUINT32 (MF_MT_AUDIO_AVG_BYTES_PER_SECOND, sampleRate * channels * 2);

        if (FAILED (writer->AddStream (out.Get(), &stream)) || FAILED (writer->SetInputMediaType (stream, in.Get(), nullptr)) || FAILED (writer->BeginWriting()))
            return false;

        for (int p = 0; p < b.getNumSamples(); p += (int) sampleRate)
        {
            const auto n = juce::jmin ((int) sampleRate, b.getNumSamples() - p);
            ComPtr<IMFMediaBuffer> memory;
            ComPtr<IMFSample> sample;
            BYTE* data = nullptr;
            const auto size = (DWORD) n * channels * 2;
            MFCreateMemoryBuffer (size, &memory);
            memory->Lock (&data, nullptr, nullptr);

            for (int i = 0; i < n; ++i)
                for (int ch = 0; ch < (int) channels; ++ch)
                    reinterpret_cast<juce::int16*> (data)[i * (int) channels + ch] = (juce::int16) juce::roundToInt (32767.0f * juce::jlimit (-1.0f, 1.0f, b.getSample (ch, p + i)));

            memory->Unlock();
            memory->SetCurrentLength (size);
            MFCreateSample (&sample);
            sample->AddBuffer (memory.Get());
            sample->SetSampleTime ((LONGLONG) (p * 1.0e7 / rate));
            sample->SetSampleDuration ((LONGLONG) (n * 1.0e7 / rate));

            if (FAILED (writer->WriteSample (stream, sample.Get())))
                return false;
        }

        return SUCCEEDED (writer->Finalize());
    }

    /** L'instant du premier « clac », en échantillons. */
    int findFirstClick (const juce::AudioBuffer<float>& b)
    {
        for (int i = 0; i < b.getNumSamples(); ++i)
            if (std::abs (b.getSample (0, i)) > 0.3f)
                return i;

        return -1;
    }
}

int runImportTest (const juce::File& folder)
{
    folder.deleteRecursively();
    folder.createDirectory();
    Report report (folder.getChildFile ("resultats.txt"));
    const bool started = SUCCEEDED (MFStartup (MF_VERSION));
    const auto clicks = makeClicks (8);

    {
        report.log ("-- M4A");
        SimulatedStudio studio (folder);
        MainComponent main (studio.engine);
        main.setBounds (0, 0, 1240, 760);
        auto& session = main.getSession();
        session.createProject (folder, "Import");
        pump (300);

        const auto import = [&] (const juce::File& f, te::AudioTrack* track, double start = 0.0)
        {
            const auto count = [&] { int n = 0; for (auto t : session.getTracks()) n += t->getClips().size(); return n; };
            const auto before = count();
            main.importFiles ({ f }, track, te::TimePosition::fromSeconds (start));

            for (int i = 0; i < 1500 && count() == before; ++i)
                pump (10);

            pump (60);
            return count() > before;
        };

        const auto m4a = folder.getChildFile (U ("Mémo vocal 🎤 #1.m4a"));
        report.check (started && writeM4a (m4a, clicks), "un vrai M4A est fabrique", juce::File::descriptionOfSizeInBytes (m4a.getSize()));
        report.check (Session::canImport (m4a) && Session::canImport (folder.getChildFile ("a.AAC")) && Session::canImport (folder.getChildFile ("a.mp4")) && ! Session::canImport (folder.getChildFile ("a.txt"))
                        && Session::getImportWildcard().startsWith ("*.wav;*.mp3;") && Session::getImportWildcard().contains (";*.m4a;"), "le M4A est propose et accepte par glisser-deposer");

        auto beat = session.getTracks()[0];
        report.check (import (m4a, beat), "le M4A arrive sur la piste");

        if (auto wave = dynamic_cast<te::WaveAudioClip*> (beat->getClips().getFirst()))
        {
            const auto file = wave->getCurrentSourceFile();
            const auto sound = load (file);
            const auto first = findFirstClick (sound), expected = findFirstClick (clicks);
            report.check (file.hasFileExtension ("wav") && file.isAChildOf (session.getAudioFolder()), "converti en WAV dans le projet", file.getFileName());
            report.check (std::abs (first - expected) <= 44, "sans le petit retard des M4A : la voix reste en face du beat", juce::String (first - expected) + " echantillons");
            report.check (std::abs (sound.getNumSamples() - clicks.getNumSamples()) < 2100, "bonne duree", juce::String (sound.getNumSamples() / rate, 3) + " s");
        }

        const auto disguised = folder.getChildFile ("telephone.mp3");
        m4a.copyFileTo (disguised);
        const auto passed = import (disguised, session.getTracks()[1]);
        auto same = passed ? dynamic_cast<te::WaveAudioClip*> (session.getTracks()[1]->getClips().getFirst()) : nullptr;
        report.check (same != nullptr && findFirstClick (load (same->getCurrentSourceFile())) == findFirstClick (clicks), "un M4A renomme en .mp3 passe quand meme");

        //======================================================================
        report.log ("-- Fichiers qui ne vont pas");
        const auto countFiles = [&] { return session.getAudioFolder().findChildFiles (juce::File::findFiles, false).size(); };
        const auto before = countFiles();

        const auto refuse = [&] (const juce::File& f, const juce::String& what)
        {
            juce::File copied;
            const auto r = Session::copyAudioIntoFolder (f, session.getAudioFolder(), copied);
            report.check (r.failed() && r.getErrorMessage().contains (f.getFileName()) && countFiles() == before, what, r.getErrorMessage());
        };

        const auto text = folder.getChildFile ("texte.m4a"), cut = folder.getChildFile ("coupe.m4a"), empty = folder.getChildFile ("vide.m4a"), locked = folder.getChildFile ("occupe.m4a");
        text.replaceWithText ("ceci n'est pas un son");
        empty.create();
        refuse (text, "un texte deguise en M4A");
        refuse (empty, "un M4A vide");
        refuse (folder.getChildFile ("absent.m4a"), "un fichier disparu");

        juce::MemoryBlock whole;
        m4a.loadFileAsData (whole);
        cut.replaceWithData (whole.getData(), whole.getSize() / 3);
        refuse (cut, "un telechargement coupe au tiers");

        m4a.copyFileTo (locked);
        const auto handle = CreateFileW (locked.getFullPathName().toWideCharPointer(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        refuse (locked, "un fichier tenu par un autre logiciel");
        CloseHandle (handle);

        juce::File copied;
        int calls = 0;
        report.check (Session::copyAudioIntoFolder (m4a, session.getAudioFolder(), copied, [&] (float) { return ++calls < 3; }).failed() && countFiles() == before, "arrete en route : il ne reste rien");


        //======================================================================
        report.log ("-- Un import au mauvais moment");
        session.save();
        const auto projectFile = session.getProjectFile();
        const auto longBeat = folder.getChildFile ("long.wav");
        writeWav (longBeat, makeClicks (150));
        const auto flac = folder.getChildFile ("long.flac");
        {
            juce::FlacAudioFormat format;
            auto stream = flac.createOutputStream();
            std::unique_ptr<juce::AudioFormatWriter> w (format.createWriterFor (stream.release(), rate, 1, 24, {}, 0));
            w->writeFromAudioSampleBuffer (makeClicks (150), 0, 150 * (int) rate);
        }

        safefile::trial.freeSpace = 1000;
        const auto numFiles = countFiles();
        const auto full = Session::copyAudioIntoFolder (flac, session.getAudioFolder(), copied);
        safefile::trial.freeSpace = -1;
        report.check (full.failed() && countFiles() == numFiles, "disque plein : il ne reste rien", full.getErrorMessage());

        // Un son qui arrive pendant une prise attend sa fin.
        session.refreshInputs();
        pump (100);
        auto voice = session.addTrack ("Voix");
        session.setArmed (*voice, true);
        studio.run (0.1);
        const auto tracks = session.getTracks().size();
        main.importFiles ({ flac }, nullptr, {});
        report.check (session.toggleRecord().wasOk(), "enregistrer pendant qu'un import tourne");

        for (int i = 0; i < 30; ++i)
        {
            studio.run (0.15);
            pump (100);
        }

        report.check (session.isRecording() && session.getTracks().size() == tracks, "le son attend la fin de la prise");
        session.toggleRecord();

        for (int i = 0; i < 300 && session.getTracks().size() == tracks; ++i)
            pump (20);

        report.check (session.getTracks().size() == tracks + 1 && voice->getClips().size() == 1 && voice->getClips().getFirst()->getPosition().getLength().inSeconds() > 3.5,
                      "puis il arrive, et la prise est entiere", voice->getClips().isEmpty() ? juce::String ("pas de prise") : juce::String (voice->getClips().getFirst()->getPosition().getLength().inSeconds(), 2) + " s");

        // Fermer pendant un import : on attend qu'il arrive.
        session.save();
        const auto clipsBefore = [&] { int n = 0; for (auto t : session.getTracks()) n += t->getClips().size(); return n; };
        const auto numClips = clipsBefore();
        bool closed = false;
        int clipsWhenClosing = 0;
        main.importFiles ({ flac }, nullptr, {});
        main.confirmThen ([&] { clipsWhenClosing = clipsBefore(); closed = true; });
        report.check (! closed, "fermer pendant un import : ca attend");

        for (int i = 0; i < 500 && juce::ModalComponentManager::getInstance()->getNumModalComponents() == 0; ++i)
            pump (20);

        report.check (clipsBefore() == numClips + 1 && juce::ModalComponentManager::getInstance()->getNumModalComponents() == 1, "le son est la, puis Posavoix demande s'il faut enregistrer",
                      juce::String (numClips) + " puis " + juce::String (clipsBefore()) + ", " + juce::String (juce::ModalComponentManager::getInstance()->getNumModalComponents()) + " fenetre, modifie " + juce::String ((int) session.hasUnsavedChanges()));
        juce::ModalComponentManager::getInstance()->getModalComponent (0)->exitModalState (1);
        pump (300);
        report.check (closed && clipsWhenClosing == numClips + 1, "et enfin il ferme");
        const auto left = session.getAudioFolder().getChildFile ("~posavoix-" + juce::Uuid().toString() + ".tmp"), theirs = session.getAudioFolder().getChildFile ("~posavoix-notes.tmp");
        left.replaceWithText ("reste d'un plantage");
        theirs.replaceWithText ("autre chose");
        session.openProject (projectFile);
        pump (300);
        report.check (! left.exists() && theirs.exists(), "le reste d'un import coupe par un plantage est nettoye, rien d'autre");
        report.check (clipsBefore() == numClips + 1 && session.edit != nullptr, "tout est dans le projet a la reouverture", juce::String (clipsBefore()));
    }

    MFShutdown();
    report.log (report.failures == 0 ? "TOUT EST BON" : juce::String (report.failures) + " ECHEC(S)");
    return report.failures;
}
