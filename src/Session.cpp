// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
#include "Session.h"

namespace
{
    const juce::Identifier inputsStereoProp ("studioInputsStereo");
    const juce::Identifier monitoringProp ("studioMonitoring");
    const juce::Identifier latencyProp ("studioLatencyOffsetMs");

    constexpr const char* oldName = "Studio Musique";       // le nom du logiciel jusqu'à la version 0.3

    juce::PropertiesFile& prefs (te::Engine& e)     { return e.getPropertyStorage().getPropertiesFile(); }

    juce::File uniqueFile (const juce::File& folder, const juce::String& baseName, const juce::String& extension)
    {
        return folder.getNonexistentChildFile (juce::File::createLegalFileName (baseName), extension, true);
    }
}

//==============================================================================
void openSoundCard (te::Engine& engine)
{
    auto& dm = engine.getDeviceManager();
    dm.initialise (2, maxOutputChannels);

    // Un ancien réglage enregistré peut encore demander trop de voies.
    auto setup = dm.deviceManager.getAudioDeviceSetup();

    if (setup.outputChannels.countNumberOfSetBits() > maxOutputChannels)
    {
        setup.useDefaultOutputChannels = false;
        setup.outputChannels.clear();
        setup.outputChannels.setRange (0, maxOutputChannels, true);
        dm.deviceManager.setAudioDeviceSetup (setup, true);
    }

    dm.dispatchPendingUpdates();
}

//==============================================================================
Session::Session (te::Engine& e) : engine (e)
{
    registerEffects (engine);

    // Le moteur nomme les prises en anglais (« Voix 1 Recording 1 »).
    if (juce::LocalisedStrings::getCurrentMappings() == nullptr)     // sinon, voir installFrenchTranslations()
        juce::LocalisedStrings::setCurrentMappings (new juce::LocalisedStrings ("language: French\n\"Recording\" = \"prise\"\n", false));
}

Session::~Session()
{
    close();
}

juce::File Session::getProjectsFolder()
{
    return getProjectsFolder (juce::File::getSpecialLocation (juce::File::userDocumentsDirectory));
}

juce::File Session::getProjectsFolder (const juce::File& documents)
{
    const auto folder = documents.getChildFile ("Posavoix"), old = documents.getChildFile (oldName);
    return old.isDirectory() && ! folder.isDirectory() ? old : folder;
}

void Session::keepOldSettings (const juce::File& applicationData)
{
    const auto settings = applicationData.getChildFile ("Posavoix").getChildFile ("Settings.xml");
    const auto old = applicationData.getChildFile (oldName).getChildFile ("Settings.xml");

    if (old.existsAsFile() && ! settings.existsAsFile() && settings.getParentDirectory().createDirectory().wasOk())
        old.copyFileTo (settings);
}

//==============================================================================
juce::Result Session::createProject (const juce::File& parentFolder, const juce::String& name)
{
    const auto legalName = juce::File::createLegalFileName (name.trim());

    if (legalName.isEmpty())
        return juce::Result::fail (U ("Le nom du projet est vide."));

    const auto folder = parentFolder.getChildFile (legalName);

    if (folder.exists())
        return juce::Result::fail (U ("Un projet porte déjà ce nom : ") + legalName);

    if (auto r = folder.getChildFile ("Audio").createDirectory(); r.failed())
        return juce::Result::fail (U ("Impossible de créer le dossier du projet : ") + r.getErrorMessage());

    const auto file = folder.getChildFile (legalName + fileExtension);
    auto newEdit = te::createEmptyEdit (engine, file);

    if (newEdit == nullptr)
        return juce::Result::fail (U ("Impossible de créer le projet."));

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
    const auto xml = juce::parseXML (file);

    if (xml == nullptr || ! xml->hasTagName ("EDIT"))
        return juce::Result::fail (U ("Ce fichier n'est pas un projet valide : ") + file.getFileName());

    auto newEdit = te::loadEditFromFile (engine, file);

    if (newEdit == nullptr)
        return juce::Result::fail (U ("Impossible d'ouvrir ce projet : ") + file.getFileName());

    close();
    attachNewEdit (std::move (newEdit), file);
    edit->getUndoManager().clearUndoHistory();
    edit->resetChangedStatus();
    openedAt = juce::Time::getMillisecondCounter();

    if (onProjectOpened)
        onProjectOpened();

    return juce::Result::ok();
}

