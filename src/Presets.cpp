// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
#include "Presets.h"

namespace
{
    constexpr const char* formatName = "studio-musique-preset";
    constexpr int formatVersion = 1;
    constexpr int maxDepth = 16;                                // un vrai preset en a quatre, une réponse de la bibliothèque cinq
    constexpr juce::int64 maxFileSize = 32 * 1024 * 1024;       // un plugin VST3 peut enregistrer beaucoup de réglages

    juce::String cleanName (const juce::String& name)
    {
        return name.removeCharacters ("\r\n\t").trim().substring (0, 60).trim();
    }
}

//==============================================================================
const std::vector<Preset>& PresetLibrary::getFactoryPresets()
{
    // La tonalité de l'autotune n'est pas donnée ici : elle dépend du beat, pas du preset.
    static const std::vector<Preset> presets = []
    {
        struct Source { const char* name; const char* description; const char* json; };

        static constexpr Source sources[]
        {
            { "Voix claire", "Propre et naturelle, pour commencer", R"([
                { "type": "studioEq", "settings": { "lowCut": 90, "mid1Freq": 350, "mid1Gain": -3, "mid2Freq": 3500, "mid2Gain": 2.5, "highFreq": 10000, "highGain": 2 } },
                { "type": "studioCompressor", "settings": { "threshold": -22, "ratio": 3, "attack": 8, "release": 120, "gain": 4 } },
                { "type": "studioReverb", "settings": { "decay": 1.2, "predelay": 25, "tone": 7000, "mix": 8 } } ])" },

            { "Rap", "Devant et percutante, presque sans écho", R"([
                { "type": "studioEq", "settings": { "lowCut": 100, "mid1Freq": 300, "mid1Gain": -3.5, "mid2Freq": 4000, "mid2Gain": 3, "highFreq": 11000, "highGain": 2.5 } },
                { "type": "studioCompressor", "settings": { "threshold": -24, "ratio": 5, "attack": 3, "release": 80, "gain": 6 } },
                { "type": "studioDelay", "settings": { "sync": 3, "feedback": 15, "tone": 3000, "mix": 6 } },
                { "type": "studioReverb", "settings": { "decay": 0.7, "predelay": 10, "tone": 6000, "mix": 5 } } ])" },

            { "Rap autotune", "Autotune rapide, écho et reverb", R"([
                { "type": "studioAutotune", "settings": { "speed": 5, "amount": 100 } },
                { "type": "studioEq", "settings": { "lowCut": 100, "mid1Freq": 300, "mid1Gain": -3, "mid2Freq": 4000, "mid2Gain": 2.5, "highFreq": 11000, "highGain": 3 } },
                { "type": "studioCompressor", "settings": { "threshold": -24, "ratio": 4, "attack": 4, "release": 100, "gain": 5 } },
                { "type": "studioDelay", "settings": { "sync": 4, "feedback": 30, "tone": 4000, "mix": 12 } },
                { "type": "studioReverb", "settings": { "decay": 1.8, "predelay": 20, "tone": 7000, "mix": 14 } } ])" },

            { "Robot", "Autotune à fond, l'effet s'entend", R"([
                { "type": "studioAutotune", "settings": { "speed": 0, "amount": 100 } },
                { "type": "studioEq", "settings": { "lowCut": 120, "mid2Freq": 3000, "mid2Gain": 3, "highFreq": 9000, "highGain": 3 } },
                { "type": "studioCompressor", "settings": { "threshold": -26, "ratio": 6, "attack": 2, "release": 80, "gain": 6 } },
                { "type": "studioReverb", "settings": { "decay": 1.4, "predelay": 15, "tone": 8000, "mix": 10 } } ])" },

            { "Chant juste", "Autotune discret, la voix reste naturelle", R"([
                { "type": "studioAutotune", "settings": { "speed": 90, "amount": 80 } },
                { "type": "studioEq", "settings": { "lowCut": 85, "mid1Freq": 400, "mid1Gain": -2, "mid2Freq": 3200, "mid2Gain": 2, "highFreq": 10000, "highGain": 2 } },
                { "type": "studioCompressor", "settings": { "threshold": -22, "ratio": 3, "attack": 10, "release": 150, "gain": 4 } },
                { "type": "studioReverb", "settings": { "decay": 2.2, "predelay": 30, "tone": 6500, "mix": 15 } } ])" },

            { "Douce et aérienne", "Longue reverb, pour les refrains et les chœurs", R"([
                { "type": "studioEq", "settings": { "lowCut": 140, "mid1Freq": 450, "mid1Gain": -4, "highFreq": 9000, "highGain": 4 } },
                { "type": "studioCompressor", "settings": { "threshold": -26, "ratio": 3, "attack": 12, "release": 200, "gain": 5 } },
                { "type": "studioDelay", "settings": { "sync": 3, "feedback": 35, "tone": 3500, "mix": 12, "pingpong": 1 } },
                { "type": "studioReverb", "settings": { "decay": 4.5, "predelay": 40, "tone": 8000, "mix": 30 } } ])" },

            { "Téléphone", "Petite voix de combiné, pour une intro", R"([
                { "type": "studioEq", "settings": { "lowCut": 500, "lowFreq": 500, "lowGain": -12, "mid2Freq": 1700, "mid2Gain": 8, "mid2Q": 0.8, "highFreq": 3200, "highGain": -18 } },
                { "type": "studioCompressor", "settings": { "threshold": -30, "ratio": 10, "attack": 1, "release": 60, "gain": 12 } } ])" },

            { "Podcast", "Voix parlée, sans bruit de fond", R"([
                { "type": "studioDenoise", "settings": { "amount": 85 } },
                { "type": "studioEq", "settings": { "lowCut": 80, "lowFreq": 140, "lowGain": 2, "mid1Freq": 400, "mid1Gain": -2.5, "mid2Freq": 3500, "mid2Gain": 2.5 } },
                { "type": "studioCompressor", "settings": { "threshold": -26, "ratio": 4, "attack": 5, "release": 150, "gain": 6 } } ])" }
        };

        std::vector<Preset> list;

        for (auto& s : sources)
        {
            list.push_back ({ U (s.name), U (s.description), juce::JSON::parse (U (s.json)), {} });
            jassert (list.back().effects.isArray());
        }

        return list;
    }();

    return presets;
}

