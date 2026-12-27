// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
//
// Les fichiers d'un projet : le créer, l'ouvrir, l'enregistrer, et garder à l'abri le travail pas encore enregistré.
#include "Session.h"

//==============================================================================
/** Met le travail à l'abri pendant qu'on travaille : quelques secondes après un changement, et au plus tard toutes les 15 secondes. */
struct Session::AutoSaver  : private juce::Timer
{
    explicit AutoSaver (Session& s) : session (s)       { startTimer (1000); }
    void timerCallback() override                       { session.updateTempo(); session.autoSave(); }
    Session& session;
};

void Session::autoSave()
{
    if (edit == nullptr || isExporting() || ! hasUnsavedChanges())
        return;

    const auto change = edit->getTimeOfLastChange();

    if (change == live.change && ! live.failed)
        return;

    // On attend la fin du geste, sans attendre trop longtemps.
    const auto sinceWritten = juce::Time::getMillisecondCounter() - live.written;

    if (sinceWritten > 15000 || (! live.failed && (juce::Time::getCurrentTime() - change).inSeconds() > 1.5))
        writeLiveCopy();
}

void Session::writeLiveCopy (bool andWait)
{
    if (edit == nullptr)
        return;

    makeAudioPathsRelative();

    // Demander leurs réglages aux plugins VST3 peut faire hoqueter le son : on attend qu'il soit arrêté.
    if (! isPlaying())
        edit->flushState();

    live.change = edit->getTimeOfLastChange();
    live.written = juce::Time::getMillisecondCounter();

    auto job = [weak = juce::WeakReference<Session> (this), state = edit->state.createCopy(), takes = getRunningTakes(), target = rescue::getLiveFile (projectFile)]
    {
        const auto xml = state.createXml();
        rescue::write (*xml, takes);
        const auto result = safefile::write (target, xml->toString());

        juce::MessageManager::callAsync ([weak, result, target]
        {
            if (weak == nullptr || rescue::getLiveFile (weak->projectFile) != target)
                return;

            const bool wasFailing = std::exchange (weak->live.failed, result.failed());

            if (result.failed() && ! wasFailing && weak->onAutoSaveFailed)
                weak->onAutoSaveFailed (result.getErrorMessage());
        });
    };

    if (andWait)
        job();
    else
        livePool.addJob (std::move (job));
}

void Session::removeLiveCopy()
{
    livePool.removeAllJobs (false, 20000);
    rescue::getLiveFile (projectFile).deleteFile();
    live = { edit != nullptr ? edit->getTimeOfLastChange() : juce::Time(), juce::Time::getMillisecondCounter(), false };
}

//==============================================================================
static std::unique_ptr<te::Edit> loadEdit (te::Engine& engine, const juce::XmlElement& xml, const juce::File& file)
{
    const auto state = te::updateLegacyEdit (juce::ValueTree::fromXml (xml));

    if (! state.hasType (te::IDs::EDIT))
        return {};

    auto id = te::ProjectItemID::fromProperty (state, te::IDs::projectID);

    if (! id.isValid())
        id = te::ProjectItemID::createNewID (0);

    return te::Edit::createEdit ({ engine, state, id, te::Edit::forEditing, nullptr, te::Edit::getDefaultNumUndoLevels(), [file] { return file; }, {} });
}

juce::Result Session::createProject (const juce::File& parentFolder, const juce::String& name)
{
    const auto legalName = juce::File::createLegalFileName (name.trim());

    if (legalName.isEmpty())
        return juce::Result::fail (U ("Le nom du projet est vide."));

    const auto folder = parentFolder.getChildFile (legalName);

    if (folder.exists())
        return juce::Result::fail (U ("Un projet porte déjà ce nom : ") + legalName);

    const auto file = folder.getChildFile (legalName + fileExtension);

    if (auto r = folder.getChildFile ("Audio").createDirectory(); r.failed())
        return juce::Result::fail (U ("Impossible de créer le projet. ") + safefile::explainFailure (file));

    auto newEdit = te::createEmptyEdit (engine, file);

    // On vérifie que le disque accepte le fichier avant de quitter le projet ouvert.
    const auto written = newEdit != nullptr ? safefile::write (file, newEdit->state.createXml()->toString()) : juce::Result::fail (U ("Le moteur audio ne répond pas."));

    if (written.failed())
    {
        newEdit.reset();
        folder.deleteRecursively();     // on vient de le créer, il est vide
        return juce::Result::fail (U ("Impossible de créer le projet. ") + written.getErrorMessage());
    }

    close();
    attachNewEdit (std::move (newEdit), file);

    for (auto t : getTracks())
        edit->deleteTrack (t);

    addTrack ("Beat");
    addTrack ("Voix 1");

    if (const auto result = save(); result.failed())
        return result;

    // Un projet neuf suit ensuite le même chemin qu'un projet rouvert : rien à annuler, rien à enregistrer.
    return openProject (file);
}

