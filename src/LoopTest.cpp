// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
//
// Test automatique : Posavoix.exe --selftest-boucle <dossier>
// Le métronome, le décompte et la lecture en boucle, écoutés à la sortie de la carte son simulée.
#include "TestTools.h"

using namespace test;

int runLoopTest (const juce::File& folder)
{
    folder.deleteRecursively();
    folder.createDirectory();
    Report report (folder.getChildFile ("resultats.txt"));

    SimulatedStudio studio (folder);
    MainComponent main (studio.engine);
    main.setBounds (0, 0, 1240, 760);
    auto& session = main.getSession();
    session.createProject (folder, "Boucle");
    pump (300);

    // Un beat à 100 : un coup sec par temps, le premier à 0,2 s.
    constexpr double beat = 0.6, offset = 0.2;
    juce::AudioBuffer<float> sound (1, (int) (24.0 * rate));
    sound.clear();

    for (int n = 0; offset + n * beat < 24.0; ++n)
        for (int i = 0; i < 300; ++i)
            if (const auto at = (int) std::llround ((offset + n * beat) * rate) + i; at < sound.getNumSamples())
                sound.setSample (0, at, 0.9f * std::cos ((float) i * 0.35f) * std::exp ((float) i * -0.012f));

    writeWav (folder.getChildFile ("beat.wav"), sound);
    auto track = session.getTracks()[0], voice = session.getTracks()[1];
    juce::File copied;
    Session::copyAudioIntoFolder (folder.getChildFile ("beat.wav"), session.getAudioFolder(), copied);
    auto clip = session.insertClip (*track, copied, "beat", {});
    Session::markAsImported (*clip);
    TempoAnalysis found;
    found.status = TempoAnalysis::Status::sure;
    found.bpm = 100.0;
    found.confidence = 1.0;
    found.firstBeat = offset;
    session.setFoundTempo (copied, found);
    session.edit->getMasterVolumePlugin()->setVolumeDb (0.0f);
    pump (100);

    // Tout ce qui sort de la carte son, et l'instant de chaque coup.
    std::vector<float> heard;
    bool loopback = false;
    const auto run = [&] (double seconds, std::function<void()> each = {})
    {
        for (int n = juce::roundToInt (seconds * rate / blockSize); --n >= 0;)
        {
            juce::MidiBuffer midi;

            if (! loopback)
                studio.loop.clear();

            studio.audio.processBlock (studio.loop, midi);
            heard.insert (heard.end(), studio.loop.getReadPointer (0), studio.loop.getReadPointer (0) + blockSize);
            pump (1);

            if (each)
                each();
        }
    };

    const auto getHits = [&] (float level = 0.12f)
    {
        std::vector<double> hits;

        for (size_t i = 0; i < heard.size(); ++i)
            if (std::abs (heard[i]) > level && (hits.empty() || (double) i / rate - hits.back() > 0.12))
                hits.push_back ((double) i / rate);

        return hits;
    };

    /** Le plus grand écart entre deux coups qui se suivent et un temps juste. */
    const auto getWorstGap = [&] (const std::vector<double>& hits, double wanted)
    {
        double worst = hits.size() < 3 ? 9.0 : 0.0;

        for (size_t i = 1; i < hits.size(); ++i)
            worst = juce::jmax (worst, std::abs (hits[i] - hits[i - 1] - wanted));

        return worst;
    };

    const auto describe = [] (const std::vector<double>& hits)
    {
        juce::StringArray s;

        for (auto h : hits)
            s.add (juce::String (h, 3));

        return s.joinIntoString (" ");
    };

    const auto listen = [&] (double from, double seconds)
    {
        session.edit->getTransport().setPosition (te::TimePosition::fromSeconds (from));
        heard.clear();
        session.togglePlay();
        run (seconds);
        session.togglePlay();
        pump (30);
        return getHits();
    };

    //==========================================================================
    report.log ("-- Metronome");
    session.setMetronome (true);
    track->setMute (true);
    const auto clicksOnly = listen (0.0, 4.0);
    track->setMute (false);
    session.setMetronome (false);
    const auto beatOnly = listen (0.0, 4.0);
    report.check (clicksOnly.size() == beatOnly.size() && clicksOnly.size() >= 6 && getWorstGap (clicksOnly, beat) < 0.002, "un clac a chaque temps", describe (clicksOnly));
    report.check (! clicksOnly.empty() && ! beatOnly.empty() && std::abs (clicksOnly[0] - beatOnly[0]) < 0.002, "exactement avec le beat, qui commence a 0,2 s",
                  clicksOnly.empty() || beatOnly.empty() ? juce::String() : juce::String ((clicksOnly[0] - beatOnly[0]) * 1000.0, 2) + " ms");
    track->setMute (true);
    report.check (listen (0.0, 2.0).empty(), "eteint : plus rien");

    // Avec un effet qui retarde le son, le métronome doit attendre pareil.
    track->setMute (false);
    auto tuner = session.addEffect (*track, "studioAutotune");
    pump (300);
    run (0.2);
    const auto late = listen (3.0, 3.0);
    session.setMetronome (true);
    auto level = track->getVolumePlugin();
    level->setVolumeDb (-90.0f);
    const auto lateClicks = listen (3.0, 3.0);
    level->setVolumeDb (0.0f);
    session.setMetronome (false);
    report.check (tuner != nullptr && ! late.empty() && ! lateClicks.empty() && std::abs (late[0] - lateClicks[0]) < 0.012, "toujours ensemble avec un autotune, qui retarde le son",
                  late.empty() || lateClicks.empty() ? juce::String() : juce::String ((lateClicks[0] - late[0]) * 1000.0, 2) + " ms, retard " + juce::String (session.edit->getCurrentPlaybackContext()->getLatencySamples()));
    session.removeEffect (*tuner);
    pump (200);

    //==========================================================================
    report.log ("-- Decompte");
    session.refreshInputs();
    pump (100);
    session.setArmed (*voice, true);
    run (0.1);
    juce::StringArray messages;
    session.onSilentMicrophone = [&] (bool s) { messages.add (s ? "muet" : "fini"); };
    session.onTakeInterrupted = [&] (const Session::TakeEnd& e) { messages.add (e.explain()); };
    session.onTakeSaved = nullptr;

    const auto record = [&] (double from, double seconds, juce::String& counted)
    {
        session.edit->getTransport().setPosition (te::TimePosition::fromSeconds (from));
        heard.clear();
        const auto result = session.toggleRecord();
        run (seconds, [&]
        {
            const auto c = session.getCount();

            if (const auto text = juce::String (c); ! counted.endsWith (text))
                counted << text;
        });
        return result;
    };

    report.check (! session.hasCountIn(), "eteint au depart");
    session.setCountIn (true);
    loopback = true;
    juce::String counted;
    report.check (record (0.0, 6.0, counted).wasOk(), "enregistrer au debut du projet");
    const auto live = rescue::read (rescue::getLiveFile (session.getProjectFile()));
    const auto running = live != nullptr ? rescue::takeOut (*live) : std::vector<rescue::RunningTake>();
    report.check (session.isRecording() && running.size() == 1 && std::abs (running[0].start) < 0.001, "si le PC plante, la prise sera remise au bon endroit");
    session.toggleRecord();
    pump (100);
    loopback = false;
    auto hits = getHits();
    report.check (hits.size() >= 8 && getWorstGap (hits, beat) < 0.003, "quatre coups, puis le beat, sans un seul temps bancal", describe (hits));
    report.check (counted == "43210", "4, 3, 2, 1 a l'ecran", counted);
    auto take = voice->getClips().getFirst();
    report.check (take != nullptr && std::abs (take->getPosition().getStart().inSeconds()) < 0.001 && take->getPosition().getLength().inSeconds() > 2.5, "la prise commence a zero",
                  take == nullptr ? juce::String ("rien") : juce::String (take->getPosition().getStart().inSeconds(), 4) + " s, dure " + juce::String (take->getPosition().getLength().inSeconds(), 2) + " s");

    // Le même câble de la sortie vers l'entrée, avec et sans décompte : la voix doit arriver au même endroit.
    const auto getFirstSound = [] (te::Clip* c)
    {
        const auto wave = dynamic_cast<te::WaveAudioClip*> (c);
        return wave == nullptr ? -1.0 : findFirstAbove (load (wave->getCurrentSourceFile()), 0.12f) / rate - wave->getPosition().getOffset().inSeconds();
    };

    const auto withCount = getFirstSound (take);
    session.undo();
    pump (100);
    session.setCountIn (false);
    loopback = true;
    run (0.3);
    record (0.0, 3.0, counted);
    session.toggleRecord();
    pump (100);
    loopback = false;
    session.setCountIn (true);
    const auto withoutCount = getFirstSound (voice->getClips().getFirst());
    report.check (std::abs (withCount - withoutCount) < 0.001 && withCount - offset < 0.05 && withCount > offset - 0.002, "sans les coups du decompte dedans, et au meme endroit que sans decompte", juce::String (withCount, 4) + " et " + juce::String (withoutCount, 4) + " s");

    counted.clear();
    report.check (record (7.0, 5.0, counted).wasOk(), "enregistrer au milieu");
    session.toggleRecord();
    pump (100);
    hits = getHits();
    take = voice->getClips().getLast();
    report.check (counted == "43210" && std::abs (take->getPosition().getStart().inSeconds() - 7.0) < 0.001, "la prise commence bien au curseur", counted + ", " + juce::String (take->getPosition().getStart().inSeconds(), 4) + " s");
    report.check (getWorstGap (hits, beat) < 0.003, "les coups tombent avec la musique qu'on entend avant", describe (hits));

    const auto files = [&] { return session.getAudioFolder().findChildFiles (juce::File::findFiles, false).size(); };
    const auto filesBefore = files(), clipsBefore = voice->getClips().size();
    messages.clear();
    counted.clear();
    record (0.0, 1.0, counted);
    session.toggleRecord();
    pump (300);
    report.check (! session.isRecording() && voice->getClips().size() == clipsBefore && files() == filesBefore && messages.isEmpty(), "arreter pendant le decompte : pas de prise vide, pas de message", messages.joinIntoString (" / "));

    // Un décompte lent ne doit pas faire croire que le micro est muet.
    session.setBpm (50.0);
    messages.clear();
    counted.clear();
    record (12.0, 5.5, counted);
    report.check (messages.isEmpty() && session.isRecording(), "un decompte lent n'est pas un micro muet", messages.joinIntoString (" / "));
    run (4.0);
    report.check (messages.contains ("muet"), "mais apres, l'alerte marche", messages.joinIntoString (" / "));
    session.toggleRecord();
    pump (100);
    session.undo();
    session.setBpm ({});
    pump (100);
    report.check (std::abs (session.getBpm() - 100.0) < 0.001, "retour au BPM du beat");
    session.setCountIn (false);
    messages.clear();

    //==========================================================================
    report.log ("-- Boucle");
    for (auto c : voice->getClips())
        c->setMuted (true);

    auto& arrange = main.getArrange();
    session.edit->getTransport().setPosition (te::TimePosition::fromSeconds (5.1));
    session.selection.deselectAll();
    arrange.toggleLoop();
    report.check (session.isLooping() && std::abs (session.getLoop().getStart().inSeconds() - 5.0) < 0.001 && std::abs (session.getLoop().getLength().inSeconds() - 9.6) < 0.001, "la premiere fois : quatre mesures, sur un temps",
                  juce::String (session.getLoop().getStart().inSeconds(), 3) + " a " + juce::String (session.getLoop().getEnd().inSeconds(), 3));

    // Deux temps exactement : 2,0 à 3,2.
    session.setLoop ({ te::TimePosition::fromSeconds (2.0), te::TimePosition::fromSeconds (3.2) });
    double lowest = 99.0, highest = 0.0;
    session.edit->getTransport().setPosition (te::TimePosition::fromSeconds (0.0));
    heard.clear();
    session.setMetronome (true);
    session.togglePlay();
    run (0.3);
    run (6.0, [&]
    {
        const auto p = session.edit->getTransport().getPosition().inSeconds();
        lowest = juce::jmin (lowest, p);
        highest = juce::jmax (highest, p);
    });
    report.check (session.isPlaying() && lowest > 1.99 && highest < 3.22, "la lecture reste dans le passage", juce::String (lowest, 2) + " a " + juce::String (highest, 2));
    hits = getHits();
    report.check (hits.size() >= 9 && getWorstGap (hits, beat) < 0.004, "sans trou ni sursaut quand elle recommence, metronome compris", describe (hits));
    session.setMetronome (false);

    session.setLooping (false);
    run (2.5);
    pump (300);
    run (0.3);
    report.check (session.edit->getTransport().getPosition().inSeconds() > 3.3, "eteindre la boucle laisse la musique continuer", juce::String (session.edit->getTransport().getPosition().inSeconds(), 2) + " s");
    session.setLooping (true);
    run (0.5);
    pump (300);
    run (0.3);
    report.check (session.isPlaying() && session.getLoop().contains (session.edit->getTransport().getPosition()), "la rallumer ramene dedans", juce::String (session.edit->getTransport().getPosition().inSeconds(), 2) + " s");

    // Enregistrer pendant que la boucle joue : la prise continue bien après la fin du passage.
    const auto tracksClips = voice->getClips().size();
    voice->getClips().getFirst()->removeFromParent();
    session.setArmed (*voice, true);
    run (0.1);
    loopback = true;
    report.check (session.toggleRecord().wasOk() && session.isRecording(), "enregistrer pendant que la boucle joue");
    run (2.0);
    session.setLooping (false);
    session.setLooping (true);
    report.check (session.isRecording(), "toucher a la boucle ne coupe pas la prise");
    run (1.5);
    session.toggleRecord();
    pump (100);
    loopback = false;
    te::Clip* newest = nullptr;

    for (auto c : voice->getClips())
        if (newest == nullptr || c->itemID.getRawID() > newest->itemID.getRawID())
            newest = c;

    report.check (voice->getClips().size() == tracksClips && newest != nullptr && newest->getPosition().getLength().inSeconds() > 3.2, "une seule prise, entiere, plus longue que la boucle",
                  newest == nullptr ? juce::String ("rien") : juce::String (newest->getPosition().getLength().inSeconds(), 2) + " s");
    report.check (session.isLooping() && messages.isEmpty(), "la boucle est toujours allumee apres", messages.joinIntoString (" / "));

    const auto output = folder.getChildFile ("sortie.wav");
    exportAndWait (session, output);
    report.check (std::abs (load (output).getNumSamples() / rate - 24.0) < 0.1, "l'export prend toute la chanson, pas la boucle", juce::String (load (output).getNumSamples() / rate, 2) + " s");

    juce::PNGImageFormat().writeImageToStream (main.createComponentSnapshot (main.getLocalBounds(), true, 1.0f), *folder.getChildFile ("boucle.png").createOutputStream());
    main.setBounds (0, 0, 1024, 600);
    juce::PNGImageFormat().writeImageToStream (main.createComponentSnapshot (main.getLocalBounds(), true, 1.0f), *folder.getChildFile ("boucle-petite.png").createOutputStream());

    //==========================================================================
    report.log ("-- Reouverture");
    clip = nullptr;
    take = nullptr;
    session.setMetronome (true);
    session.save();
    const auto project = session.getProjectFile();
    session.openProject (project);
    pump (300);
    report.check (session.isLooping() && session.isMetronomeOn() && std::abs (session.getLoop().getStart().inSeconds() - 2.0) < 0.001, "la boucle et le metronome sont gardes dans le projet");

    // Un projet d'avant : le métronome du moteur était allumé.
    session.setMetronome (false);
    session.edit->clickTrackEnabled = true;
    session.save();
    session.openProject (project);
    pump (300);
    report.check (session.isMetronomeOn() && ! session.edit->clickTrackEnabled, "le metronome d'un ancien projet reste allume, une seule fois");

    report.log (report.failures == 0 ? "TOUT EST BON" : juce::String (report.failures) + " ECHEC(S)");
    return report.failures;
}
