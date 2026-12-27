// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
//
// L'enregistrement. Règle du fichier : une prise commencée finit toujours dans le projet, quoi qu'il arrive.
#include "Session.h"
#include "SoundLibrary.h"
#include "TakeFile.h"

namespace
{
    const juce::Identifier takeProp ("posavoixPrise"), importProp ("posavoixImport");
    constexpr double shortestTake = 0.05;           // en dessous, il n'y a rien à garder
    constexpr double beatLength = 10.0;             // un son importé plus long est sans doute un beat
    constexpr juce::int64 spaceToStart = 400ll * 1024 * 1024, spaceToContinue = 200ll * 1024 * 1024;

    juce::String clock (double seconds)
    {
        const auto s = juce::jmax (0, juce::roundToInt (seconds));
        return juce::String::formatted ("%d:%02d", s / 60, s % 60);
    }

    te::TimeRange shrunk (te::TimeRange r)      { return r.getLength().inSeconds() > 0.002 ? r.reduced (te::TimeDuration::fromSeconds (0.0005)) : r; }
    bool overlaps (te::Clip& c, te::TimeRange r) { return shrunk (c.getEditTimeRange()).overlaps (r); }
}

//==============================================================================
/** Suit chaque prise du début à la fin, et sauve celles que le moteur audio arrête ou jette de lui-même. */
struct Session::TakeKeeper  : private te::TransportControl::Listener,
                              private juce::AsyncUpdater,
                              private juce::Timer
{
    explicit TakeKeeper (Session& s) : session (s), transport (s.edit->getTransport())
    {
        transport.addListener (this);
    }

    ~TakeKeeper() override
    {
        cancelPendingUpdate();
        transport.removeListener (this);
    }

    //==============================================================================
    std::vector<LostTake> running, rescued;
    bool stopping = false;              // l'arrêt vient de nous
    te::TimePosition wantedStart;       // là où la personne a demandé la prise
    bool replacedOldTake = false;       // la dernière prise rangée en a remplacé une autre
    juce::StringArray movedSounds;      // sons importés mis à l'abri sur une autre piste

    void started()
    {
        const auto now = juce::Time::getMillisecondCounter();
        lastPosition = transport.getPosition();
        lastMove = lastSpaceCheck = now;
        reason = TakeEnd::Reason::unknown;
        silent = restarted = false;
        totalSounds = 0;
        quietFrom = lastPosition;
        movedSounds.clear();
        replacedOldTake = false;
        startTimer (100);
    }

    /** Vrai si la prise terminée n'a capté que du silence. */
    bool wasSilent() const      { return silent; }
    void forgetPending()        { cancelPendingUpdate(); }

private:
    //==============================================================================
    void recordingAboutToStart (te::InputDeviceInstance& instance, te::EditItemID target) override
    {
        const auto file = instance.getRecordingFile (target);
        running.push_back ({ file, target, instance.getPunchInTime (target), std::make_unique<TakeLock> (file) });
        restarted = true;
    }

    void recordingFinished (te::InputDeviceInstance&, te::EditItemID target, const te::Clip::Array& clips) override
    {
        const auto found = std::find_if (running.begin(), running.end(), [&] (auto& t) { return t.track == target; });

        if (found == running.end())
            return;

        auto take = std::move (*found);
        running.erase (found);

        if (! clips.isEmpty())
        {
            take.lock.reset();

            for (auto c : clips)
            {
                skipFalseStart (*c);

                // Quoi que fasse le moteur, le décompte ne fait pas partie de la prise.
                if (const auto position = c->getPosition(); position.getStart() < wantedStart - te::TimeDuration::fromSeconds (0.001) && position.getEnd() > wantedStart)
                    c->setStart (wantedStart, true, false);

                session.settleTake (*c);
            }
        }
        else if (takefile::getSeconds (take.file) < shortestTake || stoppedBeforeStarting (take))
        {
            // Arrêtée avant d'avoir commencé, par exemple pendant le décompte.
            take.lock.reset();
            take.file.deleteFile();
        }
        else
        {
            // Le moteur a jeté la prise, mais le verrou a gardé son fichier. On la remet dès qu'il a fini ce qu'il fait.
            rescued.push_back (std::move (take));
        }

        if (! stopping || ! rescued.empty())
            triggerAsyncUpdate();
    }

    /** On ne jette un fichier que s'il ne contient aucun son. */
    bool stoppedBeforeStarting (const LostTake& take) const
    {
        const auto limit = take.start + te::TimeDuration::fromSeconds (shortestTake);
        return lastPosition <= limit && transport.getPosition() <= limit
                && takefile::startsWithBlank (take.file, takefile::getSeconds (take.file) - 0.1);
    }

    /** Après un décompte, si la carte son tarde à répondre, le moteur met un long blanc au début du fichier : la voix arriverait en retard d'autant.
        La fin du fichier, elle, correspond toujours à la fin de la prise. */
    static void skipFalseStart (te::Clip& take)
    {
        if (auto wave = dynamic_cast<te::WaveAudioClip*> (&take))
        {
            const auto file = wave->getCurrentSourceFile();
            const auto position = wave->getPosition();
            const auto extra = takefile::getSeconds (file) - (position.getOffset() + position.getLength()).inSeconds();

            if (extra > 0.2 && takefile::startsWithBlank (file, extra - 0.1))
                wave->setOffset (position.getOffset() + te::TimeDuration::fromSeconds (extra));
        }
    }

    void recordingStopped (te::SyncPoint, bool) override
    {
        if (! stopping)
            triggerAsyncUpdate();
    }

    void handleAsyncUpdate() override
    {
        // Juste après avoir armé une piste, le moteur lance parfois la prise deux fois de suite. La seconde est la bonne.
        if (rescued.empty() && ! running.empty() && transport.isRecording())
            return;

        // Un disque plein arrête la prise avant qu'on ait pu le voir venir.
        if (reason == TakeEnd::Reason::unknown)
            reason = ! rescued.empty()                                                                         ? TakeEnd::Reason::deviceChanged
                     : safefile::trial.writable == 0 || safefile::getFreeSpace (session.projectFile) < spaceToContinue ? TakeEnd::Reason::diskFull
                                                                                                               : TakeEnd::Reason::unknown;
        session.finishInterruptedTake (std::exchange (rescued, {}), reason);
    }

    //==============================================================================
    void timerCallback() override
    {
        if (! transport.isRecording())
        {
            stopTimer();

            if (std::exchange (silentWarning, false) && session.onSilentMicrophone)
                session.onSilentMicrophone (false);

            return;
        }

        // Le moteur a relancé la prise un instant plus tard : si le PC s'éteint, c'est là qu'il faudra la remettre.
        if (std::exchange (restarted, false))
            session.writeLiveCopy();

        const auto now = juce::Time::getMillisecondCounter();
        session.edit->setClickTrackRange ({});      // le moteur a pu relancer la prise, et ses propres coups avec

        if (const auto position = transport.getPosition(); position != lastPosition)
        {
            lastPosition = position;
            lastMove = now;
        }
        else if (now - lastMove > 2500)
        {
            // La carte son s'est tue sans prévenir : attendre plus longtemps n'enregistrerait rien.
            reason = TakeEnd::Reason::soundStopped;
            return session.finishInterruptedTake ({}, reason);
        }

        if (now - lastSpaceCheck > 3000)
        {
            lastSpaceCheck = now;

            if (safefile::getFreeSpace (session.projectFile) < spaceToContinue)
            {
                reason = TakeEnd::Reason::diskFull;
                return session.finishInterruptedTake ({}, reason);
            }
        }

        checkMicrophone();
    }

    //==============================================================================
    /** Un micro coupé, débranché ou mal choisi n'envoie rien, ou presque rien. */
    void checkMicrophone()
    {
        const auto now = transport.getPosition();

        // Pendant le décompte, rien n'est encore enregistré.
        if (running.empty() || now <= running.front().start)
        {
            quietFrom = now;
            return;
        }

        // On écoute ce qui arrive vraiment dans le fichier de la prise.
        int sounds = 0;
        bool hasNews = false;

        for (auto& t : running)
            if (const auto recent = takefile::countSounds (t.file, quietest, t.listened); recent.has_value())
            {
                sounds += *recent;
                hasNews = true;
            }

        if (! hasNews)
            return;

        if (sounds > 0)
            quietFrom = now;

        // Un seul sursaut n'est pas une voix : c'est souvent le micro qui s'allume.
        totalSounds += sounds;
        const bool heard = totalSounds > 1;
        silent = ! heard;

        // Au milieu d'une prise, on attend plus longtemps : c'est peut-être juste un passage sans voix.
        if (const bool warn = (now - quietFrom).inSeconds() >= (heard ? 15.0 : 3.0); warn != silentWarning)
        {
            silentWarning = warn;

            if (session.onSilentMicrophone)
                session.onSilentMicrophone (warn);
        }
    }

    static constexpr float quietest = -62.0f;       // le souffle d'un micro allumé dépasse déjà ce niveau

    Session& session;
    te::TransportControl& transport;
    TakeEnd::Reason reason = TakeEnd::Reason::unknown;
    te::TimePosition lastPosition;
    juce::uint32 lastMove = 0, lastSpaceCheck = 0;

    te::TimePosition quietFrom;
    int totalSounds = 0;
    bool silent = false, silentWarning = false, restarted = false;
};

