// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
#include "Session.h"
#include "SoundLibrary.h"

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

    // Le studio n'utilise pas le MIDI. Le moteur relit pourtant la liste des claviers toutes les 4 secondes, et un clavier
    // branché pendant une prise la lui ferait jeter.
    dm.setMidiDeviceScanIntervalSeconds (0);
    dm.dispatchPendingUpdates();
}

//==============================================================================
/** Prévient quand la tonalité du projet, ou la place des sons, a changé. */
struct Session::KeyWatcher  : private juce::ValueTree::Listener,
                              private juce::AsyncUpdater
{
    KeyWatcher (Session& s) : session (s), state (s.edit->state)     { state.addListener (this); }
    ~KeyWatcher() override                                           { state.removeListener (this); cancelPendingUpdate(); }

private:
    static bool matters (const juce::ValueTree& v)
    {
        return v.hasType (ProjectKey::type) || v.getParent().hasType (ProjectKey::type) || v.hasType (ProjectTempo::type) || v.hasType (te::IDs::AUDIOCLIP) || v.hasType (te::IDs::TRACK);
    }

    void valueTreePropertyChanged (juce::ValueTree& v, const juce::Identifier& p) override
    {
        if (v.hasType (te::IDs::AUDIOCLIP) ? (p == te::IDs::start || p == te::IDs::length || p == te::IDs::offset || p == te::IDs::source)
                                           : (matters (v) && ! v.hasType (te::IDs::TRACK)))
            triggerAsyncUpdate();
    }

    void valueTreeChildAdded (juce::ValueTree&, juce::ValueTree& child) override             { if (matters (child)) triggerAsyncUpdate(); }
    void valueTreeChildRemoved (juce::ValueTree& parent, juce::ValueTree& child, int) override { if (matters (child) || matters (parent)) triggerAsyncUpdate(); }

    void handleAsyncUpdate() override
    {
        for (auto autotune : session.getAutotunes())
            autotune->updateProjectKeys();

        session.updateTempo();

        if (session.onKeyChanged)
            session.onKeyChanged();
    }

    Session& session;
    juce::ValueTree state;
};

std::shared_ptr<Session::KeyWatcher> Session::createKeyWatcher()    { return std::make_shared<KeyWatcher> (*this); }

//==============================================================================
Session::Session (te::Engine& e) : engine (e)
{
    registerEffects (engine);

    // Le format des prises, lisible même après un plantage.
    if (auto& formats = engine.getAudioFileFormatManager(); formats.getNamedFormat (TakeFormat::name)->getFormatName() != TakeFormat::name)
        formats.addFormat ([] { return new TakeFormat(); }, true, true);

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
    return f.hasFileExtension (getImportExtensions());
}

juce::String Session::getImportExtensions()
{
    return "wav;mp3;flac;ogg;aif;aiff;" + MediaCodec::getReadableExtensions();
}

/** Convertit un son en WAV 24 bits, et vérifie qu'il est bien entier sur le disque. */
static juce::Result writeWav (juce::AudioFormatReader& reader, const juce::File& target, const MediaCodec::Progress& progress)
{
    const auto size = reader.lengthInSamples * juce::jlimit (1u, 2u, reader.numChannels) * 3;
    auto stream = target.createOutputStream();

    if (stream == nullptr || safefile::getFreeSpace (target) < size || ! safefile::canWrite (size))
        return juce::Result::fail ("place");

    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatWriter> writer (wav.createWriterFor (stream.get(), reader.sampleRate, juce::jlimit (1u, 2u, reader.numChannels), 24, {}, 0));

    if (writer == nullptr)
        return juce::Result::fail ("format");

    stream.release();   // le writer en est maintenant propriétaire
    const auto total = reader.lengthInSamples, step = (juce::int64) reader.sampleRate;
    bool ok = true;

    for (juce::int64 p = 0; ok && p < total; p += step)
        ok = (progress == nullptr || progress ((float) p / (float) total)) && writer->writeFromAudioReader (reader, p, juce::jmin (step, total - p));

    writer.reset();

    if (! ok || target.getSize() < size)
        return juce::Result::fail ("ecriture");

    return safefile::flush (target);
}

