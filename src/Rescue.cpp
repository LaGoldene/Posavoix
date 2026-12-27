// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
#include "Rescue.h"

namespace rescue
{
    static const juce::String savedPrefix (U ("Version du ")), unsavedPrefix (U ("Travail non enregistré du "));
    static constexpr const char* takeTag = "PRISEENCOURS";
    static constexpr int maxVersions = 20;
    static constexpr int minutesBetweenVersions = 10;

    juce::File getFolder (const juce::File& projectFile)      { return projectFile.getSiblingFile (folderName); }
    juce::File getLiveFile (const juce::File& projectFile)    { return getFolder (projectFile).getChildFile ("en-cours.studio"); }
    juce::File getTwinFile (const juce::File& projectFile)    { return getFolder (projectFile).getChildFile ("copie.studio"); }

    std::unique_ptr<juce::XmlElement> read (const juce::File& file)
    {
        if (! file.existsAsFile())
            return {};

        auto xml = juce::parseXML (file);
        return xml != nullptr && xml->hasTagName ("EDIT") ? std::move (xml) : nullptr;
    }

    //==============================================================================
    void write (juce::XmlElement& project, const std::vector<RunningTake>& takes)
    {
        for (auto& t : takes)
        {
            auto e = project.createNewChildElement (takeTag);
            e->setAttribute ("fichier", t.file);
            e->setAttribute ("piste", t.track);
            e->setAttribute ("nomPiste", t.trackName);
            e->setAttribute ("debut", t.start);
        }
    }

    std::vector<RunningTake> takeOut (juce::XmlElement& project)
    {
        std::vector<RunningTake> takes;

        while (auto e = project.getChildByName (takeTag))
        {
            takes.push_back ({ e->getStringAttribute ("fichier"), e->getStringAttribute ("piste"),
                               e->getStringAttribute ("nomPiste"), e->getDoubleAttribute ("debut") });
            project.removeChildElement (e, true);
        }

        return takes;
    }

    //==============================================================================
    std::optional<Found> find (const juce::File& projectFile)
    {
        const auto live = getLiveFile (projectFile);

        if (! live.existsAsFile())
            return {};

        // Le projet a été enregistré après : il contient déjà tout.
        if (projectFile.existsAsFile() && read (projectFile) != nullptr && projectFile.getLastModificationTime() > live.getLastModificationTime())
            return {};

        const auto xml = read (live);

        if (xml == nullptr)
            return {};

        return Found { live.getLastModificationTime(), ! takeOut (*xml).empty() };
    }

    //==============================================================================
    juce::String describe (juce::Time t)
    {
        const auto now = juce::Time::getCurrentTime();
        const auto clock = juce::String::formatted ("%02d:%02d", t.getHours(), t.getMinutes());
        const auto isSameDay = [] (juce::Time a, juce::Time b) { return a.getYear() == b.getYear() && a.getDayOfYear() == b.getDayOfYear(); };

        if (isSameDay (t, now))
            return U ("Aujourd'hui à ") + clock;

        if (isSameDay (t, now - juce::RelativeTime::days (1)))
            return U ("Hier à ") + clock;

        return juce::String::formatted ("%02d/%02d/%d", t.getDayOfMonth(), t.getMonth() + 1, t.getYear()) + U (" à ") + clock;
    }

    std::vector<Version> findVersions (const juce::File& projectFile)
    {
        std::vector<Version> versions;

        for (auto& f : getFolder (projectFile).findChildFiles (juce::File::findFiles, false, "*.studio"))
            if (const bool saved = f.getFileName().startsWith (savedPrefix); saved || f.getFileName().startsWith (unsavedPrefix))
                versions.push_back ({ f, f.getLastModificationTime(), describe (f.getLastModificationTime()), saved });

        std::sort (versions.begin(), versions.end(), [] (auto& a, auto& b) { return a.time > b.time; });
        return versions;
    }