//==============================================================================
std::shared_ptr<Session::TakeKeeper> Session::createTakeKeeper()    { return std::make_shared<TakeKeeper> (*this); }

std::vector<rescue::RunningTake> Session::getRunningTakes() const
{
    std::vector<rescue::RunningTake> result;

    if (takeKeeper != nullptr)
        for (auto& t : takeKeeper->running)
            if (const auto track = te::findTrackForID (*edit, t.track))
                result.push_back ({ t.file.getRelativePathFrom (projectFile.getParentDirectory()), t.track.toString(), track->getName(), t.start.inSeconds() });

    return result;
}

//==============================================================================
void Session::markAsImported (te::Clip& clip)   { clip.state.setProperty (importProp, true, nullptr); }

bool Session::isTake (const te::Clip& clip)
{
    if (clip.state[takeProp])
        return true;

    if (clip.state.hasProperty (importProp) || SoundLibrary::isFromLibrary (clip))
        return false;

    // Un projet d'avant la version 0.6 : ses prises s'appellent « Voix 1 prise 2 », dans un fichier « Voix 1_2.wav ».
    const auto name = clip.getName();
    const auto number = name.fromLastOccurrenceOf (U (" prise "), false, false);
    const auto file = juce::File::createFileWithoutCheckingPath (clip.state[te::IDs::source].toString().replaceCharacter ('/', '\\').fromLastOccurrenceOf ("\\", false, false))
                          .getFileNameWithoutExtension().fromLastOccurrenceOf ("_", true, false);

    return name.contains (U (" prise ")) && number.isNotEmpty() && number.containsOnly ("0123456789")
            && file.startsWithChar ('_') && file.substring (1).containsOnly ("0123456789");
}