/** Vrai pour un M4A ou une vidéo, même mal nommé : lu comme un MP3, il ne donnerait que du bruit. */
static bool isForWindows (const juce::File& source)
{
    char start[8] = {};

    if (juce::FileInputStream in (source); in.openedOk())
        in.read (start, sizeof (start));

    return source.hasFileExtension (MediaCodec::getReadableExtensions()) || juce::String (start + 4, 4) == "ftyp";
}

juce::Result Session::copyAudioIntoFolder (const juce::File& source, const juce::File& audioFolder, juce::File& result, const MediaCodec::Progress& progress)
{
    if (! source.existsAsFile())
        return juce::Result::fail (U ("Ce fichier n'existe plus : ") + source.getFullPathName());

    juce::AudioFormatManager formats;
    formats.registerBasicFormats();

    std::unique_ptr<juce::AudioFormatReader> reader (isForWindows (source) ? nullptr : formats.createReaderFor (source));

    const auto target = uniqueFile (audioFolder, source.getFileNameWithoutExtension(), ".wav");
    const auto failed = [&] { return juce::Result::fail (U ("« ") + source.getFileName() + U (" » n'a pas pu être importé. ") + safefile::explainFailure (target)); };

    if (auto r = audioFolder.createDirectory(); r.failed())
        return failed();

    // Un M4A ou un son mal nommé : Windows sait lire ce que JUCE ne connaît pas.
    if (reader == nullptr || reader->lengthInSamples <= 0 || reader->sampleRate <= 0)
    {
        reader.reset();

        if (const auto r = MediaCodec::decodeToWav (source, target, progress); r.failed())
            return r;
    }
    else if (source.hasFileExtension ("wav"))
    {
        reader.reset();

        if (const auto r = safefile::copy (source, target); r.failed())
            return juce::Result::fail (U ("« ") + source.getFileName() + U (" » n'a pas pu être importé. ") + r.getErrorMessage());
    }
    else
    {
        // Converti à côté, puis mis en place : un import coupé en route ne laisse pas un son tronqué dans le projet.
        const auto ready = safefile::getReadyFile (target);

        if (const auto r = writeWav (*reader, ready, progress); r.failed() || safefile::replace (ready, target).failed())
        {
            ready.deleteFile();
            return failed();
        }
    }

    result = target;
    return juce::Result::ok();
}