void Session::attachNewEdit (std::unique_ptr<te::Edit> newEdit, const juce::File& file)
{
    projectFile = file;
    edit = std::move (newEdit);
    edit->playInStopEnabled = true;     // le vu-mètre du micro marche aussi à l'arrêt
    getAudioFolder().createDirectory();

    edit->getTransport().ensureContextAllocated();
    refreshInputs();
}

void Session::close()
{
    if (edit == nullptr)
        return;

    // En pratique l'interface attend la fin de l'export avant d'arriver ici : simple sécurité.
    cancelExport();

    while (isExporting())
        juce::MessageManager::getInstance()->runDispatchLoopUntil (5);

    if (onProjectClosing)
        onProjectClosing();

    selection.deselectAll();
    copiedClip = {};
    edit->getTransport().stop (false, true);
    edit.reset();
    engine.getAudioFileManager().releaseAllFiles();     // le dossier redevient libre, au plus tard quelques secondes après
    projectFile = juce::File();
}

juce::Result Session::save()
{
    if (edit == nullptr)
        return juce::Result::fail (U ("Aucun projet ouvert."));

    makeAudioPathsRelative();

    if (! te::EditFileOperations (*edit).save (false, true, false) || ! projectFile.existsAsFile())
        return juce::Result::fail (U ("La sauvegarde a échoué. Vérifie que le disque n'est pas plein : ")
                                     + projectFile.getFullPathName());

    edit->resetChangedStatus();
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

    if (! source.copyDirectoryTo (target))
        return juce::Result::fail (U ("La copie du projet a échoué."));

    const auto newFile = target.getChildFile (legalName + fileExtension);

    if (! target.getChildFile (projectFile.getFileName()).moveFileTo (newFile))
        return juce::Result::fail (U ("La copie du projet a échoué."));

    return openProject (newFile);
}

bool Session::hasUnsavedChanges() const
{
    if (edit == nullptr)
        return false;

    // Un plugin VST3 annonce souvent des « changements » juste après son ouverture : ce ne sont pas ceux de l'utilisateur.
    if (juce::Time::getMillisecondCounter() - openedAt < 1500 && ! edit->getUndoManager().canUndo())
        edit->resetChangedStatus();

    return edit->hasChangedSinceSaved();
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
}

//==============================================================================
juce::Array<te::AudioTrack*> Session::getTracks() const
{
    return edit != nullptr ? te::getAudioTracks (*edit) : juce::Array<te::AudioTrack*>();
}

te::AudioTrack* Session::addTrack (juce::String name)
{
    if (edit == nullptr)
        return nullptr;

    const auto existing = getTracks();

    if (name.isEmpty())
    {
        auto isUsed = [&existing] (const juce::String& n)
        {
            for (auto t : existing)
                if (t->getName() == n)
                    return true;

            return false;
        };

        int number = existing.size() + 1;

        while (isUsed ("Piste " + juce::String (number)))
            ++number;

        name = "Piste " + juce::String (number);
    }

    auto track = edit->insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (*edit), nullptr);

    if (track == nullptr)
        return nullptr;

    const auto& colours = theme::trackColours();
    track->setName (name);
    track->setColour (colours[existing.size() % colours.size()]);
    return track.get();
}

void Session::deleteTrack (te::AudioTrack& track)
{
    if (isRecording())
        return;

    selection.deselectAll();
    setArmed (track, false);
    edit->deleteTrack (&track);
}

void Session::setTrackName (te::AudioTrack& track, const juce::String& name)
{
    if (const auto trimmed = name.trim(); trimmed.isNotEmpty())
        track.setName (trimmed);
}

void Session::setTrackColour (te::AudioTrack& track, juce::Colour colour)
{
    track.setColour (colour.withAlpha (1.0f));
}

//==============================================================================
bool Session::canImport (const juce::File& f)
{
    return f.hasFileExtension ("wav;mp3;flac;ogg;aif;aiff;wma");
}