/** Vrai si une voix enregistrée ici passerait sur un beat, ou sur un son posé sur une piste sans voix. */
static bool hasSoundToProtect (const te::AudioTrack& track, te::TimePosition from)
{
    const auto& clips = track.getClips();
    const bool holdsTakes = std::any_of (clips.begin(), clips.end(), [] (auto c) { return Session::isTake (*c); });

    return std::any_of (clips.begin(), clips.end(), [&] (auto c)
    {
        return ! Session::isTake (*c) && c->getPosition().getEnd() > from + te::TimeDuration::fromSeconds (0.05)
                && (! holdsTakes || c->getPosition().getLength().inSeconds() >= beatLength);
    });
}

te::AudioTrack* Session::findRecordTrack (te::AudioTrack* wanted, bool wasChosen)
{
    if (edit == nullptr)
        return nullptr;

    const auto now = edit->getTransport().getPosition();
    const auto isForSounds = [] (te::AudioTrack& t) { return t.getClips().isEmpty() && (t.getName().trim().equalsIgnoreCase ("Beat") || SoundLibrary::isSoundTrack (t)); };

    // Une piste armée exprès, ou choisie et qui n'attend pas un beat.
    if (wanted != nullptr && ! hasSoundToProtect (*wanted, now) && (wasChosen || ! isForSounds (*wanted)))
        return wanted;

    // Sinon la première piste de voix qui a de la place à partir d'ici : on ne remplace jamais une prise sans l'avoir demandé.
    for (auto t : getTracks())
    {
        const auto& clips = t->getClips();
        const bool isForVoice = t->getName().startsWithIgnoreCase ("Voix") || std::any_of (clips.begin(), clips.end(), [] (auto c) { return isTake (*c); });

        if (isForVoice && std::none_of (clips.begin(), clips.end(), [now] (auto c) { return c->getPosition().getEnd() > now + te::TimeDuration::fromSeconds (0.05); }))
            return t;
    }

    int number = 1;
    const auto isUsed = [this] (const juce::String& name)
    {
        for (auto t : getTracks())
            if (t->getName().equalsIgnoreCase (name))
                return true;

        return false;
    };

    while (isUsed ("Voix " + juce::String (number)))
        ++number;

    edit->getUndoManager().beginNewTransaction();
    return addTrack ("Voix " + juce::String (number));
}

