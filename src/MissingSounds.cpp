// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
#include "MissingSounds.h"
#include "Rescue.h"
#include "Session.h"

namespace
{
    const juce::Identifier sizeProp ("tailleFichier");

    template <typename Function>
    void forEachSound (te::Edit& edit, Function f)
    {
        for (auto track : te::getAudioTracks (edit))
            for (auto clip : track->getClips())
                if (auto wave = dynamic_cast<te::WaveAudioClip*> (clip))
                    f (*track, *wave);
    }

    juce::File getFile (te::WaveAudioClip& c)     { return c.getSourceFileReference().getFile(); }
}

namespace sounds
{
    void rememberSizes (te::Edit& edit)
    {
        std::map<juce::String, juce::int64> sizes;

        forEachSound (edit, [&] (auto&, auto& clip)
        {
            const auto file = getFile (clip);
            const auto path = file.getFullPathName();

            if (sizes.find (path) == sizes.end())
                sizes[path] = file.getSize();

            if (const auto size = sizes[path]; size > 0 && (juce::int64) clip.state[sizeProp] != size)
                clip.state.setProperty (sizeProp, size, nullptr);
        });
    }

    std::vector<MissingSound> findMissing (te::Edit& edit)
    {
        std::vector<MissingSound> result;
        std::map<juce::String, int> seen;           // chemin -> place dans la liste, ou -1 si le fichier est là

        forEachSound (edit, [&] (auto& track, auto& clip)
        {
            const auto file = getFile (clip);
            const auto path = file.getFullPathName();

            if (seen.find (path) == seen.end())
            {
                seen[path] = file.existsAsFile() ? -1 : (int) result.size();

                if (seen[path] >= 0)
                    result.push_back ({ file, clip.getName() });
            }

            if (seen[path] < 0)
                return;

            auto& sound = result[(size_t) seen[path]];
            const auto position = clip.getPosition();
            sound.size = juce::jmax (sound.size, (juce::int64) clip.state[sizeProp]);
            sound.seconds = juce::jmax (sound.seconds, (position.getOffset() + position.getLength()).inSeconds());
            sound.isTake = sound.isTake || Session::isTake (clip);
            sound.isHeard = sound.isHeard || ! (track.isMuted (false) || clip.isMuted());
        });

        return result;
    }

    double getSeconds (const juce::File& file)
    {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        const std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
        return reader != nullptr && reader->sampleRate > 0 ? (double) reader->lengthInSamples / reader->sampleRate : 0.0;
    }

    std::vector<juce::File> search (const std::vector<MissingSound>& wanted, const juce::File& folder, const juce::String& projectName, bool deep,
                                    const std::function<bool()>& shouldStop)
    {
        struct Candidate { juce::File file; int score; juce::int64 size; };
        std::vector<std::vector<Candidate>> candidates (wanted.size());

        const auto look = [&] (const juce::File& file, juce::int64 size)
        {
            const auto name = file.getFileName();

            if (size <= 0 || name.startsWith ("~") || ! Session::canImport (file))
                return;

            for (size_t i = 0; i < wanted.size(); ++i)
            {
                const auto& w = wanted[i];
                const bool sameName = name.equalsIgnoreCase (w.file.getFileName()), sameSize = size == w.size;
                const auto stem = file.getFileNameWithoutExtension();
                int score = 0;

                if (sameName && sameSize)
                    score = 4;
                else if (sameSize && file.hasFileExtension (w.file.getFileExtension()))
                    score = 3;              // seulement renommé
                else if (sameName && (w.size == 0 || ! w.isTake))
                    score = 2;
                else if (deep && ! w.isTake && (stem.equalsIgnoreCase (w.file.getFileNameWithoutExtension()) || stem.equalsIgnoreCase (w.name)))
                    score = 1;              // le MP3 d'origine : à l'import, le projet en avait fait un WAV

                if (score > 0 && file != w.file)
                    candidates[i].push_back ({ file, score, size });
            }
        };

        const auto lookIn = [&] (const juce::File& place, bool recursive)
        {
            for (const auto& entry : juce::RangedDirectoryIterator (place, recursive, "*", juce::File::findFiles, juce::File::FollowSymlinks::no))
            {
                if (shouldStop != nullptr && shouldStop())
                    return;

                look (entry.getFile(), entry.getFileSize());
            }
        };

        lookIn (folder, deep);

        if (! deep)
            for (auto& sub : folder.findChildFiles (juce::File::findDirectories, false))
                lookIn (sub, false);

        std::vector<juce::File> result (wanted.size());

        for (size_t i = 0; i < wanted.size(); ++i)
        {
            auto& list = candidates[i];
            std::stable_sort (list.begin(), list.end(), [] (auto& a, auto& b) { return a.score > b.score; });

            while (! list.empty() && result[i] == juce::File())
            {
                if (shouldStop != nullptr && shouldStop())
                    return result;

                const auto score = list.front().score;
                std::vector<Candidate> best;

                for (auto& c : list)
                {
                    if (c.score != score)
                        continue;

                    // Trop court, ce n'est pas lui. Un M4A ne se mesure qu'une fois converti.
                    const auto seconds = score >= 3 ? wanted[i].seconds : getSeconds (c.file);

                    if (seconds >= wanted[i].seconds - 0.1 || (seconds <= 0.0 && score == 1))
                        best.push_back (c);
                }

                list.erase (std::remove_if (list.begin(), list.end(), [score] (auto& c) { return c.score == score; }), list.end());

                const auto areTheSame = [] (auto& files) { return std::all_of (files.begin(), files.end(), [&] (auto& c) { return c.size == files.front().size; }); };

                // Plusieurs fichiers différents portent ce nom : seul celui rangé avec ce projet est sûr.
                if (! areTheSame (best))
                    best.erase (std::remove_if (best.begin(), best.end(), [&] (auto& c) { return ! c.file.getFullPathName().containsIgnoreCase ("\\" + projectName + "\\"); }), best.end());

                if (! best.empty() && areTheSame (best))
                    result[i] = best.front().file;
                else if (! best.empty())
                    break;
            }
        }

        return result;
    }

