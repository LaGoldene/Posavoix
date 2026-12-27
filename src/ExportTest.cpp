// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
//
// Test automatique : Posavoix.exe --selftest-export <dossier>
// Annuler, manquer de place ou tomber sur un fichier occupé ne doit jamais coûter l'ancien fichier. Et le musicien est prévenu avant une mauvaise surprise.
#include "SafeFile.h"
#include "TestTools.h"

using namespace test;

int runExportTest (const juce::File& folder)
{
    using Kind = Session::ExportLevel::Kind;
    using Choice = Session::ExportChoice;
    folder.deleteRecursively();
    folder.createDirectory();
    Report report (folder.getChildFile ("resultats.txt"));

    {
        SimulatedStudio studio (folder);
        Session session (studio.engine);
        const auto temporary = studio.engine.getTemporaryFileManager().getTempDirectory();
        const auto output = folder.getChildFile ("sortie");
        output.createDirectory();

        juce::AudioBuffer<float> tone (2, (int) (20.0 * rate));

        for (int i = 0; i < tone.getNumSamples(); ++i)
            for (int ch = 0; ch < 2; ++ch)
                tone.setSample (ch, i, 0.5f * (float) std::sin (i * juce::MathConstants<double>::twoPi * (ch == 0 ? 220.0 : 330.0) / rate));

        writeWav (folder.getChildFile ("ton.wav"), tone);
        session.createProject (folder, "Export");
        auto beat = session.getTracks()[0], voice = session.getTracks()[1];

        for (auto t : { beat, voice })
        {
            juce::File copied;
            Session::copyAudioIntoFolder (folder.getChildFile ("ton.wav"), session.getAudioFolder(), copied);
            session.insertClip (*t, copied, "ton", {});
        }

        auto master = session.edit->getMasterVolumePlugin();
        master->setVolumeDb (0.0f);
        voice->setMute (true);
        pump (60);

        Session::ExportEnd end;
        const auto runExport = [&] (const juce::File& f, std::function<void()> meanwhile = {})
        {
            bool done = false;
            end = {};

            if (auto r = session.startExport (f, [&] (const Session::ExportEnd& e) { end = e; done = true; }); r.failed())
                return r;

            if (meanwhile)
                meanwhile();

            for (int i = 0; i < 1500 && ! done; ++i)
                pump (10);

            return done ? end.result : juce::Result::fail ("delai depasse");
        };

        const auto peakOf = [] (const juce::File& f) { const auto b = load (f); return b.getNumSamples() > 0 ? b.getMagnitude (0, b.getNumSamples()) : -1.0f; };
        const auto isClean = [&] { return temporary.getNumberOfChildFiles (juce::File::findFiles, "temp_export*") == 0 && output.getNumberOfChildFiles (juce::File::findFiles, "*en-cours*") == 0; };
        const juce::String oldText ("mon ancienne chanson");
        const auto isIntact = [&] (const juce::File& f) { return f.loadFileAsString() == oldText; };

        //======================================================================
        report.log ("-- 6. L'ancien fichier n'est remplace qu'a la fin");
        const auto song = output.getChildFile ("chanson.wav");
        song.replaceWithText (oldText);
        runExport (song, [&] { pump (20); session.cancelExport(); });
        report.check (end.cancelled && isIntact (song) && isClean(), "annuler au debut : l'ancien fichier est intact");

        for (auto from : { 0.4f, 0.88f, 0.901f })
        {
            runExport (song, [&] { for (int i = 0; i < 4000 && session.isExporting() && session.getExportProgress() < from; ++i) pump (1); session.cancelExport(); });
            report.check ((end.cancelled ? isIntact (song) : load (song).getNumSamples() > 0) && isClean(), "annuler a " + juce::String (from * 100.0f, 0) + " % : aucun fichier abime", end.cancelled ? "annule" : "deja fini");
            song.replaceWithText (oldText);
        }

        bool untouched = true;
        runExport (song, [&] { while (session.isExporting() && session.getExportProgress() < 0.9f) { untouched = untouched && isIntact (song); pump (5); } });
        const auto wav = load (song);
        report.check (untouched, "pendant l'export, l'ancien fichier est toujours la : un plantage ne l'efface pas");
        report.check (end.result.wasOk() && end.file == song && ! end.renamed && wav.getNumChannels() == 2 && std::abs (wav.getNumSamples() - tone.getNumSamples()) < 1000 && isClean(),
                      "l'export reussi le remplace", juce::String (wav.getNumSamples() / rate, 2) + " s, " + end.result.getErrorMessage());

        if (auto reader = std::unique_ptr<juce::AudioFormatReader> (juce::WavAudioFormat().createReaderFor (song.createInputStream().release(), true)))
            report.check (reader->bitsPerSample == 24 && reader->sampleRate == 44100.0 && ! reader->usesFloatingPointData, "WAV 24 bits, 44,1 kHz");

        float error = 0.0f;

        for (int i = 2000; i < juce::jmin (wav.getNumSamples(), tone.getNumSamples()) - 2000; ++i)
            error = juce::jmax (error, std::abs (wav.getSample (0, i) - tone.getSample (0, i)), std::abs (wav.getSample (1, i) - tone.getSample (1, i)));

        report.check (error < 0.001f, "le son est exactement celui du projet", juce::String (error, 6));

        song.replaceWithText (oldText);
        {
            juce::FileInputStream player (song);        // un lecteur de musique qui garde le fichier ouvert
            runExport (song);
            report.check (end.result.wasOk() && end.renamed && end.file != song && load (end.file).getNumSamples() > 0 && isIntact (song) && isClean(),
                          "ancien fichier ouvert ailleurs : la chanson est gardee a cote", end.file.getFileName());
        }
        {
            juce::FileOutputStream editor (song);       // un logiciel qui interdit d'y toucher
            const auto r = runExport (song);
            report.check (r.failed() && ! session.isExporting() && r.getErrorMessage().isNotEmpty(), "ancien fichier verrouille : dit avant de commencer", r.getErrorMessage());
        }
        report.check (isIntact (song), "et il n'a pas change");

        const auto inside = runExport (session.getAudioFolder().getChildFile ("ton.wav"));
        report.check (inside.failed() && load (session.getAudioFolder().getChildFile ("ton.wav")).getNumSamples() > 0, "refus d'ecrire par-dessus les sons du projet", inside.getErrorMessage());

        safefile::trial.freeSpace = 20 * 1024 * 1024;
        const auto full = runExport (song);
        safefile::trial.freeSpace = -1;
        report.check (full.failed() && isIntact (song) && isClean(), "disque presque plein : refuse avant de commencer", full.getErrorMessage());

        for (auto [space, what] : { std::pair ((juce::int64) 100000, "pendant le melange"), std::pair ((juce::int64) 3 * 1024 * 1024, "pendant l'ecriture du fichier") })
        {
            runExport (song, [space = space] { safefile::trial.writable = space; });
            safefile::trial.writable = -1;
            report.check (end.result.failed() && ! end.cancelled && isIntact (song) && isClean(), juce::String ("disque plein ") + what + " : dit, et l'ancien fichier est intact", end.result.getErrorMessage());
        }

        const auto lost = temporary.getChildFile ("temp_export_abc.wav");
        lost.replaceWithText ("reste d'un plantage");

        //======================================================================
        report.log ("-- 10. MP3");
        const auto mp3 = output.getChildFile ("chanson.mp3");
        mp3.replaceWithText (oldText);
        runExport (mp3, [&] { pump (20); session.cancelExport(); });
        report.check (end.cancelled && isIntact (mp3), "annuler un MP3 garde l'ancien");
        runExport (mp3);
        const auto decoded = load (mp3);
        int last = decoded.getNumSamples();

        while (last > 0 && std::abs (decoded.getSample (0, last - 1)) < 0.1f)
            --last;

        const auto sounding = (last - findFirstAbove (decoded, 0.1f)) / rate;
        report.check (end.result.wasOk() && decoded.getNumChannels() == 2 && std::abs (sounding - 20.0) < 0.02 && decoded.getNumSamples() / rate < 20.3 && std::abs (decoded.getMagnitude (0, 0, decoded.getNumSamples()) - 0.5f) < 0.02f && isClean() == false,
                      "export en MP3", juce::String (sounding, 3) + " s de son sur " + juce::String (decoded.getNumSamples() / rate, 2) + ", niveau " + juce::String (decoded.getMagnitude (0, 0, decoded.getNumSamples()), 3) + ", " + juce::String ((double) mp3.getSize() / 1024.0, 0) + " Ko, " + end.result.getErrorMessage());
        lost.deleteFile();
        report.check (isClean(), "aucun fichier provisoire ne reste");

        //======================================================================
        report.log ("-- 7. L'export previent");
        int asked = 0;
        Session::ExportLevel level;
        auto choice = Choice::adjust;
        session.onExportLevel = [&] (const Session::ExportLevel& l, auto answer) { ++asked; level = l; answer (choice); };

        runExport (song);
        report.check (asked == 0 && end.result.wasOk(), "un niveau normal ne pose pas de question");

        voice->setMute (false);         // deux fois le même son, et le volume général au maximum
        master->setVolumeDb (6.0f);
        pump (30);
        runExport (song);
        report.check (asked == 1 && level.kind == Kind::loud && std::abs (level.peakDb - 6.0f) < 0.2f && std::abs (peakOf (song) - 0.891f) < 0.005f, "trop fort : baisse juste ce qu'il faut",
                      juce::String (level.peakDb, 2) + " dB, puis " + juce::String (peakOf (song), 3));
        const auto fixedMix = load (song);
        const auto shape = std::abs (fixedMix.getSample (0, 50000) / 0.891f - tone.getSample (0, 50000) / 0.5f);
        report.check (shape < 0.01f, "sans aucun gresillement", juce::String (shape, 4));

        choice = Choice::keep;
        runExport (song);
        report.check (asked == 2 && peakOf (song) > 0.999f, "garder tel quel : le fichier sature, comme demande");

        choice = Choice::cancel;
        song.replaceWithText (oldText);
        runExport (song);
        report.check (asked == 3 && end.cancelled && isIntact (song) && isClean(), "annuler a la question garde l'ancien fichier");

        session.onExportLevel = [&] (auto&, auto) { ++asked; };       // la question reste sans réponse, puis on ferme
        runExport (song, [&] { for (int i = 0; i < 1000 && asked < 4; ++i) pump (10); session.cancelExport(); });
        report.check (end.cancelled && ! session.isExporting() && isIntact (song), "fermer pendant la question");
        session.onExportLevel = [&] (const Session::ExportLevel& l, auto answer) { ++asked; level = l; answer (choice); };

        choice = Choice::adjust;
        master->setVolumeDb (-40.0f);
        pump (30);
        runExport (song);
        report.check (level.kind == Kind::quiet && std::abs (peakOf (song) - 0.891f) < 0.005f, "volume general trop bas : remonte au bon niveau", juce::String (level.peakDb, 1) + " dB");

        master->setVolumeDb (-100.0f);
        pump (30);
        choice = Choice::cancel;
        runExport (song);
        report.check (level.kind == Kind::silent && end.cancelled, "volume general a zero : previent que tout est muet", juce::String (level.peakDb, 1) + " dB");
        master->setVolumeDb (0.0f);

        auto check = session.checkExport();
        report.check (! check.isEmpty && ! check.nothingHeard && check.hiddenBySolo.isEmpty() && check.muted.isEmpty(), "rien a signaler sur un projet normal");
        voice->setSolo (true);
        check = session.checkExport();
        report.check (check.solo == juce::StringArray ("Voix 1") && check.hiddenBySolo == juce::StringArray ("Beat"), "solo oublie : dit quelles pistes manqueraient");
        session.stopSolo();
        report.check (session.checkExport().hiddenBySolo.isEmpty() && ! voice->isSolo (false), "exporter toute la chanson enleve le solo");
        beat->setSolo (true);
        voice->setSolo (true);
        report.check (session.checkExport().hiddenBySolo.isEmpty(), "tout en solo : rien ne manque, pas de question");
        beat->setSolo (false);
        voice->setSolo (false);
        beat->setMute (true);
        report.check (session.checkExport().muted == juce::StringArray ("Beat") && ! session.checkExport().nothingHeard, "une piste coupee est signalee");
        voice->setMute (true);
        report.check (session.checkExport().nothingHeard, "tout est coupe : on n'entendrait rien");
        beat->setMute (false);
        voice->setMute (false);
        auto empty = session.addTrack ("Vide");
        empty->setSolo (true);
        report.check (session.checkExport().nothingHeard, "une piste vide en solo : on n'entendrait rien");
        empty->setSolo (false);
        session.onExportLevel = nullptr;
        session.save();
    }

    //==========================================================================
    {
        report.log ("-- Dans la fenetre");
        SimulatedStudio studio (folder);
        MainComponent main (studio.engine);
        auto& session = main.getSession();
        main.setBounds (0, 0, 1240, 760);
        main.addToDesktop (0);
        session.openProject (folder.getChildFile ("Export").getChildFile ("Export.studio"));
        session.edit->getMasterVolumePlugin()->setVolumeDb (6.0f);
        pump (200);

        const auto waitFor = [] (auto condition) { for (int i = 0; i < 1500 && ! condition(); ++i) pump (10); return condition(); };
        const auto window = [] { return dynamic_cast<juce::AlertWindow*> (juce::Component::getCurrentlyModalComponent()); };
        const auto target = folder.getChildFile ("fenetre.wav");
        main.exportTo (target, false);
        const bool shown = waitFor ([&] { return window() != nullptr; });
        report.check (shown && window()->getNumButtons() == 3, "trop fort : trois boutons");

        if (shown)
        {
            juce::PNGImageFormat().writeImageToStream (window()->createComponentSnapshot (window()->getLocalBounds()), *folder.getChildFile ("trop-fort.png").createOutputStream());
            window()->triggerButtonClick (window()->getButton (0)->getButtonText());
        }

        report.check (waitFor ([&] { return ! session.isExporting(); }) && waitFor ([] { return juce::Component::getCurrentlyModalComponent() == nullptr; }) && load (target).getNumSamples() > 0,
                      "un clic, et le fichier est cree");

        target.deleteFile();
        main.exportTo (target, false);
        pump (30);

        if (auto w = juce::Component::getCurrentlyModalComponent())
            w->exitModalState (0);          // la croix de la fenêtre

        report.check (waitFor ([&] { return ! session.isExporting(); }) && ! target.exists(), "fermer la fenetre avec la croix annule l'export");
        pump (100);
    }

    report.log (report.failures == 0 ? "TOUT EST BON" : juce::String (report.failures) + " ECHEC(S)");
    return report.failures;
}
