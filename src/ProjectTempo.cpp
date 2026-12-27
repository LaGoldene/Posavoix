// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
#include "ProjectTempo.h"
#include "ProjectKey.h"

const juce::Identifier ProjectTempo::type ("RYTHME");

namespace
{
    const juce::Identifier soundType ("SON"), fileProp ("fichier"), bpmProp ("bpm"), statusProp ("resultat"), confidenceProp ("confiance"), firstBeatProp ("premierTemps"),
                           secondsProp ("duree"), wantedProp ("demande"), manualProp ("manuel"), manualFileProp ("manuelPour"), baseProp ("depart");
    constexpr const char* statusNames[] = { "sur", "probable", "aucun" };
    constexpr int maxSounds = 32;

    juce::ValueTree find (const te::Edit& edit)     { return edit.state.getChildWithName (ProjectTempo::type); }

    /** Garde aussi le BPM d'avant, pour pouvoir y revenir. */
    juce::ValueTree getOrCreate (te::Edit& edit)
    {
        auto root = edit.state.getOrCreateChildWithName (ProjectTempo::type, nullptr);

        if (! root.hasProperty (baseProp))
            root.setProperty (baseProp, ProjectTempo::getBpm (edit), nullptr);

        return root;
    }

    std::optional<TempoAnalysis> read (const juce::ValueTree& s)
    {
        const auto status = juce::StringArray (statusNames, (int) std::size (statusNames)).indexOf (s[statusProp].toString());

        if (status < 0)
            return {};

        TempoAnalysis a;
        a.status = (TempoAnalysis::Status) status;
        a.bpm = s[bpmProp];
        a.confidence = s[confidenceProp];
        a.firstBeat = s[firstBeatProp];

        if (a.isUsable() && ! (a.bpm >= ProjectTempo::slowest && a.bpm <= ProjectTempo::fastest && std::isfinite (a.firstBeat)))
            return {};

        return a;
    }

    std::optional<double> getWantedBpm (const te::Edit& edit)
    {
        const auto root = find (edit);

        if (! root.isValid())
            return {};

        if (const auto manual = ProjectTempo::getManual (edit); manual.has_value())
            return manual;

        const auto found = ProjectTempo::getFound (edit);
        return found.has_value() ? found->analysis.bpm : (double) root.getProperty (baseProp, 120.0);
    }
}

//==============================================================================
std::optional<ProjectTempo::Found> ProjectTempo::getFound (const te::Edit& edit)
{
    std::optional<Found> best;
    double bestLength = 0.0;

    for (auto s : find (edit))
    {
        const auto analysis = read (s);

        if (! analysis.has_value() || ! analysis->isUsable())
            continue;

        const double length = s[wantedProp] ? 1.0e9 : (double) s[secondsProp];

        if (length <= bestLength)
            continue;

        if (const auto clips = ProjectKey::findClips (edit, s[fileProp].toString()); ! clips.isEmpty())
        {
            const auto position = clips.getFirst()->getPosition();
            best = Found { *analysis, s[fileProp].toString(), position.getStart().inSeconds() - position.getOffset().inSeconds() + analysis->firstBeat };
            bestLength = length;
        }
    }

    return best;
}

std::optional<TempoAnalysis> ProjectTempo::getAnalysisOf (const te::Edit& edit, const juce::String& fileName)
{
    return read (find (edit).getChildWithProperty (fileProp, fileName));
}

void ProjectTempo::setAnalysis (te::Edit& edit, const TempoAnalysis& a, const juce::String& fileName, double seconds, bool wanted)
{
    auto root = getOrCreate (edit);

    if (auto old = root.getChildWithProperty (fileProp, fileName); old.isValid())
        root.removeChild (old, nullptr);

    if (wanted)
        for (auto s : root)
            s.removeProperty (wantedProp, nullptr);

    juce::ValueTree s (soundType, { { fileProp, fileName }, { statusProp, statusNames[(int) a.status] }, { bpmProp, a.bpm }, { confidenceProp, a.confidence },
                                    { firstBeatProp, a.firstBeat }, { secondsProp, seconds } });

    if (wanted)
        s.setProperty (wantedProp, true, nullptr);

    root.appendChild (s, nullptr);

    for (int i = 0; root.getNumChildren() > maxSounds && i < root.getNumChildren();)
        if (! ProjectKey::hasClip (edit, root.getChild (i)[fileProp].toString()))
            root.removeChild (i, nullptr);
        else
            ++i;
}