juce::Result Session::armForRecording (te::AudioTrack* selected)
{
    if (edit == nullptr || isRecording())
        return juce::Result::ok();

    const auto armed = getArmedTrack();
    const auto wanted = armed != nullptr ? armed : selected;
    const auto track = findRecordTrack (wanted, armed != nullptr);

    if (track == nullptr)
        return juce::Result::fail (U ("Impossible de préparer une piste pour ta voix."));

    if (track != armed)
    {
        setArmed (*track, true);

        // Le moteur garde ce changement pour plus tard. Si la prise part tout de suite, il l'arrête et la relance d'où en est la lecture :
        // avec un décompte, elle commencerait avant l'endroit voulu. À l'arrêt, on repart donc d'un moteur qui sait déjà tout.
        if (auto& transport = edit->getTransport(); ! transport.isPlaying())
        {
            transport.freePlaybackContext();
            transport.ensureContextAllocated();
        }
    }

    if (track != wanted && onRecordTrackChosen)
        onRecordTrackChosen (*track, wanted != nullptr && ! wanted->getClips().isEmpty() ? wanted : nullptr);

    return juce::Result::ok();
}

//==============================================================================
/** Range une prise sur sa piste : elle remplace l'ancienne à cet endroit, mais un son importé change de piste au lieu d'être coupé. */
void Session::settleTake (te::Clip& take)
{
    auto track = dynamic_cast<te::AudioTrack*> (take.getClipTrack());
    take.state.setProperty (takeProp, true, &edit->getUndoManager());

    if (track == nullptr)
        return;

    const auto range = take.getEditTimeRange();
    te::Clip::Array others;

    for (auto c : track->getClips())
        if (c != &take && overlaps (*c, range))
            others.add (c);

    for (auto c : others)
    {
        if (isTake (*c))
        {
            te::deleteRegion (*c, range);
            takeKeeper->replacedOldTake = true;
        }
        else
        {
            takeKeeper->movedSounds.addIfNotAlreadyThere (c->getName());
            moveToFreeTrack (*c);
        }
    }

    smoothCuts();
}