//==============================================================================
juce::File PresetLibrary::getFileFor (const juce::String& name) const
{
    return folder.getChildFile (juce::File::createLegalFileName (cleanName (name)) + fileExtension);
}

std::vector<Preset> PresetLibrary::getSaved() const
{
    std::vector<Preset> list;

    for (auto& f : folder.findChildFiles (juce::File::findFiles, false, juce::String ("*") + fileExtension))
    {
        Preset p;

        if (read (f, p).wasOk())
            list.push_back (std::move (p));
    }

    std::sort (list.begin(), list.end(), [] (auto& a, auto& b) { return a.name.compareNatural (b.name) < 0; });
    return list;
}

juce::Result PresetLibrary::parse (const juce::String& text, juce::var& json)
{
    // Le lecteur JSON s'appelle lui-même à chaque crochet ouvert : des milliers de crochets feraient planter le studio.
    int depth = 0;
    bool quoted = false;

    for (auto p = text.getCharPointer(); ! p.isEmpty();)
    {
        const auto c = p.getAndAdvance();

        if (quoted && c == '\\' && ! p.isEmpty())
            ++p;
        else if (c == '"')
            quoted = ! quoted;
        else if (! quoted && (c == '[' || c == '{') && ++depth > maxDepth)
            return juce::Result::fail (U ("Ce texte a trop de niveaux."));
        else if (! quoted && (c == ']' || c == '}'))
            --depth;
    }

    return juce::JSON::parse (text, json);
}