//==============================================================================
std::optional<double> ProjectTempo::getManual (const te::Edit& edit)
{
    const double bpm = find (edit)[manualProp];
    return bpm >= slowest && bpm <= fastest ? std::optional (bpm) : std::nullopt;
}

void ProjectTempo::setManual (te::Edit& edit, std::optional<double> bpm)
{
    auto root = getOrCreate (edit);
    auto um = &edit.getUndoManager();

    if (bpm.has_value())
    {
        const auto found = getFound (edit);
        root.setProperty (manualFileProp, found.has_value() ? found->fileName : juce::String(), um);
        root.setProperty (manualProp, juce::jlimit (slowest, fastest, *bpm), um);
    }
    else
    {
        root.removeProperty (manualFileProp, um);
        root.removeProperty (manualProp, um);
    }
}

bool ProjectTempo::isChoiceOutdated (const te::Edit& edit)
{
    const auto file = find (edit)[manualFileProp].toString();
    return getManual (edit).has_value() && file.isNotEmpty() && ! ProjectKey::hasClip (edit, file);
}

//==============================================================================
double ProjectTempo::getBpm (const te::Edit& edit)      { return edit.tempoSequence.getTempo (0)->getBpm(); }

double ProjectTempo::getAnchor (const te::Edit& edit)
{
    const auto found = getFound (edit);
    return found.has_value() ? found->anchor : 0.0;
}

bool ProjectTempo::isPending (const te::Edit& edit)
{
    const auto wanted = getWantedBpm (edit);
    return wanted.has_value() && std::abs (*wanted - getBpm (edit)) > 0.001;
}

bool ProjectTempo::apply (te::Edit& edit)
{
    if (! isPending (edit))
        return false;

    const auto bpm = *getWantedBpm (edit);

    // Le BPM trouvé reste même si le beat s'en va : le métronome et les échos ne changent pas tout seuls.
    if (! getManual (edit).has_value())
        getOrCreate (edit).setProperty (baseProp, bpm, nullptr);

    // On écrit directement la valeur : la fonction du moteur déplacerait tous les sons pour les garder sur les mêmes temps.
    edit.tempoSequence.getTempo (0)->state.setProperty (te::IDs::bpm, bpm, nullptr);
    edit.tempoSequence.updateTempoData();
    return true;
}

//==============================================================================
juce::String ProjectTempo::describe (double bpm)
{
    auto text = juce::String (bpm, 2);

    if (text.containsChar ('.'))
        text = text.trimCharactersAtEnd ("0").trimCharactersAtEnd (".");

    return text.replaceCharacter ('.', ',');
}

TempoAnalysis ProjectTempo::combine (TempoAnalysis a, std::optional<double> written)
{
    using Status = TempoAnalysis::Status;

    if (! written.has_value() || *written < slowest || *written > fastest)
        return a;

    const auto near = [&] (double ratio) { return a.isUsable() && std::abs (*written / (a.bpm * ratio) - 1.0) < 0.015; };

    // Le nom et l'écoute sont d'accord, ou comptent simplement deux fois plus ou moins vite : c'est le nom qui fait foi.
    if (near (1.0) || near (2.0) || near (0.5))
    {
        // Un nombre rond dans le nom ne doit pas effacer un 142,3 bien mesuré.
        if (! (near (1.0) && a.status == Status::sure && std::abs (*written - a.bpm) > 0.3 && std::abs (*written - std::round (*written)) < 0.001))
            a.bpm = *written;

        a.status = Status::sure;
        a.confidence = 1.0;
    }
    else if (a.status != Status::sure)
    {
        a.bpm = *written;
        a.status = Status::likely;
        a.confidence = 0.5;
    }

    return a;
}