juce::Result Session::openProject (const juce::File& file)
{
    if (! file.existsAsFile())
        return juce::Result::fail (U ("Ce projet n'existe plus : ") + file.getFullPathName());

    // Un fichier abîmé ne doit pas remplacer le projet en cours.
    const auto xml = rescue::read (file);

    if (xml == nullptr)
        return juce::Result::fail (U ("Ce fichier n'est pas un projet Posavoix, ou il est abîmé : ") + file.getFileName());

    return open (*xml, file);
}

juce::Result Session::open (const juce::XmlElement& xml, const juce::File& file)
{
    auto newEdit = loadEdit (engine, xml, file);

    if (newEdit == nullptr)
        return juce::Result::fail (U ("Impossible d'ouvrir ce projet : ") + file.getFileName());

    close();

    for (auto& folder : { file.getParentDirectory(), file.getSiblingFile ("Audio"), rescue::getFolder (file) })
        safefile::removeLeftovers (folder);

    attachNewEdit (std::move (newEdit), file);

    // Des sons rangés ailleurs dans le dossier du projet : inutile de déranger pour ça.
    if (const auto missing = sounds::findMissing (*edit); ! missing.empty())
    {
        const auto found = sounds::search (missing, file.getParentDirectory(), getProjectName(), false, {});

        for (size_t i = 0; i < missing.size(); ++i)
            if (found[i] != juce::File())
                sounds::replace (*edit, missing[i].file, found[i]);
    }

    edit->getUndoManager().clearUndoHistory();
    edit->resetChangedStatus();
    openedAt = juce::Time::getMillisecondCounter();
    live = { edit->getTimeOfLastChange(), openedAt, false };
    autoSaver = std::make_shared<AutoSaver> (*this);

    // La jumelle d'un projet d'avant, ou d'une copie : elle n'existe pas encore.
    if (const auto twin = rescue::getTwinFile (file); ! twin.existsAsFile())
        livePool.addJob ([text = xml.toString(), twin] { juce::ignoreUnused (safefile::write (twin, text)); });

    if (onProjectOpened)
        onProjectOpened();

    return juce::Result::ok();
}

juce::Result Session::recoverProject (const juce::File& file, const juce::File& copy, Recovered& recovered)
{
    const auto xml = rescue::read (copy);

    if (xml == nullptr)
        return juce::Result::fail (U ("Cette copie est abîmée : ") + copy.getFileName());

    const auto takes = rescue::takeOut (*xml);

    // La version remplacée reste dans « Secours » : récupérer ne doit rien faire perdre non plus.
    if (rescue::read (file) != nullptr)
    {
        if (const auto kept = rescue::keep (file, file, true); kept.failed())
            return kept;
    }
    else
    {
        rescue::keepDamaged (file);
    }

    if (const auto opened = open (*xml, file); opened.failed())
        return opened;

    for (auto& t : takes)
    {
        const auto audio = file.getParentDirectory().getChildFile (t.file);

        // Le fichier d'une prise coupée annonce une durée trop courte.
        if (takefile::isInterrupted (audio))
            juce::ignoreUnused (takefile::repair (audio));

        if (takefile::getSeconds (audio) < 0.05)
            continue;

        if (const auto clip = restoreTake ({ audio, te::EditItemID::fromString (t.track), te::TimePosition::fromSeconds (t.start), nullptr }, t.trackName))
        {
            recovered.takeTrack = clip->getClipTrack()->getName();
            recovered.takeSeconds = clip->getPosition().getLength().inSeconds();
        }
    }

    edit->getUndoManager().clearUndoHistory();
    return save();
}

void Session::attachNewEdit (std::unique_ptr<te::Edit> newEdit, const juce::File& file)
{
    projectFile = file;
    edit = std::move (newEdit);
    edit->playInStopEnabled = true;     // le vu-mètre du micro marche aussi à l'arrêt
    getAudioFolder().createDirectory();

    edit->getTransport().ensureContextAllocated();

    // Le métronome d'un projet d'avant la version 0.6 était celui du moteur.
    if (edit->clickTrackEnabled)
        setMetronome (true);

    edit->clickTrackEnabled = false;
    setMetronome (isMetronomeOn());
    metronome.attach (edit.get());
    updateTempo();
    keyWatcher = createKeyWatcher();
    takeKeeper = createTakeKeeper();
    refreshInputs();
}

void Session::close()
{
    if (edit == nullptr)
        return;

    // L'interface arrête la prise avant d'arriver ici : simple sécurité.
    if (isRecording())
        juce::ignoreUnused (finishTake());

    stopFindingKey();
    autoSaver.reset();
    takeKeeper.reset();
    keyWatcher.reset();

    // En pratique l'interface attend la fin de l'export avant d'arriver ici : simple sécurité.
    cancelExport();

    while (isExporting())
        juce::MessageManager::getInstance()->runDispatchLoopUntil (5);

    metronome.attach (nullptr);

    if (onProjectClosing)
        onProjectClosing();

    // Un travail non enregistré n'est pas jeté : il va avec les anciennes versions.
    livePool.removeAllJobs (false, 20000);

    if (hasUnsavedChanges() && projectFile.getParentDirectory().isDirectory())
    {
        writeLiveCopy (true);
        juce::ignoreUnused (rescue::setAside (projectFile));
    }

    removeLiveCopy();

    selection.deselectAll();
    copiedClip = {};
    edit->getTransport().stop (false, true);
    edit.reset();
    engine.getAudioFileManager().releaseAllFiles();     // le dossier redevient libre, au plus tard quelques secondes après
    projectFile = juce::File();
}

