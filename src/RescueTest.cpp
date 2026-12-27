// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
//
// Test automatique : Posavoix.exe --selftest-secours <dossier>
// On provoque les ennuis (casque débranché, disque plein, plantage, fichier abîmé) et on vérifie que rien n'est perdu.
#include "TestTools.h"

using namespace test;

namespace
{
    juce::AudioBuffer<float> makeTone (double seconds, float level = 0.4f)
    {
        juce::AudioBuffer<float> b (1, juce::roundToInt (seconds * rate));

        for (int i = 0; i < b.getNumSamples(); ++i)
            b.setSample (0, i, level * (float) std::sin (i * juce::MathConstants<double>::twoPi * 220.0 / rate));

        return b;
    }

    int countOverlaps (te::AudioTrack& t)
    {
        int n = 0;

        for (auto a : t.getClips())
            for (auto b : t.getClips())
                n += a != b && a->getEditTimeRange().reduced (te::TimeDuration::fromSeconds (0.001)).overlaps (b->getEditTimeRange()) ? 1 : 0;

        return n;
    }

    /** Toute la voix d'une piste, en secondes. */
    double getTakeSeconds (const te::AudioTrack& t)
    {
        double total = 0.0;

        for (auto c : t.getClips())
            if (Session::isTake (*c))
                total += c->getPosition().getLength().inSeconds();

        return total;
    }

    juce::String seconds (double s)     { return juce::String (s, 2) + " s"; }

    /** Une copie du dossier du projet pendant que le studio tourne : exactement ce qu'un plantage laisserait sur le disque. */
    juce::File crashNow (Session& s, const juce::File& folder)
    {
        const auto copy = folder.getNonexistentChildFile ("plantage", {}, false);
        copy.createDirectory();

        // copyDirectoryTo échoue sur un fichier en cours d'écriture : on lit ce qu'on peut, comme Windows après un arrêt.
        for (auto& f : s.getProjectFile().getParentDirectory().findChildFiles (juce::File::findFiles, true))
        {
            const auto target = copy.getChildFile (f.getRelativePathFrom (s.getProjectFile().getParentDirectory()));
            target.getParentDirectory().createDirectory();
            juce::MemoryBlock content;
            f.loadFileAsData (content);
            target.replaceWithData (content.getData(), content.getSize());
            target.setLastModificationTime (f.getLastModificationTime());
        }

        return copy.getChildFile (s.getProjectFile().getFileName());
    }
}