juce::Result Session::copyAudioIntoFolder (const juce::File& source, const juce::File& audioFolder, juce::File& result)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();

    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (source));

    if (reader == nullptr || reader->lengthInSamples <= 0 || reader->sampleRate <= 0)
        return juce::Result::fail (U ("Ce fichier audio ne peut pas être lu : ") + source.getFileName());

    if (auto r = audioFolder.createDirectory(); r.failed())
        return r;

    const auto target = uniqueFile (audioFolder, source.getFileNameWithoutExtension(), ".wav");

    if (source.hasFileExtension ("wav"))
    {
        reader.reset();

        if (! source.copyFileTo (target))
            return juce::Result::fail (U ("La copie du fichier a échoué : ") + source.getFileName());
    }
    else
    {
        auto stream = target.createOutputStream();

        if (stream == nullptr)
            return juce::Result::fail (U ("Impossible d'écrire dans le dossier du projet."));

        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatWriter> writer (wav.createWriterFor (stream.get(), reader->sampleRate,
                                                                             juce::jlimit (1u, 2u, reader->numChannels),
                                                                             24, {}, 0));
        if (writer == nullptr)
            return juce::Result::fail (U ("La conversion a échoué : ") + source.getFileName());

        stream.release();   // le writer en est maintenant propriétaire

        if (! writer->writeFromAudioReader (*reader, 0, reader->lengthInSamples))
        {
            writer.reset();
            target.deleteFile();
            return juce::Result::fail (U ("La conversion a échoué : ") + source.getFileName());
        }
    }

    result = target;
    return juce::Result::ok();
}

te::WaveAudioClip::Ptr Session::insertClip (te::AudioTrack& track, const juce::File& file,
                                            const juce::String& name, te::TimePosition start)
{
    const te::AudioFile audio (engine, file);

    if (! audio.isValid())
        return {};

    const te::TimeRange range (start, te::TimeDuration::fromSeconds (audio.getLength()));
    return track.insertWaveClip (name, file, { range, {} }, false);
}

//==============================================================================
te::Clip::Ptr Session::splitClip (te::Clip& clip, te::TimePosition time)
{
    if (isRecording() || ! clip.getEditTimeRange().reduced (te::TimeDuration::fromSeconds (0.001)).contains (time))
        return {};

    edit->getUndoManager().beginNewTransaction();
    return te::split (clip, time);
}

/** Le premier clip qui occupe déjà cette place, ou nullptr. */
static te::Clip* findClipInTheWay (const te::ClipTrack& track, te::TimeRange range)
{
    for (auto c : track.getClips())
        if (c->getEditTimeRange().reduced (te::TimeDuration::fromSeconds (0.0005)).overlaps (range))
            return c;

    return nullptr;
}

static te::Clip::Ptr insertCopy (te::ClipTrack& track, juce::ValueTree state, te::TimePosition start)
{
    track.edit.createNewItemID().writeID (state, nullptr);
    state.setProperty (te::IDs::start, start.inSeconds(), nullptr);
    return te::insertClipWithState (track, state);
}

te::Clip::Ptr Session::duplicateClip (te::Clip& clip)
{
    auto track = clip.getClipTrack();

    if (track == nullptr || isRecording())
        return {};

    const auto length = clip.getPosition().getLength();
    auto start = clip.getPosition().getEnd();

    while (auto other = findClipInTheWay (*track, { start, length }))
        start = other->getPosition().getEnd();

    edit->getUndoManager().beginNewTransaction();
    auto copy = insertCopy (*track, clip.state.createCopy(), start);
    smoothCuts();
    return copy;
}

void Session::copyClip (const te::Clip& clip)       { copiedClip = clip.state.createCopy(); }

te::Clip::Ptr Session::pasteClip (te::AudioTrack& track, te::TimePosition start)
{
    if (! copiedClip.isValid() || isRecording())
        return {};

    if (findClipInTheWay (track, { start, te::TimeDuration::fromSeconds ((double) copiedClip[te::IDs::length]) }) != nullptr)
        return {};

    edit->getUndoManager().beginNewTransaction();
    auto copy = insertCopy (track, copiedClip.createCopy(), start);
    smoothCuts();
    return copy;
}

