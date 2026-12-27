// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
// L'export : de la vérification avant de partir jusqu'au fichier fini, sans jamais toucher à l'ancien fichier avant la fin.
#include "Session.h"
#include "MediaCodec.h"
#include "SafeFile.h"

/*  1. Le moteur mélange tout dans un fichier provisoire en 32 bits flottants, où rien ne sature.
    2. On mesure ce mélange. S'il est trop fort, trop bas ou muet, le musicien choisit quoi faire.
    3. Le vrai fichier (WAV ou MP3) est écrit à côté de sa destination, puis prend sa place d'un seul coup.
*/
struct Session::ExportJob
{
    juce::File destination, rendered;
    std::function<void (const ExportEnd&)> finished;
    std::shared_ptr<te::EditRenderer::Handle> render;
    std::atomic<bool> cancelled { false };
    std::atomic<float> written { 0.0f };
    double seconds = 0.0;
    bool asking = false;

    ~ExportJob()    { rendered.deleteFile(); }
};

namespace
{
    constexpr double exportRate = 44100.0;
    constexpr int mp3Quality = 320;
    constexpr float silence = 0.001f;               // -60 dB
    constexpr float tooQuiet = 0.25f;               // -12 dB
    constexpr float tooLoud = 1.012f;               // +0,1 dB : en dessous, ça ne s'entend pas
    constexpr float idealPeak = 0.891f;             // -1 dB, la marge que demandent les sites de musique
    constexpr juce::int64 spareSpace = 50 * 1024 * 1024;

    bool isMp3 (const juce::File& f)        { return f.hasFileExtension ("mp3"); }

    std::unique_ptr<juce::AudioFormatReader> openWav (const juce::File& f)
    {
        return std::unique_ptr<juce::AudioFormatReader> (juce::WavAudioFormat().createReaderFor (f.createInputStream().release(), true));
    }

    juce::Result cutShort (const juce::File& f)
    {
        return juce::Result::fail (U ("Le fichier n'a pas pu être écrit en entier. ") + safefile::explainFailure (f));
    }

    /** Écrit le WAV 24 bits définitif. */
    juce::Result writeFinalWav (juce::AudioFormatReader& source, float gain, const juce::File& target, const std::function<bool (float)>& progress)
    {
        std::unique_ptr<juce::OutputStream> stream = target.createOutputStream();

        if (stream == nullptr)
            return juce::Result::fail (safefile::explainFailure (target));

        std::unique_ptr<juce::AudioFormatWriter> writer (juce::WavAudioFormat().createWriterFor (stream.get(), source.sampleRate, source.numChannels, 24, {}, 0));

        if (writer == nullptr)
            return cutShort (target);

        stream.release();
        constexpr int blockSize = 65536;
        juce::AudioBuffer<float> block ((int) source.numChannels, blockSize);

        for (juce::int64 pos = 0; pos < source.lengthInSamples; pos += blockSize)
        {
            const auto num = (int) juce::jmin ((juce::int64) blockSize, source.lengthInSamples - pos);

            if (! source.read (&block, 0, num, pos, true, true))
                return juce::Result::fail (U ("Le mélange n'a pas pu être relu. Réessaie l'export."));

            for (int ch = 0; ch < block.getNumChannels(); ++ch)
            {
                auto data = block.getWritePointer (ch);

                for (int i = 0; i < num; ++i)
                    data[i] = std::isfinite (data[i]) ? juce::jlimit (-1.0f, 1.0f, data[i] * gain) : 0.0f;
            }

            if (! safefile::canWrite ((juce::int64) num * 3 * block.getNumChannels()) || ! writer->writeFromAudioSampleBuffer (block, 0, num))
                return cutShort (target);

            if (! progress ((float) (pos + num) / (float) source.lengthInSamples))
                return juce::Result::fail ({});
        }

        const auto expected = source.lengthInSamples * 3 * block.getNumChannels();
        writer.reset();
        return target.getSize() > expected ? juce::Result::ok() : cutShort (target);
    }
}