    void replace (te::Edit& edit, const juce::File& missing, const juce::File& found)
    {
        edit.engine.getAudioFileManager().forceFileUpdate (te::AudioFile (edit.engine, found));
        const auto folder = edit.editFileRetriever().getParentDirectory();

        forEachSound (edit, [&] (auto&, auto& clip)
        {
            if (getFile (clip) != missing)
                return;

            // Hors de « Annuler » : Ctrl+Z ne doit pas refaire disparaître un son.
            if (missing != found)
                clip.state.setProperty (te::IDs::source, found.isAChildOf (folder) ? found.getRelativePathFrom (folder) : found.getFullPathName(), nullptr);
            else
                clip.sourceMediaChanged();
        });

        edit.restartPlayback();
    }

    //==============================================================================
    juce::File findMovedProject (const juce::File& project, const juce::File& projectsFolder)
    {
        juce::Array<juce::File> found;
        const auto folder = project.getParentDirectory();

        // Niveau par niveau : le plus près d'abord, et on s'arrête à temps si le dossier est immense.
        const auto lookIn = [&] (const juce::File& start, juce::uint32 milliseconds)
        {
            const auto end = juce::Time::getMillisecondCounter() + milliseconds;
            juce::Array<juce::File> level;

            if (start.isDirectory() && start != start.getParentDirectory())
                level.add (start);

            for (int depth = 0; depth < 6 && ! level.isEmpty(); ++depth)
            {
                juce::Array<juce::File> next;

                for (auto& place : level)
                {
                    if (juce::Time::getMillisecondCounter() > end)
                        return;

                    if (const auto f = place.getChildFile (project.getFileName()); f.existsAsFile())
                        found.addIfNotAlreadyThere (f);

                    for (const auto& entry : juce::RangedDirectoryIterator (place, false, "*", juce::File::findDirectories | juce::File::ignoreHiddenFiles, juce::File::FollowSymlinks::no))
                        next.add (entry.getFile());
                }

                level.swapWith (next);
            }
        };

        // Le même nom de fichier, dans un dossier renommé ou rangé ailleurs, pas loin.
        lookIn (projectsFolder, 1000);
        lookIn (folder.getParentDirectory(), 1000);

        // Ou le dossier est là, et c'est le fichier qui a changé de nom.
        if (found.isEmpty() && folder.isDirectory())
            found = folder.findChildFiles (juce::File::findFiles, false, juce::String ("*") + Session::fileExtension);

        juce::File newest;

        for (auto& f : found)
            if (f != project && rescue::read (f) != nullptr && (newest == juce::File() || f.getLastModificationTime() > newest.getLastModificationTime()))
                newest = f;

        return newest;
    }

    juce::String getMissingDrive (const juce::File& file)
    {
        const auto drive = file.getFullPathName().substring (0, 3);
        return drive.substring (1) == ":\\" && ! juce::File (drive).isDirectory() ? drive.substring (0, 2) : juce::String();
    }
}