te::ClipPosition Session::getTrimmedPosition (te::WaveAudioClip& clip, bool trimStart, te::TimePosition time)
{
    constexpr double shortest = 0.05;
    const auto position = clip.getPosition();
    const auto start = position.getStart().inSeconds(), end = position.getEnd().inSeconds(), offset = position.getOffset().inSeconds();

    // On ne peut pas tirer un bord au-delà de ce qui a été enregistré.
    if (trimStart)
    {
        const auto earliest = juce::jmax (0.0, start - offset);
        const auto newStart = juce::jlimit (earliest, juce::jmax (earliest, end - shortest), time.inSeconds());
        return { { te::TimePosition::fromSeconds (newStart), position.getEnd() },
                 te::TimeDuration::fromSeconds (juce::jmax (0.0, offset + newStart - start)) };
    }

    const auto latest = juce::jmax (start + shortest, start - offset + clip.getSourceLength().inSeconds());
    return { { position.getStart(), te::TimePosition::fromSeconds (juce::jlimit (start + shortest, latest, time.inSeconds())) },
             position.getOffset() };
}

void Session::setClipPosition (te::Clip& clip, te::ClipPosition position, te::AudioTrack* newTrack)
{
    if (isRecording())
        return;

    const te::Clip::Ptr keepAlive (&clip);
    edit->getUndoManager().beginNewTransaction();
    clip.setPosition (position);

    if (newTrack != nullptr && newTrack != clip.getClipTrack())
        clip.moveTo (*newTrack);

    smoothCuts();
}

void Session::deleteClips (const juce::ReferenceCountedArray<te::Clip>& clips)
{
    if (clips.isEmpty() || isRecording())
        return;

    edit->getUndoManager().beginNewTransaction();

    for (auto c : clips)
        c->removeFromParent();

    smoothCuts();
}

void Session::smoothCuts()
{
    constexpr auto shortest = 0.003;

    for (auto track : getTracks())
    {
        const auto clips = track->getClips();

        auto continues = [] (te::Clip* left, te::Clip* right)
        {
            const auto a = left->getPosition(), b = right->getPosition();
            return left != right && left->getCurrentSourceFile() == right->getCurrentSourceFile()
                    && std::abs ((a.getEnd() - b.getStart()).inSeconds()) < 1.0e-6
                    && std::abs ((a.getOffset() + a.getLength() - b.getOffset()).inSeconds()) < 1.0e-6;
        };

        for (auto c : clips)
        {
            auto wave = dynamic_cast<te::WaveAudioClip*> (c);

            if (wave == nullptr || wave->getPosition().getLength().inSeconds() < shortest * 3.0)
                continue;

            if (wave->getFadeIn().inSeconds() < shortest && std::none_of (clips.begin(), clips.end(), [&] (auto o) { return continues (o, c); }))
                wave->setFadeIn (te::TimeDuration::fromSeconds (shortest));

            if (wave->getFadeOut().inSeconds() < shortest && std::none_of (clips.begin(), clips.end(), [&] (auto o) { return continues (c, o); }))
                wave->setFadeOut (te::TimeDuration::fromSeconds (shortest));
        }
    }
}

//==============================================================================
juce::Array<te::Plugin*> Session::getChain (const te::AudioTrack& track)
{
    juce::Array<te::Plugin*> chain;

    for (auto p : track.pluginList.getPlugins())
        if (dynamic_cast<StudioEffect*> (p) != nullptr || dynamic_cast<te::ExternalPlugin*> (p) != nullptr)
            chain.add (p);

    return chain;
}

juce::Array<StudioEffect*> Session::getEffects (const te::AudioTrack& track)
{
    return track.pluginList.getPluginsOfType<StudioEffect>();
}

bool Session::isEffectOn (te::Plugin& plugin)
{
    if (auto effect = dynamic_cast<StudioEffect*> (&plugin))
        return effect->isOn();

    return plugin.isEnabled();
}

void Session::setEffectOn (te::Plugin& plugin, bool shouldBeOn)
{
    if (auto effect = dynamic_cast<StudioEffect*> (&plugin))
        effect->setOn (shouldBeOn);
    else
        plugin.setEnabled (shouldBeOn);
}

StudioEffect* Session::addEffect (te::AudioTrack& track, const juce::String& type)
{
    edit->getUndoManager().beginNewTransaction();       // avant la création : le moteur y écrit déjà dans « Annuler »
    te::Plugin::Ptr created (edit->getPluginCache().createNewPlugin (type, {}));
    auto effect = dynamic_cast<StudioEffect*> (created.get());

    if (effect == nullptr)
        return nullptr;

    // Les effets passent avant le volume de la piste, pour que le curseur règle le son final.
    int index = track.pluginList.indexOf (track.getVolumePlugin());

    for (auto other : getEffects (track))
    {
        if (other->info.order > effect->info.order)
        {
            index = track.pluginList.indexOf (other);
            break;
        }
    }

    track.pluginList.insertPlugin (created, index, nullptr);
    return track.pluginList.contains (effect) ? effect : nullptr;
}