juce::Result Session::bringSoundBack (const juce::File& source, const juce::File& missing, const juce::File& audioFolder, juce::File& result, const MediaCodec::Progress& progress)
{
    if (const auto copied = copyAudioIntoFolder (source, audioFolder, result, progress); copied.failed())
        return copied;

    if (const auto place = audioFolder.getChildFile (missing.getFileName()); place != result && ! place.exists() && place.hasFileExtension (result.getFileExtension()) && result.moveFileTo (place))
        result = place;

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

            // Un son livré commence et finit déjà proprement : seuls ses bords coupés ont besoin d'un fondu.
            const auto place = wave->getPosition();
            const bool clean = SoundLibrary::isFromLibrary (*wave);
            const bool wholeStart = clean && place.getOffset().inSeconds() < 1.0e-6;
            const bool wholeEnd = clean && (place.getOffset() + place.getLength()).inSeconds() > wave->getSourceLength().inSeconds() - 1.0e-4;

            if (! wholeStart && wave->getFadeIn().inSeconds() < shortest && std::none_of (clips.begin(), clips.end(), [&] (auto o) { return continues (o, c); }))
                wave->setFadeIn (te::TimeDuration::fromSeconds (shortest));

            if (! wholeEnd && wave->getFadeOut().inSeconds() < shortest && std::none_of (clips.begin(), clips.end(), [&] (auto o) { return continues (c, o); }))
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

    // Un nouvel autotune suit la tonalité du projet. Tant qu'elle est inconnue, il utilise ses propres réglages.
    if (effect->canFollowKey())
        effect->state.setProperty (StudioEffect::followProp, true, nullptr);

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

            // Un autotune qui suit le projet donne un preset sans tonalité : il suivra aussi celle du prochain projet.
            for (int i = effect->isFollowingKey() ? StudioEffect::scaleParam + 1 : 0; i < (int) effect->info.params.size(); ++i)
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

            if (const auto& settings = e["settings"]; type == "studioAutotune" && ! settings.hasProperty ("key") && ! settings.hasProperty ("scale"))
            {
                bool follow = true;

                for (auto old : getEffects (track))
                    if (old->info.type == type)
                        follow = old->isFollowingKey();

                state.setProperty (StudioEffect::followProp, follow, nullptr);
            }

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
void Session::findKey (const juce::File& file, bool replaceManualChoice)
{
    if (edit == nullptr)
        return;

    stopFindingKey();
    findingKey = true;
    keyProgress = 0.0f;
    stopKeySearch = false;

    keyPool.addJob ([this, file, replaceManualChoice, search = ++keySearch, weak = juce::WeakReference<Session> (this)]
    {
        const auto analysis = KeyFinder::analyse (file, [this] (float done) { keyProgress = done; return ! stopKeySearch; });

        if (stopKeySearch)
            return;

        juce::MessageManager::callAsync ([weak, analysis, file, search, replaceManualChoice]
        {
            // Le projet a pu être fermé, ou une autre analyse demandée, entre-temps.
            if (weak == nullptr || ! weak->findingKey || weak->keySearch != search)
                return;

            weak->findingKey = false;

            // Un résultat moins bon ne cache pas ce qu'on savait déjà, sauf si la personne a demandé l'analyse de ce son-là.
            ProjectKey::setAnalysis (*weak->edit, analysis, file.getFileName(), replaceManualChoice && analysis.hasKey());

            if (replaceManualChoice && analysis.isUsable() && ProjectKey::isChosenByHand (*weak->edit))
                weak->setKeyByHand ({});

            if (weak->onKeyFound)
                weak->onKeyFound (analysis);
        });
    });
}

juce::File Session::findSoundToAnalyse() const
{
    if (edit == nullptr || ! ProjectKey::needsAnalysis (*edit))
        return {};

    return findLongestImport (KeyFinder::shortest, [this] (auto& file) { return ! ProjectKey::getAnalysisOf (*edit, file.getFileName()).has_value(); });
}

juce::File Session::findLongestImport (double shortest, const std::function<bool (const juce::File&)>& isWanted) const
{
    // Le plus long son importé : c'est presque toujours le beat.
    juce::File best;
    double longest = shortest - 0.001;

    for (auto track : getTracks())
        for (auto clip : track->getClips())
            if (auto wave = dynamic_cast<te::WaveAudioClip*> (clip); wave != nullptr && ! isTake (*wave) && ! SoundLibrary::isFromLibrary (*wave))
                if (const auto file = wave->getCurrentSourceFile(); file != best && (isWanted == nullptr || isWanted (file)))
                    if (const auto length = te::AudioFile (engine, file).getLength(); length > longest)
                    {
                        best = file;
                        longest = length;
                    }

    return best;
}

void Session::stopFindingKey()
{
    stopKeySearch = true;
    keyPool.removeAllJobs (true, 20000);
    findingKey = false;
}

std::optional<MusicalKey> Session::getKeyAtPlayhead() const
{
    return edit != nullptr ? ProjectKey::getKeyAt (*edit, edit->getTransport().getPosition().inSeconds()) : std::nullopt;
}

void Session::setKeyByHand (ProjectKey::Timeline steps)
{
    if (edit == nullptr)
        return;

    edit->getUndoManager().beginNewTransaction();
    ProjectKey::setByHand (*edit, std::move (steps));
}

juce::Array<StudioEffect*> Session::getAutotunes() const
{
    juce::Array<StudioEffect*> result;

    for (auto track : getTracks())
        for (auto effect : getEffects (*track))
            if (effect->canFollowKey())
                result.add (effect);

    return result;
}

void Session::makeAutotunesFollowKey()
{
    if (edit == nullptr)
        return;

    edit->getUndoManager().beginNewTransaction();

    for (auto autotune : getAutotunes())
        if (! autotune->isFollowingKey())
            autotune->setFollowingKey (true);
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
        d->setOutputFormat (TakeFormat::name);
        d->setBitDepth (24);
        d->setMergeMode (te::WaveInputDevice::getMergeModes()[0]);      // c'est settleTake() qui range la prise parmi les autres clips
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

bool Session::setMonitoring (bool on)
{
    if (isRecording())
        return false;

    prefs (engine).setValue (monitoringProp, on);

    for (auto d : getInputs())
        d->setMonitorMode (on ? te::InputDevice::MonitorMode::automatic
                              : te::InputDevice::MonitorMode::off);

    if (edit != nullptr)
        edit->restartPlayback();

    return true;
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
void Session::stepHistory (bool back)
{
    if (edit == nullptr || isRecording())
        return;

    /** Le moteur note parfois à part un détail d'un clip déjà enlevé. L'annuler ne change rien à l'écran, et Ctrl+Z semblerait en panne. */
    struct Watcher  : private juce::ValueTree::Listener
    {
        explicit Watcher (const juce::ValueTree& v) : state (v)     { state.addListener (this); }
        ~Watcher() override                                         { state.removeListener (this); }

        void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier& p) override   { changed = changed || p != te::IDs::lastSignificantChange; }
        void valueTreeChildAdded (juce::ValueTree&, juce::ValueTree&) override                 { changed = true; }
        void valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree&, int) override          { changed = true; }
        juce::ValueTree state;
        bool changed = false;
    };

    // Le moteur range aussi l'ordre des clips dans le fichier, un instant après leur arrivée. Seul l'ordre des pistes et des effets se voit.
    const auto getOrder = [this]
    {
        juce::StringArray order;

        for (auto track : getTracks())
        {
            order.add (track->itemID.toString());

            for (auto plugin : track->pluginList)
                order.add (plugin->itemID.toString());
        }

        return order;
    };

    Watcher watcher (edit->state);
    const auto order = getOrder();
    auto& history = edit->getUndoManager();

    while (! watcher.changed && getOrder() == order && (back ? history.canUndo() : history.canRedo()))
        if (back)
            edit->undo();
        else
            edit->redo();
}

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
    {
        transport.looping = isLooping();
        transport.play (false);
    }
}