int runRescueTest (const juce::File& folder)
{
    folder.deleteRecursively();
    folder.createDirectory();
    Report report (folder.getChildFile ("resultats.txt"));

    {
        SimulatedStudio studio (folder);
        auto& engine = studio.engine;
        Session session (engine);
        auto run = [&] (double s) { studio.run (s); };

        juce::StringArray chosen;
        std::vector<Session::TakeEnd> interrupted;
        std::vector<Session::TakeSummary> saved;
        juce::Array<bool> silences;
        juce::StringArray autoSaveErrors;
        session.onRecordTrackChosen = [&] (te::AudioTrack& t, te::AudioTrack* old) { chosen.add (t.getName() + "<" + (old != nullptr ? old->getName() : juce::String())); };
        session.onTakeInterrupted = [&] (const Session::TakeEnd& e) { interrupted.push_back (e); };
        session.onTakeSaved = [&] (const Session::TakeSummary& s) { saved.push_back (s); };
        session.onSilentMicrophone = [&] (bool s) { silences.add (s); };
        session.onAutoSaveFailed = [&] (juce::String s) { autoSaveErrors.add (s); };

        const auto beatFile = folder.getChildFile ("mon beat.wav"), hitFile = folder.getChildFile ("coup.wav");
        writeWav (beatFile, makeTone (14.0));
        writeWav (hitFile, makeTone (0.6));

        auto import = [&] (te::AudioTrack& track, const juce::File& f, double start, bool mark = true)
        {
            juce::File copied;
            Session::copyAudioIntoFolder (f, session.getAudioFolder(), copied);
            auto clip = session.insertClip (track, copied, f.getFileNameWithoutExtension(), te::TimePosition::fromSeconds (start));

            if (mark)
                Session::markAsImported (*clip);
        };

        auto record = [&] (te::AudioTrack* selected, double from, double length)
        {
            session.edit->getTransport().setPosition (te::TimePosition::fromSeconds (from));
            run (0.1);
            auto r = session.armForRecording (selected);
            run (0.1);      // la vraie carte son tourne toujours, la carte simulée seulement ici

            if (r.wasOk())
                r = session.toggleRecord();

            run (length);

            if (session.isRecording())
                r = session.toggleRecord();

            pump (150);
            return r;
        };

        //======================================================================
        report.log (U ("-- 1. La voix n'écrase jamais le beat"));
        session.createProject (folder, "Beat");
        auto beat = session.getTracks()[0], voice = session.getTracks()[1];
        import (*beat, beatFile, 0.0);
        session.edit->getUndoManager().clearUndoHistory();
        report.check (record (beat, 2.0, 1.5).wasOk() && beat->getClips().size() == 1 && std::abs (beat->getClips()[0]->getPosition().getLength().inSeconds() - 14.0) < 0.01,
                      "piste du beat choisie : le beat reste entier");
        report.check (getTakeSeconds (*voice) > 1.3 && session.isArmed (*voice), "la voix est sur Voix 1", seconds (getTakeSeconds (*voice)));
        report.check (chosen.size() == 1 && chosen[0] == "Voix 1<Beat", "le studio dit pourquoi", chosen.joinIntoString (" | "));
        session.undo();
        pump (50);
        report.check (voice->getClips().isEmpty() && beat->getClips().size() == 1, "Ctrl+Z enleve la prise, pas le beat");

        chosen.clear();
        session.setArmed (*beat, true);
        report.check (record (nullptr, 0.0, 1.0).wasOk() && beat->getClips().size() == 1 && getTakeSeconds (*voice) > 0.8, "beat arme expres : protege aussi", chosen.joinIntoString (" | "));

        session.setArmed (*voice, true);
        chosen.clear();
        report.check (record (nullptr, 0.0, 1.0).wasOk() && voice->getClips().size() == 1 && chosen.isEmpty() && saved.back().replacedOldTake, "refaire une prise remplace l'ancienne, sans message");

        // Un projet d'avant : rien n'est marqué, on reconnaît les prises à leur nom et à leur fichier.
        for (auto c : voice->getClips())
            c->state.removeProperty ("posavoixPrise", nullptr);

        report.check (Session::isTake (*voice->getClips()[0]) && ! Session::isTake (*beat->getClips()[0]), "ancien projet : prises et sons bien reconnus", voice->getClips()[0]->getName());

        // Le beat a été importé sur la piste de voix.
        session.createProject (folder, "Mauvaise piste");
        voice = session.getTracks()[1];
        import (*voice, beatFile, 0.0, false);
        chosen.clear();
        report.check (record (voice, 0.0, 1.0).wasOk() && voice->getClips().size() == 1 && session.getTracks().size() == 3 && session.getTracks()[2]->getName() == "Voix 2"
                        && getTakeSeconds (*session.getTracks()[2]) > 0.8, "beat pose sur Voix 1 : une piste Voix 2 est creee", chosen.joinIntoString (" | "));

        // Un petit son importé au milieu des prises change de piste, il n'est pas coupé.
        session.createProject (folder, "Petit son");
        voice = session.getTracks()[1];
        record (voice, 0.0, 1.0);
        import (*voice, hitFile, 3.0);
        report.check (record (voice, 2.5, 2.0).wasOk() && voice->getClips().size() == 2 && countOverlaps (*voice) == 0 && session.getTracks().size() == 3
                        && session.getTracks()[2]->getClips().size() == 1 && std::abs (session.getTracks()[2]->getClips()[0]->getPosition().getStart().inSeconds() - 3.0) < 0.001,
                      "un son court est deplace, a la meme heure", saved.back().movedSounds.joinIntoString (","));
        session.undo();
        pump (50);
        report.check (session.getTracks().size() == 2 && voice->getClips().size() == 2 && ! Session::isTake (*voice->getClips()[1]), "un seul Ctrl+Z remet tout en place");

        //======================================================================
        report.log (U ("-- 2. Le casque ou le micro change pendant une prise"));
        session.createProject (folder, "Casque");
        beat = session.getTracks()[0];
        voice = session.getTracks()[1];
        import (*beat, beatFile, 0.0);
        session.save();
        session.armForRecording (voice);
        run (0.1);
        session.toggleRecord();
        run (3.0);
        studio.audio.prepareToPlay (48000.0, blockSize);        // ce qui arrive quand Windows change d'appareil
        run (0.3);
        report.check (interrupted.size() == 1 && interrupted[0].reason == Session::TakeEnd::Reason::deviceChanged && ! session.isRecording() && ! session.isPlaying(),
                      "la prise s'arrete et le studio le dit", interrupted.empty() ? "aucun message" : interrupted[0].explain().replace ("\n", " "));
        report.check (getTakeSeconds (*voice) > 2.7 && voice->getClips()[0]->getPosition().getStart().inSeconds() < 0.05, "la prise est gardee, au bon endroit", seconds (getTakeSeconds (*voice)));

        if (! voice->getClips().isEmpty())
        {
            const auto audio = load (voice->getClips()[0]->getCurrentSourceFile());
            report.check (audio.getNumSamples() > 2.7 * rate && audio.getMagnitude ((int) rate, (int) rate) > 0.2f, "le son de la prise est bien dedans", seconds (audio.getNumSamples() / rate));
        }

        report.check (! session.hasUnsavedChanges() && session.getProjectFile().loadFileAsString().contains ("posavoixPrise"), "le projet est deja enregistre avec elle");
        studio.audio.prepareToPlay (rate, blockSize);
        run (0.3);
        report.check (record (voice, 5.0, 1.0).wasOk() && getTakeSeconds (*voice) > 3.5, "on peut enregistrer de nouveau tout de suite", seconds (getTakeSeconds (*voice)));

        // Le moteur ne reçoit plus rien du tout de la carte son.
        interrupted.clear();
        session.edit->getTransport().setPosition (te::TimePosition::fromSeconds (8.0));
        run (0.1);
        session.toggleRecord();
        run (2.0);
        const auto before = getTakeSeconds (*voice);
        pump (3500);
        report.check (interrupted.size() == 1 && interrupted[0].reason == Session::TakeEnd::Reason::soundStopped && ! session.isRecording(), "carte son muette : la prise s'arrete toute seule");
        report.check (getTakeSeconds (*voice) - before > 1.7, "et elle est gardee", seconds (getTakeSeconds (*voice) - before));

        // Trop court pour contenir du son : on ne laisse pas de fichier vide.
        interrupted.clear();
        const auto filesBefore = session.getAudioFolder().getNumberOfChildFiles (juce::File::findFiles);
        session.edit->getTransport().setPosition (te::TimePosition::fromSeconds (12.0));
        session.toggleRecord();
        session.toggleRecord();
        pump (100);
        report.check (session.getAudioFolder().getNumberOfChildFiles (juce::File::findFiles) == filesBefore && interrupted.empty(), "une prise vide ne laisse pas de fichier");

        // Le projet se ferme pendant une prise.
        session.edit->getTransport().setPosition (te::TimePosition::fromSeconds (11.0));
        run (0.1);
        session.toggleRecord();
        run (1.5);
        const auto casque = session.getProjectFile();
        session.close();
        session.openProject (casque);
        voice = session.getTracks()[1];
        report.check (getTakeSeconds (*voice) > 6.0, "projet ferme pendant une prise : gardee", seconds (getTakeSeconds (*voice)));

        //======================================================================
        report.log (U ("-- 3. Rien d'autre ne coupe une prise"));
        session.createProject (folder, "Boutons");
        voice = session.getTracks()[1];
        beat = session.getTracks()[0];
        import (*beat, beatFile, 0.0);
        interrupted.clear();
        session.armForRecording (voice);
        run (0.1);
        session.toggleRecord();
        run (0.5);

        auto lastSize = juce::int64();
        const auto stillRecording = [&] (const juce::String& what)
        {
            const auto from = session.edit->getTransport().getPosition().inSeconds();
            run (0.25);
            pump (150);
            const auto size = session.getAudioFolder().getChildFile ("Voix 1_1.wav").getSize();
            report.check (session.isRecording() && interrupted.empty(), what, juce::String (session.edit->getTransport().getPosition().inSeconds() - from, 3) + " s, fichier " + juce::String (((double) size - lastSize) / 3 / rate, 3) + " s");
            lastSize = size;
        };

        report.check (! session.setMonitoring (true) && ! session.isMonitoring(), "S'entendre est refuse pendant une prise");
        stillRecording ("et la prise continue");
        session.setMetronome (! session.isMetronomeOn());
        session.setLoop ({ te::TimePosition(), te::TimePosition::fromSeconds (4.0) });
        session.setLooping (true);
        stillRecording ("metronome");
        report.check (! session.setBpm (90.0) && session.getBpm() == 120.0, "le BPM ne change pas pendant une prise : la voix se decalerait");
        stillRecording ("et la prise continue aussi");
        auto effect = session.addEffect (*voice, "studioReverb");
        stillRecording ("ajouter un effet");
        session.removeEffect (*effect);
        stillRecording ("enlever un effet");
        beat->setMute (true);
        stillRecording ("couper le son du beat");
        voice->setSolo (true);
        stillRecording ("solo");
        voice->setSolo (false);
        beat->setMute (false);
        session.setTrackName (*voice, "Refrain");
        stillRecording ("renommer la piste");
        session.addTrack();
        stillRecording ("ajouter une piste");
        const auto played = session.edit->getTransport().getPosition().inSeconds();
        session.toggleRecord();
        pump (100);
        report.check (std::abs (getTakeSeconds (*voice) - played) < 0.2, "la prise a toute sa duree", seconds (getTakeSeconds (*voice)) + " sur " + seconds (played));

        //======================================================================
        report.log (U ("-- 4. Un plantage ne fait rien perdre"));
        session.createProject (folder, "Plantage");
        beat = session.getTracks()[0];
        voice = session.getTracks()[1];
        const auto project = session.getProjectFile();
        report.check (! rescue::getLiveFile (project).existsAsFile() && ! rescue::find (project).has_value(), "projet neuf : rien a recuperer");
        import (*beat, beatFile, 0.0);
        session.setTrackName (*beat, "Instru");
        run (0.2);
        pump (4000);
        report.check (rescue::getLiveFile (project).existsAsFile() && session.hasUnsavedChanges(), "le travail est mis a l'abri tout seul");
        report.check (! project.loadFileAsString().contains ("Instru"), "sans toucher au fichier du projet");

        // Plantage n° 1 : du montage pas enregistré.
        const auto crash1 = crashNow (session, folder);
        // Plantage n° 2 : en pleine prise.
        session.armForRecording (voice);
        run (0.1);
        session.toggleRecord();
        run (4.0);
        pump (300);
        const auto crash2 = crashNow (session, folder);
        session.toggleRecord();
        pump (300);
        report.check (! rescue::getLiveFile (project).existsAsFile(), "une fois enregistre, plus rien a recuperer");

        Session::Recovered recovered;
        report.check (rescue::find (crash1).has_value() && ! rescue::find (crash1)->hasTake, "plantage 1 : proposition a l'ouverture");
        report.check (session.recoverProject (crash1, rescue::getLiveFile (crash1), recovered).wasOk() && session.getTracks()[0]->getName() == "Instru"
                        && session.getTracks()[0]->getClips().size() == 1 && recovered.takeSeconds <= 0.0, "plantage 1 : tout est revenu");
        report.check (load (session.getTracks()[0]->getClips()[0]->getCurrentSourceFile()).getNumSamples() > 0, "le son importe est bien retrouve");
        const auto versions = rescue::findVersions (crash1);
        report.check (! versions.empty() && versions[0].wasSaved && ! rescue::find (crash1).has_value(), "l'ancienne version est gardee", versions.empty() ? juce::String() : versions[0].file.getFileName());
        report.check (crash1.loadFileAsString().contains ("Instru"), "et le projet recupere est enregistre");

        report.check (rescue::find (crash2).has_value() && rescue::find (crash2)->hasTake, "plantage 2 : la prise en cours est signalee");
        report.check (session.recoverProject (crash2, rescue::getLiveFile (crash2), recovered).wasOk() && recovered.takeTrack == "Voix 1" && recovered.takeSeconds > 0.5,
                      "plantage 2 : la prise est revenue", seconds (recovered.takeSeconds) + " sur 4 s");
        report.check (getTakeSeconds (*session.getTracks()[1]) > 0.5 && session.getTracks()[0]->getName() == "Instru", "avec le reste du travail");
        session.close();

        // Un vrai arrêt : l'en-tête annonce moins de son que le fichier n'en contient, et la fin n'est que du vide.
        const auto cut = folder.getChildFile ("coupee.wav");
        writeWav (cut, makeTone (3.0));
        {
            juce::FileOutputStream out (cut);
            out.setPosition (out.getPosition());
            juce::MemoryBlock zeros (90000, true);
            out.write (zeros.getData(), zeros.getSize());
        }
        juce::MemoryBlock bytes;
        cut.loadFileAsData (bytes);
        int dataAt = 0;

        while (std::memcmp (bytes.begin() + dataAt, "data", 4) != 0)
            ++dataAt;

        const int announced = 44100 * 3;
        std::memcpy (bytes.begin() + dataAt + 4, &announced, 4);
        cut.replaceWithData (bytes.getData(), bytes.getSize());
        report.check (std::abs (takefile::getSeconds (cut) - 1.0) < 0.01 && takefile::isInterrupted (cut), "prise coupee reconnue", seconds (takefile::getSeconds (cut)));
        const auto repaired = takefile::repair (cut);
        report.check (repaired.wasOk() && std::abs (takefile::getSeconds (cut) - 3.0) < 0.01 && load (cut).getNumSamples() == takefile::getSeconds (cut) * rate,
                      "et reparee, sans le vide de la fin", seconds (takefile::getSeconds (cut)));
        report.check (takefile::getSeconds (hitFile) > 0.59 && ! takefile::isInterrupted (hitFile), "un WAV normal n'est pas touche");

        // Refuser la récupération ne jette rien.
        session.openProject (project);
        pump (500);     // le moteur oublie les changements des 200 premières millisecondes
        session.setTrackName (*session.getTracks()[0], "Pas voulu");
        pump (4000);
        const auto refused = crashNow (session, folder);
        session.save();
        report.check (rescue::setAside (refused).wasOk() && ! rescue::find (refused).has_value() && ! rescue::findVersions (refused).empty() && ! rescue::findVersions (refused)[0].wasSaved,
                      "travail refuse : garde dans les versions precedentes");
        session.setTrackName (*session.getTracks()[0], "Ferme sans enregistrer");
        pump (50);
        session.close();
        report.check (! rescue::getLiveFile (project).existsAsFile() && ! rescue::findVersions (project).empty() && rescue::findVersions (project)[0].file.loadFileAsString().contains ("Ferme sans enregistrer"),
                      "ferme sans enregistrer : garde aussi");

        // Écran bleu : le fichier du projet est rempli de vide.
        juce::MemoryBlock zeros ((size_t) project.getSize(), true);
        const auto good = project.loadFileAsString();
        project.replaceWithData (zeros.getData(), zeros.getSize());
        report.check (session.openProject (project).failed() && session.edit == nullptr, "projet rempli de vide : refuse, pas ouvert vide");
        const auto twin = rescue::findBestCopy (project);
        report.check (twin.existsAsFile() && session.recoverProject (project, rescue::getTwinFile (project), recovered).wasOk() && session.getTracks()[0]->getName() == "Pas voulu"
                        && session.getTracks()[0]->getClips().size() == 1, "sa copie de secours le remplace", twin.getFileName());
        session.close();
        project.replaceWithText ({});
        report.check (session.openProject (project).failed() && rescue::findBestCopy (project).existsAsFile(), "projet vide : meme chose");
        project.deleteFile();
        report.check (rescue::findBestCopy (project).existsAsFile() && session.recoverProject (project, rescue::findBestCopy (project), recovered).wasOk(), "projet efface : retrouve aussi");
        session.close();
        project.replaceWithText (good);

        // Les réglages du logiciel.
        const auto settings = folder.getChildFile ("Settings.xml");
        settings.replaceWithText ("<PROPERTIES><VALUE name=\"a\" val=\"1\"/></PROPERTIES>");
        rescue::protectSettings (settings);
        const auto healthy = settings.loadFileAsString();
        settings.replaceWithData (zeros.getData(), 500);
        rescue::protectSettings (settings);
        report.check (settings.loadFileAsString() == healthy, "reglages remplis de vide : retablis");

        //======================================================================
        report.log (U ("-- Disque plein"));
        session.createProject (folder, "Disque");
        beat = session.getTracks()[0];
        voice = session.getTracks()[1];
        import (*beat, beatFile, 0.0);
        session.save();
        const auto disk = session.getProjectFile();
        const auto content = disk.loadFileAsString();

        safefile::trial.freeSpace = 50 * 1024 * 1024;
        session.armForRecording (voice);
        const auto refusal = session.toggleRecord();
        report.check (refusal.failed() && ! session.isRecording() && refusal.getErrorMessage().contains ("50 Mo"), "trop peu de place : la prise ne demarre pas", refusal.getErrorMessage());
        safefile::trial.freeSpace = -1;

        interrupted.clear();
        run (0.1);
        session.toggleRecord();
        run (2.0);
        safefile::trial.freeSpace = 90 * 1024 * 1024;       // un autre logiciel remplit le disque pendant la prise
        run (3.0);
        pump (3500);
        report.check (interrupted.size() == 1 && interrupted[0].reason == Session::TakeEnd::Reason::diskFull && interrupted[0].saved.wasOk() && getTakeSeconds (*voice) > 1.8,
                      "le disque se remplit : la prise s'arrete avant et reste", interrupted.empty() ? "aucun message" : interrupted[0].explain().replace ("\n", " "));
        safefile::trial.freeSpace = -1;
        pump (300);

        // Plus un octet, d'un coup.
        interrupted.clear();
        const auto had = getTakeSeconds (*voice);
        session.edit->getTransport().setPosition (te::TimePosition::fromSeconds (6.0));
        run (0.1);
        session.toggleRecord();
        run (2.0);

        // Ici le temps passe plus vite que pour de vrai : on laisse au disque le temps d'écrire ces deux secondes, même sur un PC occupé.
        const auto newest = [&]
        {
            juce::File file;

            for (auto& f : session.getAudioFolder().findChildFiles (juce::File::findFiles, false, "Voix 1_*.wav"))
                if (file == juce::File() || f.getCreationTime() > file.getCreationTime())
                    file = f;

            return file;
        }();

        for (int i = 0; i < 500 && newest.getSize() < (juce::int64) (1.7 * rate * 3); ++i)
            pump (10);

        safefile::trial.writable = 0;
        run (1.0);
        pump (500);
        report.check (interrupted.size() == 1 && interrupted[0].reason == Session::TakeEnd::Reason::diskFull && interrupted[0].saved.failed() && ! session.isRecording(),
                      "plus un octet : arret explique", interrupted.empty() ? "aucun message" : interrupted[0].explain().replace ("\n", " "));
        report.check (getTakeSeconds (*voice) - had > 1.5, "ce qui etait ecrit est garde", seconds (getTakeSeconds (*voice) - had));
        report.check (rescue::read (disk) != nullptr && session.hasUnsavedChanges(), "l'ancien fichier du projet est intact");

        const auto failed = session.save();
        report.check (failed.failed() && rescue::read (disk) != nullptr, "sauvegarde impossible : message clair", failed.getErrorMessage());
        juce::File copied;
        const auto numFiles = session.getAudioFolder().getNumberOfChildFiles (juce::File::findFiles);
        const auto notImported = Session::copyAudioIntoFolder (beatFile, session.getAudioFolder(), copied);
        report.check (notImported.failed() && session.getAudioFolder().getNumberOfChildFiles (juce::File::findFiles) == numFiles, "import impossible : pas de fichier a moitie copie", notImported.getErrorMessage());
        session.setTrackName (*beat, "Change");
        pump (4500);
        report.check (autoSaveErrors.size() == 1, "sauvegarde automatique impossible : dit une seule fois", autoSaveErrors.joinIntoString (" | "));
        const auto name = session.getProjectFile();
        report.check (session.createProject (folder, "Impossible").failed() && session.getProjectFile() == name && ! folder.getChildFile ("Impossible").exists(), "nouveau projet impossible : on reste sur le projet ouvert");
        safefile::trial.writable = -1;
        report.check (session.save().wasOk() && rescue::read (disk) != nullptr && disk.loadFileAsString().contains ("Change") && disk.loadFileAsString() != content, "de la place est revenue : tout s'enregistre");

        safefile::trial.writable = 700000;
        const auto copyFailed = session.saveCopyAs ("Copie ratee");
        safefile::trial.writable = -1;
        report.check (copyFailed.failed() && ! folder.getChildFile ("Copie ratee").exists() && session.getProjectFile() == name, "copie du projet impossible : rien a moitie fait", copyFailed.getErrorMessage());
        const auto copyMade = session.saveCopyAs ("Copie");
        pump (300);
        report.check (copyMade.wasOk() && ! session.getProjectFile().getSiblingFile (rescue::folderName).getChildFile ("copie.studio").loadFileAsString().isEmpty()
                        && rescue::findVersions (session.getProjectFile()).empty(), "copie normale, sans les anciennes versions");

        //======================================================================
        report.log (U ("-- 9. Micro muet"));
        session.createProject (folder, "Muet");
        voice = session.getTracks()[1];
        saved.clear();
        silences.clear();
        record (voice, 0.0, 4.5);
        report.check (silences.size() == 2 && silences[0] && ! silences[1], "alerte pendant la prise, retiree a la fin", juce::String (silences.size()));
        report.check (saved.size() == 1 && saved[0].silent && getTakeSeconds (*voice) > 4.0, "la prise muette est gardee et signalee");

        // Un micro coupé qui envoie quand même un décalage constant : au vu-mètre il a l'air de marcher.
        silences.clear();
        studio.inputOffset = 0.09f;
        record (voice, 0.0, 4.5);
        studio.inputOffset = 0.0f;
        report.check (silences.size() == 2 && silences[0] && saved.back().silent, "un decalage constant n'est pas une voix", juce::String (silences.size()));

        // Des sons très brefs et espacés, qui tombent entre deux contrôles.
        const auto hits = folder.getChildFile ("coups espaces.wav");
        writeWav (hits, makeClicks (12));
        import (*session.getTracks()[0], hits, 0.0);
        silences.clear();
        record (voice, 0.0, 6.0);
        report.check (silences.isEmpty() && ! saved.back().silent, "des sons brefs et espaces sont bien entendus", juce::String (silences.size()));
        session.getTracks()[0]->getClips().getFirst()->removeFromParent();

        import (*session.getTracks()[0], beatFile, 0.0);
        silences.clear();
        record (voice, 5.0, 4.0);
        report.check (silences.isEmpty() && ! saved.back().silent, "aucune alerte quand le micro marche");
    }

    report.log (report.failures == 0 ? "TOUT EST BON" : juce::String (report.failures) + " ECHEC(S)");
    return report.failures;
}