te::ExternalPlugin* Session::addPlugin (te::AudioTrack& track, const juce::PluginDescription& description)
{
    edit->getUndoManager().beginNewTransaction();
    te::Plugin::Ptr created (edit->getPluginCache().createNewPlugin (te::ExternalPlugin::xmlTypeName, description));
    auto plugin = dynamic_cast<te::ExternalPlugin*> (created.get());

    if (plugin == nullptr || plugin->getAudioPluginInstance() == nullptr)
        return nullptr;

    track.pluginList.insertPlugin (created, track.pluginList.indexOf (track.getVolumePlugin()), nullptr);
    return track.pluginList.contains (plugin) ? plugin : nullptr;
}

/** Un plugin VST3 garde ses réglages pour lui : on les note dans le projet avant de l'enlever, sinon Ctrl+Z le rendrait neuf. */
static void removeFromTrack (te::Plugin& plugin)
{
    const te::Plugin::Ptr keepAlive (&plugin);

    if (auto external = dynamic_cast<te::ExternalPlugin*> (&plugin))
        external->flushPluginStateToValueTree();

    plugin.deleteFromParent();
}

void Session::removeEffect (te::Plugin& plugin)
{
    edit->getUndoManager().beginNewTransaction();
    removeFromTrack (plugin);
}

void Session::moveEffect (te::Plugin& plugin, int direction)
{
    auto track = dynamic_cast<te::AudioTrack*> (plugin.getOwnerTrack());

    if (track == nullptr)
        return;

    const auto chain = getChain (*track);
    const auto neighbour = chain[chain.indexOf (&plugin) + direction];

    if (neighbour == nullptr || chain.indexOf (&plugin) + direction < 0)
        return;

    auto parent = plugin.state.getParent();
    edit->getUndoManager().beginNewTransaction();
    parent.moveChild (parent.indexOf (plugin.state), parent.indexOf (neighbour->state), &edit->getUndoManager());
}

//==============================================================================
juce::var Session::getTrackEffects (const te::AudioTrack& track)
{
    juce::Array<juce::var> effects;

    for (auto p : getChain (track))
    {
        auto e = std::make_unique<juce::DynamicObject>();

        if (auto effect = dynamic_cast<StudioEffect*> (p))
        {
            auto settings = std::make_unique<juce::DynamicObject>();

            for (int i = 0; i < (int) effect->info.params.size(); ++i)
                settings->setProperty (effect->info.params[(size_t) i].id, effect->getValue (i));

            e->setProperty ("type", effect->info.type);
            e->setProperty ("on", effect->isOn());
            e->setProperty ("settings", settings.release());
        }
        else if (auto external = dynamic_cast<te::ExternalPlugin*> (p))
        {
            e->setProperty ("type", "vst3");
            e->setProperty ("on", external->isEnabled());
            e->setProperty ("name", external->getName());
            e->setProperty ("maker", external->getVendor());
            e->setProperty ("id", external->desc.createIdentifierString());

            if (auto instance = external->getAudioPluginInstance())
            {
                juce::MemoryBlock chunk;
                instance->getStateInformation (chunk);
                e->setProperty ("state", chunk.toBase64Encoding());
            }
            else
            {
                e->setProperty ("state", external->state[te::IDs::state].toString());
            }
        }

        effects.add (e.release());
    }

    return effects;
}