    juce::File findBestCopy (const juce::File& projectFile)
    {
        // La plus récente de toutes : le travail en cours, la jumelle, puis les versions datées.
        std::vector<juce::File> candidates { getLiveFile (projectFile), getTwinFile (projectFile) };

        for (auto& v : findVersions (projectFile))
            candidates.push_back (v.file);

        std::erase_if (candidates, [] (auto& f) { return read (f) == nullptr; });

        if (candidates.empty())
            return {};

        return *std::max_element (candidates.begin(), candidates.end(), [] (auto& a, auto& b) { return a.getLastModificationTime() < b.getLastModificationTime(); });
    }

    //==============================================================================
    static juce::File getNewVersionFile (const juce::File& projectFile, juce::Time time, bool wasSaved)
    {
        const auto name = (wasSaved ? savedPrefix : unsavedPrefix)
                            + juce::String::formatted ("%04d-%02d-%02d", time.getYear(), time.getMonth() + 1, time.getDayOfMonth())
                            + U (" à ") + juce::String::formatted ("%02dh%02d", time.getHours(), time.getMinutes());

        return getFolder (projectFile).getNonexistentChildFile (name, ".studio", true);
    }

    static void removeOldVersions (const juce::File& projectFile)
    {
        const auto versions = findVersions (projectFile);

        for (size_t i = maxVersions; i < versions.size(); ++i)
            versions[i].file.deleteFile();
    }

    juce::Result keep (const juce::File& source, const juce::File& projectFile, bool wasSaved)
    {
        if (read (source) == nullptr)
            return juce::Result::fail (U ("Ce fichier n'est pas un projet valide : ") + source.getFileName());

        const auto time = source.getLastModificationTime();
        const auto target = getNewVersionFile (projectFile, time, wasSaved);
        const auto result = safefile::copy (source, target);

        if (result.wasOk())
            target.setLastModificationTime (time);

        removeOldVersions (projectFile);
        return result;
    }

    juce::Result setAside (const juce::File& projectFile)
    {
        const auto file = getLiveFile (projectFile);

        if (! file.existsAsFile())
            return juce::Result::ok();

        // Abîmé : il n'y a rien à garder.
        const auto result = read (file) != nullptr ? keep (file, projectFile, false) : juce::Result::ok();

        if (result.wasOk())
            file.deleteFile();

        return result;
    }

    void keepDamaged (const juce::File& projectFile)
    {
        if (projectFile.getSize() > 0)
            juce::ignoreUnused (safefile::copy (projectFile, getFolder (projectFile).getNonexistentChildFile (U ("Projet abîmé"), ".bak", true)));
    }

    bool isTimeForAVersion (const juce::File& projectFile)
    {
        // Un projet encore vide ne mérite pas une version.
        if (! projectFile.loadFileAsString().contains ("<" + te::IDs::AUDIOCLIP.toString()))
            return false;

        const auto limit = projectFile.getLastModificationTime() - juce::RelativeTime::minutes (minutesBetweenVersions);

        for (auto& v : findVersions (projectFile))
            if (v.wasSaved)
                return v.time < limit;

        return true;
    }

    //==============================================================================
    void protectSettings (const juce::File& settings)
    {
        const auto copy = settings.getSiblingFile (settings.getFileNameWithoutExtension() + ".secours" + settings.getFileExtension());
        auto isHealthy = [] (const juce::File& f)
        {
            const auto xml = f.existsAsFile() ? juce::parseXML (f) : nullptr;
            return xml != nullptr && xml->hasTagName ("PROPERTIES");
        };

        if (isHealthy (settings))
        {
            if (! copy.existsAsFile() || copy.loadFileAsString() != settings.loadFileAsString())
                juce::ignoreUnused (safefile::copy (settings, copy));
        }
        else if (settings.existsAsFile() && isHealthy (copy))
        {
            // Une coupure de courant remplit parfois un fichier de vide.
            juce::ignoreUnused (safefile::copy (copy, settings));
        }
    }
}
