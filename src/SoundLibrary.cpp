// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
#include "SoundLibrary.h"
#include "SonsData.h"

namespace
{
    // Écrits dans les projets : ne jamais les changer.
    const juce::Identifier clipProp ("posavoixSon"), trackProp ("posavoixPisteSons");

    struct Data
    {
        std::vector<SoundLibrary::Category> categories;
        std::vector<Sound> sounds;
    };

    const char* findResource (const juce::String& fileName, int& size)
    {
        for (int i = 0; i < SonsData::namedResourceListSize; ++i)
            if (fileName == SonsData::getNamedResourceOriginalFilename (SonsData::namedResourceList[i]))
                return SonsData::getNamedResource (SonsData::namedResourceList[i], size);

        size = 0;
        return nullptr;
    }

    const Data& getData()
    {
        static const Data data = []
        {
            Data d;
            int size = 0;
            const auto text = findResource ("sons.json", size);
            const auto json = juce::JSON::parse (juce::String::fromUTF8 (text, size));

            if (auto list = json["categories"].getArray())
                for (auto& c : *list)
                    d.categories.push_back ({ c["id"].toString(), c["nom"].toString() });

            if (auto list = json["sons"].getArray())
                for (auto& s : *list)
                {
                    Sound sound { s["id"].toString(), s["nom"].toString(), s["categorie"].toString(), s["mots"].toString(), (double) s["duree"], (bool) s["boucle"], {} };

                    for (auto c : s["forme"].toString())
                        sound.shape.push_back ((float) (c >= 'a' ? c - 'a' + 10 : c - '0') / 35.0f);

                    d.sounds.push_back (std::move (sound));
                }

            return d;
        }();

        return data;
    }

    juce::String simplify (const juce::String& text)
    {
        // toLowerCase() ne connaît pas toujours les majuscules accentuées.
        return text.toLowerCase().replaceCharacters (U ("àâäéèêëîïôöùûüçÀÂÄÉÈÊËÎÏÔÖÙÛÜÇ’'-"), U ("aaaeeeeiioouuucaaaeeeeiioouuuc   "))
                   .replace (U ("œ"), "oe").replace (U ("Œ"), "oe");
    }
}

//==============================================================================
const std::vector<SoundLibrary::Category>& SoundLibrary::getCategories()    { return getData().categories; }
const std::vector<Sound>& SoundLibrary::getSounds()                         { return getData().sounds; }

const Sound* SoundLibrary::find (const juce::String& id)
{
    for (auto& s : getSounds())
        if (s.id == id)
            return &s;

    return nullptr;
}

std::vector<const Sound*> SoundLibrary::search (const juce::String& words, const juce::String& category)
{
    std::vector<const Sound*> found;
    const auto wanted = juce::StringArray::fromTokens (simplify (words), " ", {});

    for (auto& s : getSounds())
    {
        if (category.isNotEmpty() && s.category != category)
            continue;

        auto text = s.name + " " + s.words;

        for (auto& c : getCategories())
            if (c.id == s.category)
                text << " " << c.name;

        text = simplify (text);

        if (std::all_of (wanted.begin(), wanted.end(), [&] (const juce::String& w)
            {
                // « sirènes » doit trouver « sirène ».
                return text.contains (w) || (w.length() > 3 && w.endsWithChar ('s') && text.contains (w.dropLastCharacters (1)));
            }))
            found.push_back (&s);
    }

    return found;
}

juce::AudioBuffer<float> SoundLibrary::load (const Sound& sound, double& sampleRate)
{
    int size = 0;
    const auto data = findResource (sound.id + ".ogg", size);
    juce::AudioBuffer<float> buffer;

    if (data == nullptr)
        return buffer;

    juce::OggVorbisAudioFormat format;
    const std::unique_ptr<juce::AudioFormatReader> reader (format.createReaderFor (new juce::MemoryInputStream (data, (size_t) size, false), true));

    if (reader == nullptr || reader->lengthInSamples <= 0)
        return buffer;

    // La longueur exacte vient de la liste : le format OGG arrondit parfois la fin, ce qui décalerait une boucle.
    const auto length = juce::jmin ((int) reader->lengthInSamples, juce::roundToInt (sound.seconds * reader->sampleRate));
    buffer.setSize ((int) reader->numChannels, length);
    reader->read (&buffer, 0, length, 0, true, true);
    sampleRate = reader->sampleRate;
    return buffer;
}