juce::StringArray Session::applyPreset (te::AudioTrack& track, const juce::var& effects)
{
    juce::StringArray missing;
    std::vector<te::Plugin::Ptr> created;
    const auto oldChain = getChain (track);
    const auto list = effects.getArray();
    edit->getUndoManager().beginNewTransaction();

    for (int n = 0; list != nullptr && n < juce::jmin (PresetLibrary::maxEffects, list->size()); ++n)
    {
        const auto& e = list->getReference (n);
        const auto type = e["type"].toString();
        const auto isOn = e.hasProperty ("on") ? (bool) e["on"] : true;
        juce::ValueTree state;

        if (const auto info = findEffectType (type))
        {
            state = te::createValueTree (te::IDs::PLUGIN, te::IDs::type, type);
            state.setProperty ("marche", isOn, nullptr);

            for (auto& p : info->params)
            {
                auto value = e["settings"][juce::Identifier (p.id)];

                // La tonalité dépend du beat : si le preset ne la donne pas, on garde celle de la piste.
                if (value.isVoid() && type == "studioAutotune")
                    for (auto old : getEffects (track))
                        if (old->info.type == type)
                            for (int i = 0; i < (int) info->params.size(); ++i)
                                if (info->params[(size_t) i].id == p.id)
                                    value = old->getValue (i);

                // Un fichier modifié à la main ne doit pas pouvoir donner une valeur impossible.
                if (value.isInt() || value.isInt64() || value.isDouble())
                    if (const auto v = (float) value; std::isfinite (v))
                        state.setProperty (p.id, juce::jlimit (p.minimum, p.maximum, v), nullptr);
            }
        }
        else if (const auto found = type == "vst3" ? plugins.find (e["id"].toString(), e["name"].toString(), e["maker"].toString())
                                                   : std::optional<juce::PluginDescription>())
        {
            state = te::ExternalPlugin::create (engine, *found);
            state.setProperty (te::IDs::enabled, isOn, nullptr);

            if (const auto settings = e["state"].toString(); settings.isNotEmpty())
                state.setProperty (te::IDs::state, settings, nullptr);
        }

        te::Plugin::Ptr plugin;

        if (state.isValid())
            plugin = edit->getPluginCache().createNewPlugin (state);

        if (auto external = dynamic_cast<te::ExternalPlugin*> (plugin.get()); external != nullptr && external->getAudioPluginInstance() == nullptr)
            plugin = nullptr;

        if (plugin != nullptr)
            created.push_back (plugin);
        else
            missing.addIfNotAlreadyThere (e.hasProperty ("name") ? e["name"].toString() : type);
    }

    // Rien d'utilisable : on ne vide pas la piste pour autant.
    if (created.empty())
        return missing;

    for (auto old : oldChain)
        removeFromTrack (*old);

    for (auto& plugin : created)
        track.pluginList.insertPlugin (plugin, track.pluginList.indexOf (track.getVolumePlugin()), nullptr);

    return missing;
}

//==============================================================================
juce::Array<te::WaveInputDevice*> Session::getInputs() const
{
    juce::Array<te::WaveInputDevice*> inputs;

    for (auto d : engine.getDeviceManager().getWaveInputDevices())
        inputs.add (d);

    return inputs;
}

te::WaveInputDevice* Session::getSelectedInput() const
{
    const auto inputs = getInputs();

    if (auto d = engine.getDeviceManager().getDefaultWaveInDevice(); d != nullptr && inputs.contains (d))
        return d;

    return inputs.getFirst();
}

void Session::selectInput (const juce::String& deviceID)
{
    if (isRecording())
        return;

    auto armed = getArmedTrack();
    engine.getDeviceManager().setDefaultWaveInDevice (deviceID);

    if (armed != nullptr)
        setArmed (*armed, true);
}

bool Session::areInputsStereo() const       { return prefs (engine).getBoolValue (inputsStereoProp, false); }

void Session::setInputsStereo (bool stereo)
{
    prefs (engine).setValue (inputsStereoProp, stereo);
    refreshInputs();
}

void Session::refreshInputs()
{
    if (edit == nullptr || isRecording())
        return;

    auto& dm = engine.getDeviceManager();
    auto armed = getArmedTrack();
    const bool stereo = areInputsStereo();

    // En mono par défaut : une voix enregistrée sur l'entrée 1 reste bien au centre.
    juce::StringArray toChange;

    for (auto d : getInputs())
        if (d->isStereoPair() != stereo)
            toChange.add (d->getDeviceID());

    for (auto& id : toChange)
        if (auto d = dynamic_cast<te::WaveInputDevice*> (dm.findInputDeviceForID (id)))
            d->setStereoPair (stereo);

    dm.dispatchPendingUpdates();

    juce::StringArray toEnable;

    for (auto d : getInputs())
        if (! d->isEnabled())
            toEnable.add (d->getDeviceID());

    for (auto& id : toEnable)
        if (auto d = dm.findInputDeviceForID (id))
            d->setEnabled (true);

    dm.dispatchPendingUpdates();

    const auto mask = juce::String ("%projectdir%") + juce::File::getSeparatorString() + "Audio"
                        + juce::File::getSeparatorString() + "%track%_%take%";

    for (auto d : getInputs())
    {
        d->setFilenameMask (mask);
        d->setBitDepth (24);
        d->setMergeMode (te::WaveInputDevice::getMergeModes()[1]);      // une nouvelle prise remplace l'ancienne
        d->setMonitorMode (isMonitoring() ? te::InputDevice::MonitorMode::automatic
                                          : te::InputDevice::MonitorMode::off);
        d->setRecordAdjustmentMs (getLatencyOffsetMs());
    }

    edit->getTransport().ensureContextAllocated();

    if (armed != nullptr)
        setArmed (*armed, true);

    if (onInputsChanged)
        onInputsChanged();
}