//==============================================================================
static const juce::Identifier loopProp ("boucle"), metronomeProp ("metronome");

bool Session::isLooping() const         { return edit != nullptr && (bool) edit->state[loopProp] && getLoop().getLength().inSeconds() >= shortestLoop - 0.001; }

te::TimeRange Session::getLoop() const  { return edit != nullptr ? edit->getTransport().getLoopRange() : te::TimeRange(); }

void Session::setLoop (te::TimeRange range)
{
    if (edit == nullptr)
        return;

    const auto start = juce::jmax (0.0, range.getStart().inSeconds());
    edit->getTransport().setLoopRange ({ te::TimePosition::fromSeconds (start), te::TimePosition::fromSeconds (juce::jmax (start + shortestLoop, range.getEnd().inSeconds())) });
}

void Session::setLooping (bool shouldLoop)
{
    if (edit == nullptr)
        return;

    edit->state.setProperty (loopProp, shouldLoop, nullptr);

    // Toucher à la boucle du moteur couperait la prise. Le choix prendra effet à la prochaine lecture.
    if (isRecording())
        return;

    auto& transport = edit->getTransport();
    transport.looping = isLooping();

    if (isLooping() && isPlaying() && ! getLoop().contains (transport.getPosition()))
        transport.setPosition (getLoop().getStart());
}