//==============================================================================
Session::ExportCheck Session::checkExport() const
{
    ExportCheck c;

    if (edit == nullptr)
        return c;

    c.isEmpty = edit->getLength() <= te::TimeDuration();
    bool anySolo = false, anyHeard = false;

    for (auto track : getTracks())
        anySolo = anySolo || track->isSolo (false);

    for (auto track : getTracks())
    {
        if (track->getClips().isEmpty())
            continue;

        const bool muted = track->isMuted (false), solo = track->isSolo (false);

        if (muted)
            c.muted.add (track->getName());
        else if (anySolo && ! solo)
            c.hiddenBySolo.add (track->getName());
        else
            anyHeard = true;

        if (anySolo && solo)
            c.solo.add (track->getName());
    }

    c.nothingHeard = ! c.isEmpty && ! anyHeard;

    for (auto& sound : sounds::findMissing (*edit))
        if (sound.isHeard)
            c.missing.addIfNotAlreadyThere (sound.name);

    return c;
}

void Session::stopSolo()
{
    for (auto track : getTracks())
        if (track->isSolo (false))
            track->setSolo (false);
}

te::Renderer::Parameters Session::createExportParameters (const juce::File& destination) const
{
    te::Renderer::Parameters p (*edit);
    p.destFile = destination;
    p.audioFormat = engine.getAudioFileFormatManager().getWavFormat();
    p.bitDepth = 32;        // en flottant : ce qui dépasse n'est pas perdu
    p.sampleRateForAudio = exportRate;
    p.blockSizeForAudio = 512;
    p.time = { te::TimePosition(), getEndWithTails() };
    p.canRenderInMono = false;
    p.useMasterPlugins = true;
    p.checkNodesForAudio = false;
    p.tracksToDo = te::toBitSet (te::getAllTracks (*edit));
    return p;
}

//==============================================================================
static juce::Result checkDestination (const juce::File& destination, const juce::File& audioFolder, const juce::File& rescueFolder)
{
    if (destination.isAChildOf (audioFolder) || destination.isAChildOf (rescueFolder))
        return juce::Result::fail (U ("Ce dossier contient les sons de ton projet : ta chanson pourrait en remplacer un. Choisis un autre dossier, par exemple Musique."));

    if (destination.isDirectory() || destination.getParentDirectory().createDirectory().failed())
        return juce::Result::fail (safefile::explainFailure (destination));

    // Mieux vaut le dire avant d'avoir travaillé. Ouvrir ainsi un fichier existant ne le change pas.
    if (destination.existsAsFile())
        if (juce::FileOutputStream test (destination); test.failedToOpen())
            return juce::Result::fail (safefile::explainFailure (destination));

    return juce::Result::ok();
}