juce::Result PresetLibrary::check (const juce::var& json, Preset& result)
{
    const auto notAPreset = juce::Result::fail (U ("Ce n'est pas un preset valide."));

    if (json["format"].toString() != formatName)
        return notAPreset;

    if ((int) json["version"] > formatVersion)
        return juce::Result::fail (U ("Ce preset vient d'une version plus récente de Posavoix."));

    const auto effects = json["effects"].getArray();

    if (effects == nullptr || effects->isEmpty() || effects->size() > maxEffects)
        return notAPreset;

    for (auto& e : *effects)
        if (! e["type"].isString())
            return notAPreset;

    result = { cleanName (json["name"].toString()), {}, json["effects"], {} };
    return juce::Result::ok();
}

juce::Result PresetLibrary::read (const juce::File& file, Preset& result)
{
    if (! file.existsAsFile())
        return juce::Result::fail (U ("Ce preset n'existe plus : ") + file.getFileName());

    juce::var json;

    if (file.getSize() > maxFileSize || parse (file.loadFileAsString(), json).failed())
        return juce::Result::fail (U ("Ce fichier n'est pas un preset valide : ") + file.getFileName());

    if (auto r = check (json, result); r.failed())
        return juce::Result::fail (r.getErrorMessage() + " (" + file.getFileName() + ")");

    if (result.name.isEmpty())
        result.name = file.getFileNameWithoutExtension();

    result.file = file;
    return juce::Result::ok();
}

juce::Result PresetLibrary::write (const juce::File& file, const juce::String& name, const juce::var& effects) const
{
    if (auto r = folder.createDirectory(); r.failed())
        return juce::Result::fail (U ("Impossible de créer le dossier des presets : ") + r.getErrorMessage());

    auto root = std::make_unique<juce::DynamicObject>();
    root->setProperty ("format", formatName);
    root->setProperty ("version", formatVersion);
    root->setProperty ("name", name);
    root->setProperty ("effects", effects);

    // Écrit à côté puis remplace : une coupure de courant n'abîme pas l'ancien fichier.
    juce::TemporaryFile temporary (file);

    if (! temporary.getFile().replaceWithText (juce::JSON::toString (juce::var (root.release()))) || ! temporary.overwriteTargetFileWithTemporary())
        return juce::Result::fail (U ("Impossible d'enregistrer le preset : ") + file.getFullPathName());

    return juce::Result::ok();
}

juce::Result PresetLibrary::save (const juce::String& name, const juce::var& effects)
{
    const auto cleaned = cleanName (name);

    if (juce::File::createLegalFileName (cleaned).trim().isEmpty())
        return juce::Result::fail (U ("Le nom du preset est vide."));

    return write (getFileFor (cleaned), cleaned, effects);
}

juce::Result PresetLibrary::rename (const Preset& preset, const juce::String& newName)
{
    const auto cleaned = cleanName (newName);
    const auto target = getFileFor (cleaned);

    if (juce::File::createLegalFileName (cleaned).trim().isEmpty())
        return juce::Result::fail (U ("Le nom du preset est vide."));

    if (target.existsAsFile() && target != preset.file)
        return juce::Result::fail (U ("Un preset porte déjà ce nom : ") + cleaned);

    if (auto r = write (target, cleaned, preset.effects); r.failed())
        return r;

    if (target != preset.file)
        preset.file.deleteFile();

    return juce::Result::ok();
}

juce::Result PresetLibrary::importFile (const juce::File& source, Preset& result)
{
    if (auto r = read (source, result); r.failed())
        return r;

    return source.isAChildOf (folder) ? juce::Result::ok() : add (result);
}

juce::Result PresetLibrary::add (Preset& result)
{
    if (juce::File::createLegalFileName (result.name).trim().isEmpty())
        result.name = "Preset";

    const auto original = result.name;

    for (int n = 2; exists (result.name); ++n)
    {
        // Le même preset importé deux fois ne se range qu'une fois.
        if (Preset existing; read (getFileFor (result.name), existing).wasOk()
              && juce::JSON::toString (existing.effects) == juce::JSON::toString (result.effects))
        {
            result = existing;
            return juce::Result::ok();
        }

        result.name = original.substring (0, 56).trim() + " " + juce::String (n);
    }

    result.file = getFileFor (result.name);
    return write (result.file, result.name, result.effects);
}