void Session::moveToFreeTrack (te::Clip& clip)
{
    const auto range = clip.getEditTimeRange();
    te::AudioTrack* target = nullptr;

    for (auto t : getTracks())
        if (target == nullptr && t != clip.getClipTrack() && SoundLibrary::isSoundTrack (*t)
             && std::none_of (t->getClips().begin(), t->getClips().end(), [&] (auto c) { return overlaps (*c, range); }))
            target = t;

    if (target == nullptr)
        target = SoundLibrary::addSoundTrack (*this);

    if (target != nullptr)
        clip.moveTo (*target);
}

//==============================================================================
void Session::prepareToRecord()
{
    auto& transport = edit->getTransport();

    // En boucle, le moteur découperait la prise en morceaux. Et la lecture pourrait repartir au début juste après le début de la prise.
    if (transport.looping)
    {
        if (transport.isPlaying())
        {
            const auto position = transport.getPosition();
            transport.stop (false, false);
            transport.setPosition (position);
        }

        transport.looping = false;
    }

    metronome.stopCounting();

    if (hasCountIn() && ! transport.isPlaying())
        metronome.countIn (transport.getPosition(), edit->getNumCountInBeats());
}

juce::Result Session::toggleRecord()
{
    if (edit == nullptr)
        return juce::Result::ok();

    if (isExporting())
        return juce::Result::fail (U ("Attends la fin de l'export avant d'enregistrer."));

    if (isRecording())
        return finishTake();

    if (getSelectedInput() == nullptr)
        return juce::Result::fail (U ("Aucun micro trouvé. Branche ton micro puis choisis-le dans « Audio »."));

    if (getArmedTrack() == nullptr)
        return juce::Result::fail (U ("Clique d'abord sur le bouton rouge de la piste où tu veux enregistrer."));

    // Même une piste armée exprès : une voix ne remplace jamais un beat.
    if (const auto r = armForRecording (nullptr); r.failed())
        return r;

    if (const auto r = getAudioFolder().createDirectory(); r.failed())
        return juce::Result::fail (U ("Le dossier du projet n'est plus accessible : ") + projectFile.getParentDirectory().getFullPathName());

    if (const auto free = safefile::getFreeSpace (projectFile); free < spaceToStart)
        return juce::Result::fail (U ("Il ne reste que ") + safefile::describeSize (free) + U (" sur ton disque : c'est trop peu pour enregistrer sans risque. ")
                                     + U ("Libère un peu de place (au moins ") + safefile::describeSize (spaceToStart) + U ("), puis réessaie."));

    auto& transport = edit->getTransport();
    prepareToRecord();
    takeKeeper->wantedStart = transport.getPosition();
    transport.record (false);
    edit->setClickTrackRange ({});      // les coups du décompte viennent de notre métronome, calé sur le beat

    if (! transport.isRecording())
        return juce::Result::fail (U ("L'enregistrement n'a pas pu démarrer. Vérifie le micro dans « Audio »."));

    takeKeeper->started();
    writeLiveCopy();        // si le PC s'éteint, on saura où remettre cette prise
    return juce::Result::ok();
}

/** Une prise terminée est tout de suite à l'abri. */
juce::Result Session::saveTake()
{
    // Le moteur remet les clips dans l'ordre juste après : on resauve pour que le projet ne semble pas modifié.
    juce::MessageManager::callAsync ([weak = juce::WeakReference<Session> (this), file = projectFile]
    {
        if (weak != nullptr && weak->projectFile == file && ! weak->isRecording())
            weak->save();
    });

    return save();
}

juce::Result Session::finishTake()
{
    {
        const juce::ScopedValueSetter<bool> stopping (takeKeeper->stopping, true);
        edit->getUndoManager().beginNewTransaction();       // un seul Ctrl+Z annule toute la prise
        edit->getTransport().stop (false, false);
    }

    const auto saved = saveTake();

    if (saved.failed())
        return juce::Result::fail (U ("Ta prise est bien sur la piste, mais le projet n'a pas pu être enregistré. ") + saved.getErrorMessage()
                                     + U (" Ensuite, fais Ctrl+S avant de fermer Posavoix."));

    if (takeKeeper->running.empty() && takeKeeper->rescued.empty() && onTakeSaved)
        onTakeSaved ({ takeKeeper->replacedOldTake, takeKeeper->wasSilent(), takeKeeper->movedSounds });

    return saved;
}