juce::Result Session::startExport (const juce::File& destination, std::function<void (const ExportEnd&)> finished)
{
    if (edit == nullptr || isExporting() || isRecording())
        return juce::Result::fail (U ("L'export n'est pas possible pour le moment."));

    if (edit->getLength() <= te::TimeDuration())
        return juce::Result::fail (U ("Le projet est vide : importe un beat ou enregistre ta voix d'abord."));

    if (isMp3 (destination) && ! MediaCodec::canWriteMp3())
        return juce::Result::fail (U ("Il manque à ce Windows de quoi écrire un MP3. Choisis plutôt un fichier WAV."));

    if (const auto r = checkDestination (destination, getAudioFolder(), rescue::getFolder (projectFile)); r.failed())
        return r;

    auto& temporary = engine.getTemporaryFileManager();
    temporary.getTempDirectory().createDirectory();

    auto job = std::make_shared<ExportJob>();
    job->destination = destination;
    // Le moteur efface à son démarrage les fichiers « temp_ » qu'un arrêt brutal aurait laissés.
    job->rendered = temporary.getTempFile ("temp_export_" + juce::String::toHexString (juce::Random::getSystemRandom().nextInt64()) + ".wav");
    job->finished = std::move (finished);
    job->seconds = te::toDuration (getEndWithTails()).inSeconds();

    // Il faut la place du mélange provisoire, puis celle du fichier définitif, souvent sur le même disque.
    const auto mixSize = (juce::int64) (job->seconds * exportRate * 8.0);
    const auto finalSize = (juce::int64) (job->seconds * (isMp3 (destination) ? mp3Quality * 125.0 : exportRate * 6.0));
    const auto needed = mixSize + finalSize + spareSpace;

    for (auto& f : { job->rendered, destination })
        if (const auto free = safefile::getFreeSpace (f); free < needed)
            return juce::Result::fail (U ("Il n'y a plus assez de place sur le disque ") + f.getFullPathName().substring (0, 2) + U (" pour l'export : il faut ")
                                         + safefile::describeSize (needed) + U (", il reste ") + safefile::describeSize (free) + U (". Vide la corbeille ou enlève de gros fichiers, puis réessaie."));

    edit->getTransport().stop (false, true);

    if (hasUnsavedChanges())
        writeLiveCopy (true);       // si l'export fait tomber le logiciel, rien n'est perdu

    exportJob = job;
    juce::WeakReference<Session> weak (this);

    job->render = te::EditRenderer::render (createExportParameters (job->rendered),
        [weak, job] (tl::expected<juce::File, std::string> result)
        {
            const auto outcome = result ? juce::Result::ok() : juce::Result::fail (juce::String::fromUTF8 (result.error().c_str()));

            juce::MessageManager::callAsync ([weak, job, outcome]
            {
                if (weak == nullptr || weak->exportJob != job)
                    return;

                // En se terminant, l'export demande un dernier travail au thread principal. L'attendre ici
                // bloquerait les deux : un autre thread l'attend, puis prévient quand tout est fini.
                std::thread ([weak, job, outcome, handle = std::move (job->render)]() mutable
                {
                    handle.reset();
                    juce::MessageManager::callAsync ([weak, job, outcome] { if (weak != nullptr && weak->exportJob == job) weak->measureExport (outcome); });
                }).detach();
            });
        });

    return juce::Result::ok();
}

/** Le mélange est prêt : est-il entier, et à quel niveau ? */
void Session::measureExport (juce::Result outcome)
{
    edit->getTransport().ensureContextAllocated();
    auto job = exportJob;

    if (job->cancelled)
        return endExport (juce::Result::fail ({}));

    if (outcome.failed())
        return endExport (juce::Result::fail (safefile::getFreeSpace (job->rendered) < spareSpace ? safefile::explainFailure (job->rendered) : outcome.getErrorMessage()));

    exportPool.addJob ([job, weak = juce::WeakReference<Session> (this)]
    {
        auto result = juce::Result::ok();
        float peak = 0.0f;

        // Disque plein : le moteur s'arrête d'écrire sans rien dire. La longueur le trahit.
        if (const auto reader = openWav (job->rendered); reader == nullptr || (double) reader->lengthInSamples < job->seconds * exportRate - 2048.0
             || ! safefile::canWrite (juce::jmin (job->rendered.getSize(), (juce::int64) 1024 * 1024)))      // la seconde moitié ne sert qu'aux tests
            result = cutShort (job->rendered);
        else
            for (juce::int64 pos = 0; pos < reader->lengthInSamples && ! job->cancelled; pos += 1 << 20)
            {
                juce::Range<float> levels[2];
                reader->readMaxLevels (pos, juce::jmin ((juce::int64) (1 << 20), reader->lengthInSamples - pos), levels, juce::jmin (2, (int) reader->numChannels));

                for (auto& l : levels)
                    for (auto v : { -l.getStart(), l.getEnd() })
                        if (std::isfinite (v))
                            peak = juce::jmax (peak, v);
            }

        juce::MessageManager::callAsync ([weak, job, result, peak]
        {
            if (weak == nullptr || weak->exportJob != job)
                return;

            if (result.failed() || job->cancelled)
                return weak->endExport (job->cancelled ? juce::Result::fail ({}) : result);

            ExportLevel level;
            level.peakDb = juce::Decibels::gainToDecibels (peak);
            level.kind = peak < silence ? ExportLevel::Kind::silent : peak < tooQuiet ? ExportLevel::Kind::quiet : peak > tooLoud ? ExportLevel::Kind::loud : ExportLevel::Kind::good;

            if (level.kind == ExportLevel::Kind::good || weak->onExportLevel == nullptr)
                return weak->writeExport (1.0f);

            job->asking = true;
            weak->onExportLevel (level, [weak, job, peak] (ExportChoice choice)
            {
                if (weak == nullptr || weak->exportJob != job || ! std::exchange (job->asking, false))
                    return;     // fermé entre-temps

                if (choice == ExportChoice::cancel)
                {
                    job->cancelled = true;
                    return weak->endExport (juce::Result::fail ({}));
                }

                weak->writeExport (choice == ExportChoice::adjust ? idealPeak / juce::jmax (silence, peak) : 1.0f);
            });
        });
    });
}