bool Session::isMonitoring() const          { return prefs (engine).getBoolValue (monitoringProp, false); }

void Session::setMonitoring (bool on)
{
    prefs (engine).setValue (monitoringProp, on);

    for (auto d : getInputs())
        d->setMonitorMode (on ? te::InputDevice::MonitorMode::automatic
                              : te::InputDevice::MonitorMode::off);

    if (edit != nullptr)
        edit->restartPlayback();
}

double Session::getLatencyOffsetMs() const  { return prefs (engine).getDoubleValue (latencyProp, 0.0); }

void Session::setLatencyOffsetMs (double ms)
{
    prefs (engine).setValue (latencyProp, ms);

    for (auto d : getInputs())
        d->setRecordAdjustmentMs (ms);
}

//==============================================================================
bool Session::isArmed (const te::AudioTrack& track) const
{
    if (edit != nullptr)
        for (auto instance : edit->getAllInputDevices())
            if (instance->isRecordingEnabled (track.itemID))
                return true;

    return false;
}

te::AudioTrack* Session::getArmedTrack() const
{
    for (auto t : getTracks())
        if (isArmed (*t))
            return t;

    return nullptr;
}

void Session::setArmed (te::AudioTrack& track, bool shouldArm)
{
    if (edit == nullptr || isRecording())
        return;

    edit->getTransport().ensureContextAllocated();
    auto input = getSelectedInput();

    for (auto instance : edit->getAllInputDevices())
    {
        if (instance->getInputDevice().getDeviceType() != te::InputDevice::waveDevice)
            continue;

        // Une seule piste armée à la fois : on ne peut pas écraser une autre prise par erreur.
        for (auto target : instance->getTargets())
            if (shouldArm || target == track.itemID)
                juce::ignoreUnused (instance->removeTarget (target, nullptr));

        if (shouldArm && &instance->getInputDevice() == input)
            if (auto destination = instance->setTarget (track.itemID, false, nullptr))
                if (*destination != nullptr)
                    (*destination)->recordEnabled = true;
    }

    edit->restartPlayback();

    if (onArmChanged)
        onArmChanged();
}

//==============================================================================
bool Session::isPlaying() const     { return edit != nullptr && edit->getTransport().isPlaying(); }
bool Session::isRecording() const   { return edit != nullptr && edit->getTransport().isRecording(); }

void Session::togglePlay()
{
    if (edit == nullptr || isExporting())
        return;

    auto& transport = edit->getTransport();

    if (isRecording())
        juce::ignoreUnused (toggleRecord());
    else if (transport.isPlaying())
        transport.stop (false, false);
    else
        transport.play (false);
}

juce::Result Session::toggleRecord()
{
    if (edit == nullptr || isExporting())
        return juce::Result::ok();

    auto& transport = edit->getTransport();

    if (transport.isRecording())
    {
        edit->getUndoManager().beginNewTransaction();       // un seul Ctrl+Z annule toute la prise
        transport.stop (false, false);

        // Le moteur remet les clips dans l'ordre juste après : on resauve pour que le projet ne semble pas modifié.
        juce::MessageManager::callAsync ([weak = juce::WeakReference<Session> (this), file = projectFile]
        {
            if (weak != nullptr && weak->projectFile == file && ! weak->isRecording())
                weak->save();
        });

        return save();      // une prise terminée est tout de suite à l'abri
    }

    if (getSelectedInput() == nullptr)
        return juce::Result::fail (U ("Aucun micro trouvé. Branche ton micro puis choisis-le dans « Audio »."));

    if (getArmedTrack() == nullptr)
        return juce::Result::fail (U ("Clique d'abord sur le bouton rouge de la piste où tu veux enregistrer."));

    getAudioFolder().createDirectory();
    transport.record (false);

    if (! transport.isRecording())
        return juce::Result::fail (U ("L'enregistrement n'a pas pu démarrer. Vérifie le micro dans « Audio »."));

    return juce::Result::ok();
}