bool Session::isMetronomeOn() const     { return edit != nullptr && (bool) edit->state[metronomeProp]; }

void Session::setMetronome (bool on)
{
    if (edit == nullptr)
        return;

    edit->state.setProperty (metronomeProp, on, nullptr);
    metronome.setOn (on);
}

bool Session::hasCountIn() const        { return static_cast<int> (engine.getPropertyStorage().getProperty (te::SettingID::countInMode, 0)) != 0; }

void Session::setCountIn (bool on)
{
    engine.getPropertyStorage().setProperty (te::SettingID::countInMode, (int) (on ? te::Edit::CountIn::oneBar : te::Edit::CountIn::none));
}

int Session::getCount() const           { return isRecording() ? metronome.getCount (edit->getTransport().getPosition()) : 0; }

void Session::returnToStart()
{
    if (edit != nullptr && ! isRecording())
        edit->getTransport().setPosition (0s);
}

double Session::getBpm() const      { return edit != nullptr ? ProjectTempo::getBpm (*edit) : 120.0; }

bool Session::setBpm (std::optional<double> bpm)
{
    if (edit == nullptr || isRecording() || isExporting())
        return false;

    edit->getUndoManager().beginNewTransaction();
    ProjectTempo::setManual (*edit, bpm);

    // Le moteur garderait le même temps, donc la musique sauterait à un autre endroit : on reprend exactement où on était.
    auto& transport = edit->getTransport();
    const bool playing = transport.isPlaying();
    const auto position = transport.getPosition();

    if (playing)
        transport.stop (false, false);

    updateTempo();

    if (playing)
    {
        transport.setPosition (position);
        transport.play (false);
    }

    return true;
}

void Session::updateTempo()
{
    if (edit == nullptr || isRecording() || isPlaying() || isExporting())
        return;

    if (ProjectTempo::isPending (*edit))
    {
        auto& transport = edit->getTransport();
        const auto position = transport.getPosition();
        ProjectTempo::apply (*edit);
        transport.setPosition (position);
    }

    metronome.setGrid (60.0 / getBpm(), ProjectTempo::getAnchor (*edit));
}

void Session::setFoundTempo (const juce::File& file, const TempoAnalysis& a, bool wanted)
{
    if (edit == nullptr)
        return;

    ProjectTempo::setAnalysis (*edit, a, file.getFileName(), te::AudioFile (engine, file).getLength(), wanted);
    updateTempo();
}

void Session::findTempo()
{
    const auto file = findLongestImport (TempoFinder::shortest, {});

    if (file == juce::File() || findingTempo || isRecording())
        return;

    juce::String name;

    for (auto clip : ProjectKey::findClips (*edit, file.getFileName()))
        name = clip->getName();

    findingTempo = true;

    tempoPool.addJob ([weak = juce::WeakReference<Session> (this), project = projectFile, file, name]
    {
        const auto found = ProjectTempo::combine (TempoFinder::analyse (file), TempoFinder::fromFileName (name));

        juce::MessageManager::callAsync ([weak, project, file, found]
        {
            if (weak == nullptr)
                return;

            weak->findingTempo = false;

            if (weak->projectFile != project)
                return;

            if (found.isUsable())
            {
                weak->edit->getUndoManager().beginNewTransaction();
                ProjectTempo::setManual (*weak->edit, {});
            }

            weak->setFoundTempo (file, found, found.isUsable());

            if (weak->onTempoFound)
                weak->onTempoFound (found);
        });
    });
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
