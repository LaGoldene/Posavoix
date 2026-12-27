// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
//
// Test des sons livrés et de l'écoute : Posavoix.exe --selftest-sons <dossier>
#include "TestTools.h"
#include "KeyView.h"

using namespace test;

int runSoundTest (const juce::File& folder)
{
    folder.deleteRecursively();
    folder.createDirectory();
    Report report (folder.getChildFile ("resultats.txt"));
    const auto text = [] (double v, int digits = 2) { return juce::String (v, digits); };

    //==========================================================================
    report.log ("-- Les sons livres");
    {
        juce::StringArray ids, names, bad;
        const auto& sounds = SoundLibrary::getSounds();
        const auto& categories = SoundLibrary::getCategories();

        for (auto& s : sounds)
        {
            ids.addIfNotAlreadyThere (s.id);
            names.addIfNotAlreadyThere (s.name, true);

            if (s.name.isEmpty() || s.name.length() > 26 || s.name != s.name.trim() || juce::File::createLegalFileName (s.name) != s.name
                 || s.words.isEmpty() || s.shape.size() != 72 || SoundLibrary::search (s.name, s.category).empty()
                 || std::none_of (categories.begin(), categories.end(), [&] (auto& c) { return c.id == s.category; }))
                bad.add (s.id);
        }

        report.check (sounds.size() == 71 && ids.size() == 71 && names.size() == 71 && bad.isEmpty(), "71 sons, tous bien ranges, aux noms differents",
                      juce::String (sounds.size()) + " sons, " + juce::String (categories.size()) + " familles " + bad.joinIntoString (", "));
        juce::StringArray small;

        for (auto& c : categories)
            if (SoundLibrary::search ({}, c.id).size() < 6)
                small.add (c.id);

        report.check (categories.size() == 8 && small.isEmpty(), "au moins six sons par famille", small.joinIntoString (", "));

        juce::StringArray unreadable, loud, clicks, seams;
        float highest = 0.0f;

        for (auto& s : sounds)
        {
            double r = 0.0;
            const auto b = SoundLibrary::load (s, r);
            const auto n = b.getNumSamples();

            if (r != 44100.0 || b.getNumChannels() != 2 || std::abs (n / 44100.0 - s.seconds) > 0.02 || n < 1000)
            {
                unreadable.add (s.id);
                continue;
            }

            const auto peak = b.getMagnitude (0, n);
            highest = juce::jmax (highest, peak);

            // Le reste (volume perçu, crête entre deux valeurs, spectre) est mesuré par outils/controle_sons.py.
            if (peak > 0.891f || peak < 0.08f)
                loud.add (s.id + " " + text (juce::Decibels::gainToDecibels (peak), 1) + " dB");

            for (int c = 0; c < 2; ++c)
            {
                const auto d = b.getReadPointer (c);

                if (! s.loops && (std::abs (d[0]) > 0.02f * peak || std::abs (d[n - 1]) > 0.005f * peak))
                    clicks.addIfNotAlreadyThere (s.id);

                if (s.loops)
                {
                    float step = 0.0f;

                    for (int i = 1; i < n; ++i)
                        step = juce::jmax (step, std::abs (d[i] - d[i - 1]));

                    if (std::abs (d[0] - d[n - 1]) > step)
                        seams.addIfNotAlreadyThere (s.id);
                }
            }
        }

        report.check (unreadable.isEmpty(), "chaque son se lit, en stereo, a la bonne duree", unreadable.joinIntoString (", "));
        report.check (loud.isEmpty(), "aucun son ne sature ni n'est inaudible", "crete la plus haute " + text (juce::Decibels::gainToDecibels (highest), 1) + " dB " + loud.joinIntoString (", "));
        report.check (clicks.isEmpty(), "aucun son ne claque au debut ni a la fin", clicks.joinIntoString (", "));
        report.check (seams.isEmpty(), "les ambiances en boucle se raccordent", seams.joinIntoString (", "));
    }

    //==========================================================================
    report.log ("-- Chercher");
    {
        auto has = [] (const juce::String& words, const char* id, const juce::String& category = {})
        {
            const auto found = SoundLibrary::search (words, category);
            return std::any_of (found.begin(), found.end(), [&] (auto s) { return s->id == id; });
        };

        report.check (SoundLibrary::search ({}, {}).size() == 71 && SoundLibrary::search ("   ", {}).size() == 71, "recherche vide : tout");
        report.check (has ("montee", "montee-souffle") && has (U ("MONTÉE"), "montee-souffle") && has (U ("cœur"), "battement-coeur") && has ("coeur", "battement-coeur"), "accents, majuscules et ligatures ne comptent pas");
        report.check (has (U ("sirènes"), "sirene") && has ("808 grosse", "grosse-caisse-808") && has (U ("cloche d'église"), "cloche-eglise"), "pluriel, ordre des mots, apostrophe");
        report.check (has ("riser", "montee-souffle") && has ("whoosh", "souffle-rapide") && has ("airhorn", "klaxon-dancehall") && has ("kick", "grosse-caisse-seche") && has ("vinyl", "vinyle"),
                      "les mots anglais courants marchent aussi");
        report.check (SoundLibrary::search ("xyzabc", {}).empty() && ! has ("pluie", "pluie", "batterie"), "rien d'invente, et la famille choisie est respectee");
        auto first = SoundLibrary::getSounds().front();
        report.check (SoundLibrary::fromDragText (SoundLibrary::toDragText (first)) != nullptr && SoundLibrary::fromDragText ("autre chose") == nullptr
                        && SoundLibrary::fromDragText ("posavoix-son:inconnu") == nullptr, "un son tire a la souris est reconnu, le reste est ignore");
    }

    //==========================================================================
    report.log ("-- Ecouter");
    {
        SimulatedStudio studio (folder);
        PreviewPlayer player (studio.engine.getDeviceManager().deviceManager);
        const auto makeTone = [] (double frequency)
        {
            juce::AudioBuffer<float> b (1, 44100 * 2);

            for (int i = 0; i < b.getNumSamples(); ++i)
                b.setSample (0, i, 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * frequency * i / 44100.0) * juce::jmin (1.0f, (float) i / 400.0f));

            return b;
        };

        juce::AudioBuffer<float> out (2, 48000 * 2);
        auto render = [&] (int from, int num)
        {
            for (int i = from; i < from + num; i += 480)
            {
                float* channels[] = { out.getWritePointer (0, i), out.getWritePointer (1, i) };
                player.fill (channels, 2, 480, 48000.0);
            }
        };

        auto worstJump = [&] (int from, int num)
        {
            float worst = 0.0f;

            for (int i = from + 2; i < from + num; ++i)
                worst = juce::jmax (worst, std::abs (out.getSample (0, i) - 2.0f * out.getSample (0, i - 1) + out.getSample (0, i - 2)));

            return worst;
        };

        player.play (makeTone (220.0), 44100.0);
        render (0, 24000);
        const auto calm = worstJump (4800, 19200);
        const auto level = out.getMagnitude (0, 4800, 19200);
        player.play (makeTone (330.0), 44100.0);
        render (24000, 24000);
        player.stop();
        render (48000, 24000);
        const auto silentAfter = out.getMagnitude (0, 48000 + 1000, 20000);
        report.check (std::abs (level - 0.5f) < 0.01f, "un son s'ecoute a son niveau", text (level, 3));
        report.check (worstJump (0, 72000) < calm * 3.0f, "changer de son ou arreter ne claque pas", "ecart " + text (worstJump (0, 72000), 5) + ", normal " + text (calm, 5));
        report.check (silentAfter == 0.0f && ! player.isPlaying(), "l'arret fait vraiment silence");
        player.play (makeTone (220.0), 44100.0);
        player.setVolumeDb (-6.0f);
        render (0, 48000);
        report.check (std::abs (out.getMagnitude (0, 9600, 30000) - 0.2506f) < 0.01f && std::abs (player.getPosition() - 0.5) < 0.01, "le volume d'ecoute et l'avancement sont justes", text (player.getPosition(), 3));
        render (0, 48000);
        render (0, 4800);
        report.check (! player.isPlaying(), "l'ecoute se termine toute seule");
        const auto chord = PreviewPlayer::makeChord ({ 9, true }, 44100.0);
        report.check (chord.getMagnitude (0, chord.getNumSamples()) < 0.9f && chord.getMagnitude (0, chord.getNumSamples()) > 0.1f && std::abs (chord.getSample (0, chord.getNumSamples() - 1)) < 0.001f, "l'accord ne sature pas et finit en douceur",
                      text (chord.getMagnitude (0, chord.getNumSamples())));
    }

    //==========================================================================
    report.log ("-- Poser sur le morceau");
    {
        SimulatedStudio studio (folder);
        Session session (studio.engine);
        session.createProject (folder, "Sons");
        pump (900);
        auto at = [] (double s) { return te::TimePosition::fromSeconds (s); };
        auto undo = [&] { session.undo(); pump (60); };
        auto trackNames = [&] { juce::StringArray s; for (auto t : session.getTracks()) s.add (t->getName() + ":" + juce::String (t->getClips().size())); return s.joinIntoString (" "); };
        const auto rain = SoundLibrary::find ("pluie"), hit = SoundLibrary::find ("impact-cinema"), clap = SoundLibrary::find ("clap");
        te::Clip::Ptr clip;
        const auto empty = trackNames();

        report.check (SoundLibrary::addTo (session, *rain, nullptr, at (1.0), clip).wasOk() && clip != nullptr && clip->getClipTrack()->getName() == "Sons" && session.getTracks().size() == 3, "sans piste choisie : une piste « Sons » est creee", trackNames());
        report.check (clip != nullptr && std::abs (clip->getPosition().getStart().inSeconds() - 1.0) < 1.0e-6 && std::abs (clip->getPosition().getLength().inSeconds() - 12.0) < 0.001 && SoundLibrary::isFromLibrary (*clip), "au bon endroit, a la bonne longueur");
        clip = nullptr;
        undo();
        report.check (trackNames() == empty, "un seul Ctrl+Z enleve le son et sa piste", trackNames());
        session.redo();
        pump (60);
        SoundLibrary::addTo (session, *hit, nullptr, at (3.0), clip);
        report.check (clip->getClipTrack()->getName() == "Sons 2" && session.getTracks().size() == 4, "place deja prise : une deuxieme piste, rien ne se superpose", trackNames());
        SoundLibrary::addTo (session, *hit, nullptr, at (20.0), clip);
        report.check (clip->getClipTrack()->getName() == "Sons" && session.getTracks().size() == 4, "place libre : la premiere piste « Sons » sert a nouveau", trackNames());
        report.check (session.getAudioFolder().findChildFiles (juce::File::findFiles, false, U ("Impact cinéma*")).size() == 1, "un son pose deux fois ne prend la place que d'un fichier");
        auto beat = session.getTracks()[0];
        SoundLibrary::addTo (session, *clap, beat, at (2.0), clip);
        report.check (clip->getClipTrack() == beat, "tire sur une piste libre : il reste sur cette piste", trackNames());
        SoundLibrary::addTo (session, *clap, beat, at (2.1), clip);
        report.check (clip->getClipTrack() != beat && beat->getClips().size() == 1, "tire sur une place prise : il va sur une piste « Sons »", trackNames());
        report.check (KeyView::getSources (session).empty(), "un bruitage n'est jamais propose pour chercher la tonalite");

        // Le son exporté est bien celui de la bibliothèque.
        const auto file = folder.getChildFile ("export.wav");
        exportAndWait (session, file);
        const auto out = load (file);
        double r = 0.0;
        const auto original = SoundLibrary::load (*hit, r);
        float worst = out.getNumSamples() > 0 ? 0.0f : 99.0f;
        double same = 0.0, energy = 0.0;
        const auto master = juce::Decibels::decibelsToGain (session.edit->getMasterVolumePlugin()->getVolumeDb());

        for (int i = 0; i < original.getNumSamples() - 500 && 20 * 44100 + i < out.getNumSamples(); ++i)
        {
            const auto a = original.getSample (0, i), b = out.getSample (0, 20 * 44100 + i);
            same += a * b;
            energy += a * a;
            // Le volume général d'un projet neuf est à -3 dB, pour laisser de la place au mélange.
            worst = juce::jmax (worst, std::abs (a * master - b));
        }

        report.check (energy > 0.0 && std::abs (same / energy / master - 1.0) < 0.001 && worst < 0.001f, "le son exporte est celui de la bibliotheque", "ecart " + text (worst, 5) + ", volume general " + text (juce::Decibels::gainToDecibels (master)) + " dB");

        // Un autre fichier du même nom n'est jamais remplacé.
        const auto mine = session.getAudioFolder().getChildFile ("Clap.wav");
        const auto other = session.getAudioFolder().getChildFile ("Laser.wav");
        writeWav (other, makeClicks (2));
        const auto before = other.getSize();
        SoundLibrary::addTo (session, *SoundLibrary::find ("laser"), nullptr, at (40.0), clip);
        report.check (mine.existsAsFile() && other.getSize() == before && dynamic_cast<te::WaveAudioClip&> (*clip).getCurrentSourceFile().getFileName() == "Laser 2.wav", "un fichier du meme nom, deja la, n'est jamais ecrase");

        // Déplacer, couper : l'attaque reste entière, et seul un bord coupé reçoit un petit fondu.
        SoundLibrary::addTo (session, *SoundLibrary::find ("cymbale"), nullptr, at (50.0), clip);
        auto& wave = dynamic_cast<te::WaveAudioClip&> (*clip);
        session.setClipPosition (*clip, { { at (51.0), clip->getPosition().getLength() }, {} });
        const auto whole = std::pair (wave.getFadeIn().inSeconds(), wave.getFadeOut().inSeconds());
        session.setClipPosition (*clip, Session::getTrimmedPosition (wave, false, at (52.0)));
        report.check (whole.first == 0.0 && whole.second == 0.0 && wave.getFadeIn().inSeconds() == 0.0 && wave.getFadeOut().inSeconds() > 0.0029, "l'attaque reste entiere, un bord coupe est adouci",
                      text (whole.first, 4) + " " + text (whole.second, 4) + " -> " + text (wave.getFadeIn().inSeconds(), 4) + " " + text (wave.getFadeOut().inSeconds(), 4));

        clip = nullptr;
        const auto names = trackNames();
        session.save();
        session.openProject (session.getProjectFile());
        pump (900);
        const auto reopened = dynamic_cast<te::WaveAudioClip*> (session.getTracks()[2]->getClips().getFirst());
        report.check (reopened != nullptr && reopened->getFadeIn().inSeconds() == 0.0, "l'attaque reste entiere apres reouverture");
        report.check (trackNames() == names && ! session.hasUnsavedChanges() && KeyView::getSources (session).empty(), "tout est garde a la reouverture", trackNames());
        SoundLibrary::addTo (session, *clap, nullptr, at (60.0), clip);
        report.check (clip->getClipTrack()->getName() == "Sons", "et la piste « Sons » est reconnue");
        clip->getClipTrack()->setName ("Bruitages");
        SoundLibrary::addTo (session, *clap, nullptr, at (62.0), clip);
        report.check (clip->getClipTrack()->getName() == "Bruitages", "meme si on la renomme");
        clip = nullptr;
    }

    report.log (report.failures == 0 ? "RESULTAT : tout est bon" : "RESULTAT : " + juce::String (report.failures) + " echec(s)");
    return report.failures == 0 ? 0 : 1;
}