void Session::returnToStart()
{
    if (edit != nullptr && ! isRecording())
        edit->getTransport().setPosition (0s);
}

double Session::getBpm() const      { return edit != nullptr ? edit->tempoSequence.getTempo (0)->getBpm() : 120.0; }

void Session::setBpm (double bpm)
{
    if (edit != nullptr)
        edit->tempoSequence.getTempo (0)->setBpm (juce::jlimit (30.0, 300.0, bpm));
}

//==============================================================================
te::TimePosition Session::getEndWithTails() const
{
    auto end = te::toPosition (edit->getLength());

    for (auto track : getTracks())
    {
        double tail = 0.0;

        for (auto effect : getChain (*track))
            if (isEffectOn (*effect))
                tail += juce::jlimit (0.0, 20.0, effect->getTailLength());

        if (tail > 0.0 && ! track->isMuted (true))
            for (auto clip : track->getClips())
                end = juce::jmax (end, clip->getPosition().getEnd() + te::TimeDuration::fromSeconds (juce::jmin (20.0, tail)));
    }

    return end;
}

te::Renderer::Parameters Session::createExportParameters (const juce::File& destination) const
{
    te::Renderer::Parameters p (*edit);
    p.destFile = destination;
    p.audioFormat = engine.getAudioFileFormatManager().getWavFormat();
    p.bitDepth = 24;
    p.sampleRateForAudio = 44100.0;
    p.blockSizeForAudio = 512;
    p.time = { te::TimePosition(), getEndWithTails() };
    p.canRenderInMono = false;
    p.useMasterPlugins = true;
    p.checkNodesForAudio = false;
    p.tracksToDo = te::toBitSet (te::getAllTracks (*edit));
    return p;
}

juce::Result Session::startExport (const juce::File& destination, std::function<void (juce::Result)> finished)
{
    if (edit == nullptr || isExporting() || isRecording())
        return juce::Result::fail (U ("L'export n'est pas possible pour le moment."));

    if (edit->getLength() <= te::TimeDuration())
        return juce::Result::fail (U ("Le projet est vide : importe un beat ou enregistre ta voix d'abord."));

    if (destination.existsAsFile() && ! destination.deleteFile())
        return juce::Result::fail (U ("Ce fichier est utilisé par un autre logiciel : ") + destination.getFileName());

    edit->getTransport().stop (false, true);

    juce::WeakReference<Session> weak (this);

    exportHandle = te::EditRenderer::render (createExportParameters (destination),
        [weak, finished, destination] (tl::expected<juce::File, std::string> result)
        {
            auto outcome = result ? juce::Result::ok()
                                  : juce::Result::fail (juce::String::fromUTF8 (result.error().c_str()));

            juce::MessageManager::callAsync ([weak, finished, destination, outcome]
            {
                if (weak == nullptr || weak->exportHandle == nullptr)
                    return;

                // En se terminant, l'export demande un dernier travail au thread principal. L'attendre ici
                // bloquerait les deux : un autre thread l'attend, puis prévient quand tout est fini.
                weak->exportEnding = true;

                std::thread ([weak, finished, destination, outcome, handle = std::move (weak->exportHandle)]() mutable
                {
                    handle.reset();

                    juce::MessageManager::callAsync ([weak, finished, destination, outcome]
                    {
                        if (weak == nullptr)
                            return;

                        weak->exportEnding = false;
                        weak->edit->getTransport().ensureContextAllocated();

                        if (outcome.failed())
                            destination.deleteFile();

                        if (finished)
                            finished (outcome);

                        if (weak != nullptr)
                            if (auto next = std::exchange (weak->onExportEnded, nullptr))
                                next();
                    });
                }).detach();
            });
        });

    return juce::Result::ok();
}

void Session::cancelExport()
{
    if (exportHandle != nullptr)
        exportHandle->cancel();
}

float Session::getExportProgress() const    { return exportHandle != nullptr ? exportHandle->getProgress() : 0.0f; }