te::Clip::Ptr Session::restoreTake (const LostTake& take, const juce::String& trackName)
{
    auto track = dynamic_cast<te::AudioTrack*> (te::findTrackForID (*edit, take.track));

    if (track == nullptr)
        track = addTrack (trackName.isNotEmpty() ? trackName : U ("Prise retrouvée"));

    if (track == nullptr)
        return {};

    engine.getAudioFileManager().forceFileUpdate (te::AudioFile (engine, take.file));
    int number = 1;

    for (auto c : track->getClips())
        number += isTake (*c) ? 1 : 0;

    const auto clip = insertClip (*track, take.file, track->getName() + U (" prise ") + juce::String (number), take.start);

    if (clip != nullptr)
        settleTake (*clip);

    return clip;
}

void Session::finishInterruptedTake (std::vector<LostTake> lost, TakeEnd::Reason reason)
{
    if (edit == nullptr)
        return;

    auto& transport = edit->getTransport();
    TakeEnd end;
    end.reason = reason;

    {
        const juce::ScopedValueSetter<bool> stopping (takeKeeper->stopping, true);
        edit->getUndoManager().beginNewTransaction();

        if (transport.isRecording() || transport.isPlaying())
            transport.stop (false, false);
    }

    // Ce que le moteur a jeté pendant qu'on l'arrêtait compte aussi.
    for (auto& t : std::exchange (takeKeeper->rescued, {}))
        lost.push_back (std::move (t));

    for (auto& t : lost)
        if (restoreTake (t, {}) == nullptr)
            end.unreadable = t.file;

    takeKeeper->forgetPending();

    // La prise posée, pour dire où elle est.
    for (auto track : getTracks())
        for (auto c : track->getClips())
            if (isTake (*c) && c->getPosition().getEnd() > te::TimePosition() && (lost.empty() ? isArmed (*track) : c->getCurrentSourceFile() == lost.back().file))
            {
                end.track = track->getName();
                end.seconds = c->getPosition().getLength().inSeconds();
            }

    end.saved = saveTake();
    refreshInputs();

    if (onTakeInterrupted)
        onTakeInterrupted (end);
}

juce::String Session::TakeEnd::explain() const
{
    juce::String text;

    switch (reason)
    {
        case Reason::deviceChanged: text = U ("Le micro ou le casque a changé pendant l'enregistrement (débranché ?), alors la prise s'est arrêtée."); break;
        case Reason::soundStopped:  text = U ("La carte son ne répond plus (casque ou micro débranché ?), alors j'ai arrêté la prise."); break;
        case Reason::diskFull:      text = U ("Ton disque est presque plein, alors j'ai arrêté la prise avant qu'elle s'abîme."); break;
        case Reason::unknown:       text = U ("L'enregistrement s'est arrêté tout seul."); break;
    }

    if (unreadable != juce::File())
        text << U ("\n\nLe son est gardé dans ce fichier, mais il n'a pas pu être posé sur la piste :\n") << unreadable.getFullPathName();
    else if (seconds > 0.0)
        text << U ("\n\nRien n'est perdu : ta prise (") << clock (seconds) << U (") est gardée sur « ") << track << U (" ».");

    if (saved.failed())
        text << U ("\n\nPar contre, le projet n'a pas pu être enregistré. ") << saved.getErrorMessage() << U (" Ensuite, fais Ctrl+S avant de fermer Posavoix.");

    switch (reason)
    {
        case Reason::deviceChanged:
        case Reason::soundStopped:  text << U ("\n\nRebranche ton matériel, vérifie-le dans « Audio », puis continue."); break;
        case Reason::diskFull:      text << U ("\n\nLibère de la place sur le disque avant de continuer."); break;
        case Reason::unknown:       break;
    }

    return text;
}