juce::Result SoundLibrary::copyInto (const Sound& sound, const juce::File& folder, juce::File& result)
{
    double rate = 0.0;
    const auto buffer = load (sound, rate);

    if (buffer.getNumSamples() == 0)
        return juce::Result::fail (U ("Ce son ne peut pas être lu : ") + sound.name);

    if (auto r = folder.createDirectory(); r.failed())
        return r;

    juce::WavAudioFormat wav;

    // Un son posé dix fois ne prend la place que d'un fichier.
    for (int number = 1;; ++number)
    {
        result = folder.getChildFile (juce::File::createLegalFileName (sound.name) + (number > 1 ? " " + juce::String (number) : juce::String()) + ".wav");

        if (! result.existsAsFile())
            break;

        if (const std::unique_ptr<juce::AudioFormatReader> old (wav.createReaderFor (result.createInputStream().release(), true)); old != nullptr && old->lengthInSamples == buffer.getNumSamples())
        {
            juce::AudioBuffer<float> there ((int) old->numChannels, (int) old->lengthInSamples);
            old->read (&there, 0, there.getNumSamples(), 0, true, true);
            bool same = there.getNumChannels() == buffer.getNumChannels();

            for (int c = 0; same && c < buffer.getNumChannels(); ++c)
                for (int i = 0; same && i < buffer.getNumSamples(); ++i)
                    same = std::abs (there.getSample (c, i) - buffer.getSample (c, i)) < 0.001f;

            if (same)
                return juce::Result::ok();
        }
    }

    const auto ready = safefile::getReadyFile (result);
    std::unique_ptr<juce::OutputStream> stream = ready.createOutputStream();

    if (stream == nullptr)
        return juce::Result::fail (U ("Impossible d'écrire dans le dossier du projet"));

    std::unique_ptr<juce::AudioFormatWriter> writer (wav.createWriterFor (stream.get(), rate, (juce::uint32) buffer.getNumChannels(), 24, {}, 0));

    if (writer == nullptr)
        return juce::Result::fail (U ("Impossible d'écrire dans le dossier du projet"));

    stream.release();
    const bool written = safefile::canWrite (buffer.getNumSamples()) && writer->writeFromAudioSampleBuffer (buffer, 0, buffer.getNumSamples());
    writer.reset();

    if (written && ready.getSize() >= (juce::int64) buffer.getNumSamples() * buffer.getNumChannels() * 3
         && safefile::flush (ready).wasOk() && safefile::replace (ready, result).wasOk())
        return juce::Result::ok();

    const auto why = safefile::explainFailure (result);
    ready.deleteFile();
    return juce::Result::fail (U ("Ce son n'a pas pu être ajouté. ") + why);
}

te::AudioTrack* SoundLibrary::addSoundTrack (Session& session)
{
    int number = 1;

    for (auto t : session.getTracks())
        number += isSoundTrack (*t) ? 1 : 0;

    const auto track = session.addTrack (number == 1 ? U ("Sons") : U ("Sons ") + juce::String (number));

    if (track != nullptr)
        track->state.setProperty (trackProp, true, &session.edit->getUndoManager());

    return track;
}

juce::Result SoundLibrary::addTo (Session& session, const Sound& sound, te::AudioTrack* wanted, te::TimePosition time, te::Clip::Ptr& added)
{
    if (session.edit == nullptr || session.isRecording())
        return juce::Result::fail ({});

    juce::File file;

    if (auto r = copyInto (sound, session.getAudioFolder(), file); r.failed())
        return r;

    const te::TimeRange range (time, te::TimeDuration::fromSeconds (te::AudioFile (session.engine, file).getLength()));
    auto isFree = [&] (te::AudioTrack& t)
    {
        return std::none_of (t.getClips().begin(), t.getClips().end(), [&] (auto c) { return c->getEditTimeRange().overlaps (range); });
    };

    session.edit->getUndoManager().beginNewTransaction();
    auto track = wanted != nullptr && isFree (*wanted) ? wanted : nullptr;

    if (track == nullptr)
        for (auto t : session.getTracks())
            if (track == nullptr && isSoundTrack (*t) && isFree (*t))
                track = t;

    if (track == nullptr)
        track = addSoundTrack (session);

    const auto clip = track != nullptr ? session.insertClip (*track, file, sound.name, time) : te::WaveAudioClip::Ptr();

    if (clip == nullptr)
        return juce::Result::fail (U ("Ce son n'a pas pu être ajouté : ") + sound.name);

    // Ces sons commencent et finissent déjà proprement. Le fondu que le moteur met sur chaque clip ramollirait l'attaque d'une percussion.
    clip->setFadeIn ({});
    clip->setFadeOut ({});
    clip->state.setProperty (clipProp, sound.id, &session.edit->getUndoManager());
    added = clip;
    return juce::Result::ok();
}

bool SoundLibrary::isFromLibrary (const te::Clip& clip)     { return clip.state.hasProperty (clipProp); }
bool SoundLibrary::isSoundTrack (const te::Track& track)    { return track.state[trackProp]; }