/** Écrit le fichier définitif et le met en place. */
void Session::writeExport (float gain)
{
    exportPool.addJob ([job = exportJob, gain, weak = juce::WeakReference<Session> (this)]
    {
        const auto progress = [&job] (float done) { job->written = done; return ! job->cancelled; };
        const auto& target = job->destination;
        const auto ready = safefile::getReadyFile (target);
        auto result = juce::Result::fail (U ("Le mélange n'a pas pu être relu. Réessaie l'export."));
        auto placed = target;

        if (const auto reader = openWav (job->rendered))
            result = isMp3 (target) ? MediaCodec::writeMp3 (*reader, gain, ready, mp3Quality, progress) : writeFinalWav (*reader, gain, ready, progress);

        if (result.wasOk() && ! job->cancelled)
            result = safefile::flush (ready);

        if (result.wasOk() && ! job->cancelled)
        {
            result = safefile::replace (ready, target);

            // Un autre logiciel tient l'ancien fichier : la chanson est prête, on la garde sous un nom voisin.
            if (result.failed() && target.existsAsFile())
                if (const auto other = target.getNonexistentSibling(); safefile::replace (ready, other).wasOk())
                {
                    placed = other;
                    result = juce::Result::ok();
                }
        }

        ready.deleteFile();

        juce::MessageManager::callAsync ([weak, job, result, placed]
        {
            if (weak != nullptr && weak->exportJob == job)
                weak->endExport (result, placed);
        });
    });
}

void Session::endExport (juce::Result result, const juce::File& file)
{
    const auto job = std::exchange (exportJob, nullptr);
    ExportEnd end;
    end.result = result;
    end.file = result.wasOk() ? file : juce::File();
    end.renamed = result.wasOk() && file != job->destination;
    end.cancelled = result.failed() && job->cancelled;
    juce::WeakReference<Session> weak (this);

    if (job->finished)
        job->finished (end);

    if (weak != nullptr)
        if (auto next = std::exchange (onExportEnded, nullptr))
            next();
}

void Session::cancelExport()
{
    if (exportJob == nullptr)
        return;

    exportJob->cancelled = true;

    if (exportJob->render != nullptr)
        exportJob->render->cancel();
    else if (std::exchange (exportJob->asking, false))
        endExport (juce::Result::fail ({}));
}

float Session::getExportProgress() const
{
    if (exportJob == nullptr)
        return 0.0f;

    return exportJob->render != nullptr ? 0.9f * exportJob->render->getProgress() : 0.9f + 0.1f * exportJob->written;
}