//==============================================================================
juce::Result Session::save()
{
    if (edit == nullptr)
        return juce::Result::fail (U ("Aucun projet ouvert."));

    if (! projectFile.getParentDirectory().isDirectory())
        return juce::Result::fail (U ("Le dossier du projet n'est plus là : ") + projectFile.getParentDirectory().getFullPathName()
                                     + U ("\n\nS'il est sur une clé USB ou un autre disque, rebranche-le. Si tu l'as déplacé ou renommé, remets-le à sa place, puis refais Ctrl+S."));

    makeAudioPathsRelative();
    edit->flushState();     // les réglages gardés par les plugins VST3
    const auto xml = edit->state.createXml();

    if (xml == nullptr)
        return juce::Result::fail (U ("La sauvegarde a échoué."));

    const auto content = xml->toString();

    // De temps en temps, l'ancienne version est gardée avant d'être remplacée.
    if (rescue::isTimeForAVersion (projectFile))
        juce::ignoreUnused (rescue::keep (projectFile, projectFile, true));

    if (const auto written = safefile::write (projectFile, content); written.failed())
        return juce::Result::fail (U ("Ton projet n'a pas pu être enregistré. ") + written.getErrorMessage());

    edit->resetChangedStatus();
    juce::ignoreUnused (safefile::write (rescue::getTwinFile (projectFile), content));
    removeLiveCopy();
    return juce::Result::ok();
}

juce::Result Session::saveCopyAs (const juce::String& newName)
{
    if (auto r = save(); r.failed())
        return r;

    const auto legalName = juce::File::createLegalFileName (newName.trim());
    const auto source = projectFile.getParentDirectory();
    const auto target = source.getSiblingFile (legalName);

    if (legalName.isEmpty())
        return juce::Result::fail (U ("Le nom du projet est vide."));

    if (target.exists())
        return juce::Result::fail (U ("Un projet porte déjà ce nom : ") + legalName);

    // Les copies de secours restent avec l'original.
    juce::Array<juce::File> files;
    juce::int64 size = 0;

    for (auto& f : source.findChildFiles (juce::File::findFiles, true))
        if (! f.isAChildOf (rescue::getFolder (projectFile)))
        {
            files.add (f);
            size += f.getSize();
        }

    if (const auto free = safefile::getFreeSpace (target); free < size + 20 * 1024 * 1024)
        return juce::Result::fail (U ("Il n'y a pas assez de place pour copier ce projet : il pèse ") + safefile::describeSize (size)
                                     + U (" et il reste ") + safefile::describeSize (free) + U (" sur le disque."));

    const auto newFile = target.getChildFile (legalName + fileExtension);

    for (auto& f : files)
    {
        const auto copied = f == projectFile ? newFile : target.getChildFile (f.getRelativePathFrom (source));

        if (const auto r = safefile::copy (f, copied); r.failed())
        {
            target.deleteRecursively();     // une copie incomplète serait un piège. Le projet d'origine n'a pas bougé.
            return juce::Result::fail (U ("La copie du projet a échoué. ") + r.getErrorMessage());
        }
    }

    return openProject (newFile);
}

bool Session::hasUnsavedChanges() const
{
    if (edit == nullptr)
        return false;

    // Le moteur n'apprend les changements qu'un instant après : sans cela, fermer juste après un import ne demanderait rien.
    edit->getUndoManager().dispatchPendingMessages();

    // Un plugin VST3 annonce souvent des « changements » juste après son ouverture : ce ne sont pas ceux de l'utilisateur.
    if (juce::Time::getMillisecondCounter() - openedAt < 1500 && ! edit->getUndoManager().canUndo())
        for (auto track : getTracks())
            if (! track->pluginList.getPluginsOfType<te::ExternalPlugin>().isEmpty())
            {
                edit->resetChangedStatus();
                break;
            }

    return edit->hasChangedSinceSaved();
}

void Session::settleChanges()
{
    if (edit == nullptr)
        return;

    // Un plugin VST3 ne signale un réglage qu'une demi-seconde après : on va chercher ce qu'il n'a pas encore dit.
    for (auto track : getTracks())
        for (auto plugin : track->pluginList.getPluginsOfType<te::ExternalPlugin>())
            edit->flushPluginStateIfNeeded (*plugin);

    edit->getUndoManager().dispatchPendingMessages();
}

void Session::makeAudioPathsRelative()
{
    const auto folder = projectFile.getParentDirectory();

    for (auto track : getTracks())
        for (auto clip : track->getClips())
            if (auto wave = dynamic_cast<te::WaveAudioClip*> (clip))
                if (const auto path = wave->state[te::IDs::source].toString(); juce::File::isAbsolutePath (path))
                    if (const juce::File f (path); f.isAChildOf (folder))
                        wave->state.setProperty (te::IDs::source, f.getRelativePathFrom (folder), nullptr);

    sounds::rememberSizes (*edit);
}
