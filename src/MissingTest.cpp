// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
//
// Test automatique : Posavoix.exe --selftest-perdus <dossier>
// Projets déplacés, sons rangés ailleurs, disque débranché : rien ne doit disparaître sans un mot, et rien ne doit être deviné.
#include "SafeFile.h"
#include "TestTools.h"

using namespace test;

int runMissingTest (const juce::File& folder)
{
    folder.deleteRecursively();
    folder.createDirectory();
    Report report (folder.getChildFile ("resultats.txt"));

    SimulatedStudio studio (folder);
    MainComponent main (studio.engine);
    main.setBounds (0, 0, 1240, 760);
    main.projectsFolder = folder.getChildFile ("Mes projets");
    auto& session = main.getSession();

    const auto window = [] { return dynamic_cast<juce::AlertWindow*> (juce::Component::getCurrentlyModalComponent()); };
    const auto waitFor = [&] (std::function<bool()> done, int ms = 15000)
    {
        for (const auto end = juce::Time::getMillisecondCounter() + (juce::uint32) ms; ! done() && juce::Time::getMillisecondCounter() < end;)
            pump (20);

        pump (60);
        return done();
    };

    /** Clique sur un bouton de la question affichée, comme une personne. */
    const auto press = [&] (const juce::String& text)
    {
        auto w = window();

        if (w == nullptr)
            return false;

        for (auto child : w->getChildren())
            if (auto b = dynamic_cast<juce::Button*> (child); b != nullptr && b->getButtonText().contains (text))
            {
                b->triggerClick();
                pump (300);
                return true;
            }

        return false;
    };

    const auto picture = [&] (const juce::String& name)
    {
        juce::Component& c = window() != nullptr ? static_cast<juce::Component&> (*window()) : main;
        juce::PNGImageFormat().writeImageToStream (c.createComponentSnapshot (c.getLocalBounds(), true, 1.0f), *folder.getChildFile (name + ".png").createOutputStream());
    };

    /** Le texte de la question, tel que le lit un lecteur d'écran. */
    const auto asked = [&]
    {
        juce::String text;

        if (auto w = window())
            for (auto child : w->getChildren())
                if (auto label = dynamic_cast<juce::Label*> (child))
                    text << label->getText();

        return text;
    };
    const auto say = [&] { return asked().replace ("\n", " "); };
    juce::Random random (3);
    const auto makeSound = [&] (double seconds, float level)
    {
        juce::AudioBuffer<float> b (1, (int) (seconds * rate));

        for (int i = 0; i < b.getNumSamples(); ++i)
            b.setSample (0, i, level * (float) std::sin (i * 0.02 * level * 4.0) + 0.01f * random.nextFloat());

        return b;
    };

    //==========================================================================
    report.log ("-- Un projet complet");
    const auto downloads = folder.getChildFile ("Telechargements");
    downloads.createDirectory();
    writeWav (downloads.getChildFile ("beat.wav"), makeSound (8.0, 0.5f));
    session.createProject (main.projectsFolder, "Ma chanson");
    pump (300);
    main.importFiles ({ downloads.getChildFile ("beat.wav") }, session.getTracks()[0], {});
    report.check (waitFor ([&] { return ! session.getTracks()[0]->getClips().isEmpty(); }), "un beat importe");
    const auto audio = session.getAudioFolder();
    const auto voiceFile = audio.getChildFile ("Voix 1_1.wav");
    writeWav (voiceFile, makeSound (3.0, 0.3f));
    session.insertClip (*session.getTracks()[1], voiceFile, "Voix 1 prise 1", te::TimePosition::fromSeconds (2.0));
    report.check (Session::isTake (*session.getTracks()[1]->getClips().getFirst()), "et une prise");
    session.save();
    const auto wanted = folder.getChildFile ("avant.wav");
    exportAndWait (session, wanted);
    const auto reference = load (wanted);
    const auto project = session.getProjectFile();
    const auto home = project.getParentDirectory();
    int exports = 0;

    const auto soundsTheSame = [&]
    {
        const auto file = folder.getChildFile ("apres" + juce::String (++exports) + ".wav");
        exportAndWait (session, file);
        const auto b = load (file);

        if (b.getNumSamples() != reference.getNumSamples() || b.getNumSamples() == 0)
            return false;

        for (int i = 0; i < b.getNumSamples(); ++i)
            if (std::abs (b.getSample (0, i) - reference.getSample (0, i)) > 1.0e-4f)
                return false;

        return true;
    };

    // Un antivirus ou un PC occupé peut tenir un fichier un instant. S'il reste tenu, c'est nous, et c'est une erreur.
    const auto move = [&] (const juce::File& from, const juce::File& to)
    {
        int tries = 1;

        while (! from.moveFileTo (to) && ++tries < 50)
            pump (100);

        if (tries > 1)
            report.log ("       " + from.getFileName() + " : " + juce::String (tries) + " essais");

        if (tries == 50)
            report.check (false, "rien ne tient les fichiers d'un projet ferme", from.getFullPathName());
    };

    const auto numMissing = [&] { return (int) sounds::findMissing (*session.edit).size(); };
    const auto reopen = [&] (const juce::File& f)
    {
        session.close();
        const auto r = session.openProject (f);
        pump (400);
        return r;
    };

    //==========================================================================
    report.log ("-- Les sons sont ranges ailleurs dans le projet");
    session.close();
    move (audio, home.getChildFile ("Mes sons"));
    report.check (reopen (project).wasOk() && numMissing() == 0 && window() == nullptr && soundsTheSame(), "dossier Audio renomme : retrouve tout seul, sans question");
    session.close();
    home.getChildFile ("Audio").deleteRecursively();
    move (home.getChildFile ("Mes sons"), audio);
    report.check (reopen (project).wasOk() && numMissing() == 0 && soundsTheSame(), "et remis a sa place aussi");

    //==========================================================================
    report.log ("-- Les sons sont partis");
    session.close();
    const auto far = folder.getChildFile ("Disque externe").getChildFile ("Musique").getChildFile ("2026").getChildFile ("sons");
    far.createDirectory();
    move (audio.getChildFile ("beat.wav"), far.getChildFile ("beat.wav"));
    move (voiceFile, far.getChildFile ("Voix 1_1.wav"));

    // Un autre projet a, lui aussi, un « Voix 1_1.wav » et un « beat.wav ».
    const auto other = folder.getChildFile ("Disque externe").getChildFile ("Autre chanson").getChildFile ("Audio");
    other.createDirectory();
    writeWav (other.getChildFile ("Voix 1_1.wav"), makeSound (5.0, 0.8f));

    report.check (reopen (project).wasOk() && numMissing() == 2, "le projet s'ouvre quand meme");
    report.check (waitFor ([&] { return window() != nullptr; }, 3000) && asked().contains ("2 sons") && asked().contains ("beat") && asked().contains ("Voix 1 prise 1"), "un message dit lesquels");
    picture ("question");
    press ("Plus tard");
    report.check (window() == nullptr && ! session.hasUnsavedChanges(), "« Plus tard » laisse le projet tel quel");
    picture ("clips");
    report.check (main.makeProjectMenu().containsAnyActiveItems() && session.checkExport().missing.size() == 2, "l'export sait qu'ils manquent", session.checkExport().missing.joinIntoString (", "));
    session.getTracks()[1]->setMute (true);
    report.check (session.checkExport().missing.size() == 1, "sans compter une piste coupee");
    session.getTracks()[1]->setMute (false);

    // Un dossier où ne se trouve que le mauvais fichier : on ne devine pas.
    main.searchSounds (folder.getChildFile ("Disque externe").getChildFile ("Autre chanson"));
    report.check (waitFor ([&] { return window() != nullptr; }) && numMissing() == 2 && asked().contains ("pas"), "la voix d'une autre chanson n'est pas prise pour la bonne");
    picture ("rien");
    press ("OK");

    main.searchSounds (folder.getChildFile ("Disque externe"));
    report.check (waitFor ([&] { return numMissing() == 0; }) && window() == nullptr, "montrer le dossier suffit, meme loin dans les sous-dossiers");
    report.check (soundsTheSame(), "la chanson sonne exactement comme avant");
    report.check (audio.getChildFile ("beat.wav").existsAsFile() && voiceFile.existsAsFile() && far.getChildFile ("beat.wav").existsAsFile(), "les sons sont copies dans le projet, sans toucher aux originaux");
    pump (400);
    report.check (reopen (project).wasOk() && numMissing() == 0 && window() == nullptr && soundsTheSame(), "et ils y sont encore a la reouverture");

    //==========================================================================
    report.log ("-- Renommes");
    session.close();
    audio.getChildFile ("beat.wav").deleteFile();
    voiceFile.deleteFile();
    far.getChildFile ("beat.wav").moveFileTo (far.getChildFile ("Mon super beat.wav"));
    far.getChildFile ("Voix 1_1.wav").moveFileTo (far.getChildFile ("refrain.wav"));
    reopen (project);
    waitFor ([&] { return window() != nullptr; }, 3000);
    press ("Plus tard");
    main.searchSounds (far);
    report.check (waitFor ([&] { return numMissing() == 0; }) && soundsTheSame(), "reconnus a leur taille, meme sous un autre nom");

    //==========================================================================
    report.log ("-- Un projet d'avant la version 0.6");
    const auto forgetSizes = [&]
    {
        session.close();
        auto xml = juce::parseXML (project);
        std::function<void (juce::XmlElement&)> clean = [&] (juce::XmlElement& e) { e.removeAttribute ("tailleFichier"); for (auto c : e.getChildIterator()) clean (*c); };
        clean (*xml);
        xml->writeTo (project);
        home.getChildFile ("Secours").deleteRecursively();
    };
    const auto attic = folder.getChildFile ("Grenier");
    const auto rightPlace = attic.getChildFile ("Ma chanson").getChildFile ("Audio"), wrongPlace = attic.getChildFile ("Une autre").getChildFile ("Audio");
    rightPlace.createDirectory();
    wrongPlace.createDirectory();
    forgetSizes();
    voiceFile.copyFileTo (wrongPlace.getChildFile ("A").getChildFile ("Voix 1_1.wav"));
    wrongPlace.getChildFile ("A").createDirectory();
    writeWav (wrongPlace.getChildFile ("A").getChildFile ("Voix 1_1.wav"), makeSound (4.0, 0.7f));
    writeWav (wrongPlace.getChildFile ("Voix 1_1.wav"), makeSound (6.0, 0.7f));
    const auto keptVoice = folder.getChildFile ("garde.wav");
    move (voiceFile, keptVoice);
    reopen (project);
    report.check (waitFor ([&] { return window() != nullptr; }, 3000) && asked().contains ("un son"), "un seul son manque");
    press ("Plus tard");
    main.searchSounds (attic);
    report.check (waitFor ([&] { return window() != nullptr; }) && numMissing() == 1, "deux voix du meme nom : il demande au lieu de choisir");
    press ("OK");
    keptVoice.copyFileTo (rightPlace.getChildFile ("Voix 1_1.wav"));
    main.searchSounds (attic);
    report.check (waitFor ([&] { return numMissing() == 0; }) && soundsTheSame(), "celle rangee avec ce projet est la bonne");

    // Il ne reste que le fichier d'origine, dans un autre format : l'import en avait fait un WAV.
    session.save();
    session.close();
    {
        const auto beat = load (audio.getChildFile ("beat.wav"));
        juce::FlacAudioFormat flac;
        auto stream = downloads.getChildFile ("beat.flac").createOutputStream();
        std::unique_ptr<juce::AudioFormatWriter> writer (flac.createWriterFor (stream.release(), rate, 1, 24, {}, 5));
        writer->writeFromAudioSampleBuffer (beat, 0, beat.getNumSamples());
    }
    downloads.getChildFile ("beat.wav").deleteFile();
    audio.getChildFile ("beat.wav").deleteFile();
    reopen (project);
    waitFor ([&] { return window() != nullptr; }, 3000);
    press ("Plus tard");
    main.searchSounds (downloads);
    report.check (waitFor ([&] { return numMissing() == 0; }) && audio.getChildFile ("beat.wav").existsAsFile() && soundsTheSame(), "le fichier d'origine, dans un autre format, est reconverti");

    //==========================================================================
    report.log ("-- Une cle USB qu'on rebranche");
    session.close();
    const auto away = folder.getChildFile ("ailleurs.wav");
    move (audio.getChildFile ("beat.wav"), away);
    reopen (project);
    waitFor ([&] { return window() != nullptr; }, 3000);
    press ("Plus tard");
    report.check (numMissing() == 1, "le son manque");
    away.moveFileTo (audio.getChildFile ("beat.wav"));
    pump (2600);
    report.check (numMissing() == 0 && soundsTheSame(), "il revient tout seul, sans rouvrir le projet");

    // Disque plein pendant qu'on remet un son.
    session.close();
    move (audio.getChildFile ("beat.wav"), away);
    reopen (project);
    waitFor ([&] { return window() != nullptr; }, 3000);
    press ("Plus tard");
    away.copyFileTo (folder.getChildFile ("Cle").getChildFile ("beat.wav"));
    folder.getChildFile ("Cle").createDirectory();
    away.copyFileTo (folder.getChildFile ("Cle").getChildFile ("beat.wav"));
    safefile::trial.writable = 1000;
    main.searchSounds (folder.getChildFile ("Cle"));
    report.check (waitFor ([&] { return window() != nullptr; }) && numMissing() == 1 && audio.findChildFiles (juce::File::findFiles, false).size() == 1, "disque plein : un message, et aucun morceau de fichier");
    report.log ("       " + say());
    safefile::trial.writable = -1;
    press ("OK");
    main.searchSounds (folder.getChildFile ("Cle"));
    report.check (waitFor ([&] { return numMissing() == 0; }) && soundsTheSame(), "avec de la place, ca marche");

    // Fermer pendant la recherche.
    session.close();
    audio.getChildFile ("beat.wav").deleteFile();
    reopen (project);
    waitFor ([&] { return window() != nullptr; }, 3000);
    press ("Plus tard");
    main.searchSounds (folder);
    session.close();
    pump (300);
    report.check (session.edit == nullptr, "fermer pendant la recherche ne casse rien");
    away.copyFileTo (audio.getChildFile ("beat.wav"));

    //==========================================================================
    report.log ("-- Le projet a bouge");
    {
        // Rangé dans des dossiers, comme on range ses chansons.
        const auto tidy = folder.getChildFile ("Rangement");
        const auto place = tidy.getChildFile ("2026/Rap/Ma chanson/Ma chanson.studio");
        place.getParentDirectory().createDirectory();
        project.copyFileTo (place);
        const auto start = juce::Time::getMillisecondCounter();
        const auto found = sounds::findMovedProject (tidy.getChildFile ("Ma chanson/Ma chanson.studio"), folder.getChildFile ("nulle part"));
        report.check (found == place, "range dans des sous-dossiers : retrouve aussi", found.getFullPathName() + "  " + juce::String (juce::Time::getMillisecondCounter() - start) + " ms");
        tidy.deleteRecursively();
    }

    auto& settings = studio.engine.getPropertyStorage().getPropertiesFile();
    settings.setValue ("studioTutorialAnswered", true);
    const auto moved = main.projectsFolder.getChildFile ("Album").getChildFile ("Ma chanson.studio");
    reopen (project);
    session.close();
    move (home, moved.getParentDirectory());
    main.openInitialProject ({});
    report.check (waitFor ([&] { return window() != nullptr; }, 3000) && asked().contains (moved.getFullPathName()), "dossier renomme : il est retrouve, et la question montre ou");
    picture ("deplace");

    // Rien n'est ouvert derrière la question : l'interface doit tenir.
    for (auto k : { juce::KeyPress::spaceKey, juce::KeyPress::deleteKey, juce::KeyPress::homeKey })
        main.keyPressed (juce::KeyPress (k));

    for (auto c : juce::String ("rlmdstbz+-0"))
        main.keyPressed (juce::KeyPress (c));

    for (auto c : juce::String ("zysieocvd"))
        if (c != 'e' && c != 'i' && c != 'o')
            main.keyPressed (juce::KeyPress (c, juce::ModifierKeys::ctrlModifier, 0));

    main.createComponentSnapshot (main.getLocalBounds());
    main.makeProjectMenu();
    pump (400);
    report.check (window() != nullptr && session.edit == nullptr, "sans projet ouvert, clavier et affichage tiennent");

    // En vrai, la question bloque le clavier. Ici les touches sont passées à travers, et l'une d'elles a dit « Aucun projet ouvert ».
    while (asked().contains ("Aucun projet"))
        press ("OK");

    press ("L'ouvrir");
    waitFor ([&] { return session.edit != nullptr; }, 5000);
    report.log ("       projet : " + session.getProjectFile().getFullPathName() + (session.edit != nullptr ? " ouvert " : " ferme ") + say());
    report.check (session.edit != nullptr && session.getProjectFile() == moved && numMissing() == 0 && soundsTheSame(), "un clic, et tout est la");

    session.close();
    const auto renamed = moved.getSiblingFile ("Titre definitif.studio");
    moved.moveFileTo (renamed);
    main.openInitialProject ({});
    report.check (waitFor ([&] { return window() != nullptr; }, 3000) && asked().contains (renamed.getFullPathName()), "fichier renomme : pareil, plutot que son ancienne copie de secours");
    press ("L'ouvrir");
    waitFor ([&] { return session.edit != nullptr; }, 5000);
    report.log ("       projet : " + session.getProjectFile().getFullPathName() + (session.edit != nullptr ? " ouvert " : " ferme ") + say());
    report.check (session.getProjectFile() == renamed && soundsTheSame(), "et tout est la");

    session.close();
    moved.getParentDirectory().moveFileTo (folder.getChildFile ("Tres loin"));
    main.openInitialProject ({});
    report.check (waitFor ([&] { return window() != nullptr; }, 3000) && asked().contains ("ne retrouve pas") && asked().contains (renamed.getFullPathName()), "introuvable : il le dit au lieu d'ouvrir un projet vide");
    picture ("introuvable");
    press ("Nouveau projet");
    waitFor ([&] { return session.edit != nullptr; });
    report.check (session.edit != nullptr && session.getProjectName() == "Mon projet", "« Nouveau projet » en cree un", session.getProjectName());
    session.close();

    juce::String freeDrive;

    for (auto letter : juce::String ("QXYZWV"))
        if (freeDrive.isEmpty() && ! juce::File (juce::String::charToString (letter) + ":\\").isDirectory())
            freeDrive = juce::String::charToString (letter) + ":";

    settings.setValue ("studioLastProject", freeDrive + "\\Musique\\Sur ma cle.studio");
    main.openInitialProject ({});
    report.check (waitFor ([&] { return window() != nullptr; }, 3000) && asked().contains (freeDrive) && asked().contains ("Branche-le"), "sur un disque debranche : il demande de le brancher");
    report.log ("       " + say());
    press (U ("Réessayer"));
    report.check (waitFor ([&] { return window() != nullptr; }, 3000), "Reessayer redemande tant qu'il n'est pas la");
    press ("Nouveau projet");
    waitFor ([&] { return session.edit != nullptr; });
    report.check (session.edit != nullptr, "ou on repart sur un nouveau");
    session.close();
    pump (200);

    report.log (report.failures == 0 ? "TOUT EST BON" : juce::String (report.failures) + " ECHEC(S)");
    return report.failures;
}
