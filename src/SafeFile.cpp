// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
#include "SafeFile.h"

#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

namespace safefile
{
Trial trial;

bool canWrite (juce::int64 bytes)
{
    if (trial.writable < 0)
        return true;

    if (trial.writable >= bytes)
        return trial.writable -= bytes, true;

    trial.writable = 0;
    return false;
}

static const juce::String readyMark (".en-cours-");
static constexpr int markDigits = 8;

juce::File getReadyFile (const juce::File& target)
{
    const auto number = juce::String::toHexString (juce::Random::getSystemRandom().nextInt()).paddedLeft ('0', markDigits);
    return target.getSiblingFile (target.getFileNameWithoutExtension() + readyMark + number + target.getFileExtension());
}

void removeLeftovers (const juce::File& folder)
{
    for (auto& f : folder.findChildFiles (juce::File::findFiles, false, "*" + readyMark + "*"))
        if (const auto number = f.getFileNameWithoutExtension().fromLastOccurrenceOf (readyMark, false, false);
            number.length() == markDigits && number.containsOnly ("0123456789abcdef"))
            f.deleteFile();

    // Ceux de MediaCodec : un import coupé par un plantage.
    for (auto& f : folder.findChildFiles (juce::File::findFiles, false, "~posavoix-*.tmp"))
        if (const auto id = f.getFileNameWithoutExtension().fromLastOccurrenceOf ("-", false, false); id.length() == 32 && id.containsOnly ("0123456789abcdef"))
            f.deleteFile();
}

juce::Result flush (const juce::File& file)
{
    const auto handle = CreateFileW (file.getFullPathName().toWideCharPointer(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                     nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);

    if (handle == INVALID_HANDLE_VALUE)
        return juce::Result::fail (explainFailure (file));

    const bool ok = FlushFileBuffers (handle) != 0;
    CloseHandle (handle);
    return ok ? juce::Result::ok() : juce::Result::fail (explainFailure (file));
}

juce::Result replace (const juce::File& ready, const juce::File& target)
{
    DWORD error = 0;

    // Un antivirus ou une synchronisation peut tenir l'ancien fichier un instant.
    for (int i = 0; i < 12; ++i)
    {
        if (MoveFileExW (ready.getFullPathName().toWideCharPointer(), target.getFullPathName().toWideCharPointer(),
                         MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            return juce::Result::ok();

        error = GetLastError();

        if (! ready.existsAsFile() || target.isDirectory())
            break;

        juce::Thread::sleep (60);
    }

    SetLastError (error);
    return juce::Result::fail (explainFailure (target));
}

juce::Result write (const juce::File& target, const void* data, size_t size)
{
    if (auto r = target.getParentDirectory().createDirectory(); r.failed())
        return juce::Result::fail (explainFailure (target));

    const auto ready = getReadyFile (target);
    bool ok = false;

    if (canWrite ((juce::int64) size))
    {
        juce::FileOutputStream out (ready);
        ok = out.openedOk() && out.write (data, size);
        out.flush();        // attend l'écriture réelle sur le disque
        ok = ok && out.getStatus().wasOk();
    }

    if (! ok || ready.getSize() != (juce::int64) size)
    {
        const auto why = explainFailure (target);
        ready.deleteFile();
        return juce::Result::fail (why);
    }

    const auto result = replace (ready, target);

    if (result.failed())
        ready.deleteFile();

    return result;
}

juce::Result write (const juce::File& target, const juce::String& text)
{
    return write (target, text.toRawUTF8(), text.getNumBytesAsUTF8());
}

juce::Result copy (const juce::File& source, const juce::File& target)
{
    if (auto r = target.getParentDirectory().createDirectory(); r.failed())
        return juce::Result::fail (explainFailure (target));

    if (! source.existsAsFile())
        return juce::Result::fail (U ("Ce fichier n'existe plus : ") + source.getFullPathName());

    const auto ready = getReadyFile (target);

    if (! canWrite (source.getSize()) || ! source.copyFileTo (ready) || ready.getSize() != source.getSize())
    {
        const auto why = explainFailure (target);
        ready.deleteFile();
        return juce::Result::fail (why);
    }

    // Un fichier protégé contre l'écriture (clé USB, téléchargement) donnerait une copie protégée aussi.
    ready.setReadOnly (false);
    auto result = flush (ready);

    if (result.wasOk())
        result = replace (ready, target);

    if (result.failed())
        ready.deleteFile();

    return result;
}

juce::int64 getFreeSpace (const juce::File& file)
{
    if (trial.freeSpace >= 0)
        return trial.freeSpace;

    // Le fichier n'existe peut-être pas encore : Windows a besoin d'un dossier réel.
    auto folder = file;

    while (! folder.isDirectory() && folder.getParentDirectory() != folder)
        folder = folder.getParentDirectory();

    ULARGE_INTEGER available {};
    return GetDiskFreeSpaceExW (folder.getFullPathName().toWideCharPointer(), &available, nullptr, nullptr) ? (juce::int64) available.QuadPart
                                                                                                           : std::numeric_limits<juce::int64>::max();
}

juce::String describeSize (juce::int64 bytes)
{
    const auto megabytes = (double) bytes / (1024.0 * 1024.0);

    if (megabytes >= 1024.0)
        return juce::String (megabytes / 1024.0, 1).replaceCharacter ('.', ',') + " Go";

    return juce::String (juce::jmax (megabytes > 0.0 ? 1 : 0, juce::roundToInt (megabytes))) + " Mo";
}

juce::String explainFailure (const juce::File& file)
{
    const auto error = GetLastError();
    const auto folder = file.getParentDirectory();
    const auto free = getFreeSpace (file);

    if (free < 20 * 1024 * 1024 || trial.writable == 0 || error == ERROR_DISK_FULL || error == ERROR_HANDLE_DISK_FULL)
        return U ("Il n'y a plus de place sur le disque ") + file.getFullPathName().substring (0, 2)
                 + U (" (reste : ") + describeSize (trial.writable == 0 ? 0 : free) + U ("). Libère de la place, puis réessaie.");

    if (error == ERROR_SHARING_VIOLATION || error == ERROR_LOCK_VIOLATION || (error == ERROR_ACCESS_DENIED && file.existsAsFile() && file.hasWriteAccess()))
        return U ("Un autre logiciel utilise ce fichier : ") + file.getFileName() + U (". Ferme-le, puis réessaie.");

    if (error == ERROR_ACCESS_DENIED || error == ERROR_WRITE_PROTECT || (folder.exists() && ! folder.hasWriteAccess()))
        return U ("Windows ne permet pas d'écrire dans ce dossier : ") + folder.getFullPathName() + U (". Choisis un autre dossier, par exemple « Musique ».");

    if (! folder.getParentDirectory().exists())
        return U ("Ce dossier n'est plus accessible : ") + folder.getFullPathName() + U (". Si c'est une clé USB ou un disque, rebranche-le.");

    return U ("Impossible d'écrire ce fichier : ") + file.getFullPathName() + U (". Vérifie que le disque n'est pas plein.");
}
}
