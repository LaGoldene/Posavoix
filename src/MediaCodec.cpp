// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
#include "MediaCodec.h"

#ifndef NOMINMAX
 #define NOMINMAX
#endif

#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mftransform.h>
#include <mferror.h>
#include <wrl/client.h>
#include <wrl/implements.h>

#include <algorithm>
#include <cmath>
#include <deque>
#include <initializer_list>
#include <limits>
#include <memory>
#include <numeric>
#include <optional>
#include <span>
#include <thread>
#include <utility>
#include <vector>

#pragma comment (lib, "mfuuid.lib")     // des identifiants seulement : les DLL sont chargées à la demande
#pragma comment (lib, "ole32.lib")

namespace
{
    using Microsoft::WRL::ComPtr;

    juce::String U (const char* utf8)       { return juce::String::fromUTF8 (utf8); }

    //==============================================================================
    /** « nom.m4a » suivi de ce qui ne va pas et de quoi faire. */
    juce::Result failAbout (const juce::File& f, const char* problem)
    {
        return juce::Result::fail (U ("« ") + f.getFileName() + U (" » ") + U (problem));
    }

    juce::Result stopped()                  { return juce::Result::fail (U ("Arrêté à ta demande.")); }

    juce::Result cutShort (const juce::File& f)
    {
        return failAbout (f, "est incomplet : la copie s'est arrêtée en route. Recopie-le depuis ton téléphone, puis réessaie.");
    }

    juce::Result noSoundIn (const juce::File& f)
    {
        return failAbout (f, "ne contient pas de son : c'est une image ou une vidéo muette.");
    }

    juce::Result noMediaTools()
    {
        return juce::Result::fail (U ("Il manque à ce Windows de quoi lire et écrire ces sons. Dans les Paramètres de Windows, ouvre "
                                      "« Fonctionnalités facultatives », ajoute le « Pack de fonctionnalités multimédias », puis redémarre le PC."));
    }

    /** Pourquoi ce son n'a pas pu être lu. */
    juce::Result readError (HRESULT hr, const juce::File& f)
    {
        if (hr == E_OUTOFMEMORY)
            return juce::Result::fail (U ("Il n'y a plus assez de mémoire. Ferme d'autres logiciels, puis réessaie."));

        if (HRESULT_FACILITY (hr) == FACILITY_WIN32)
        {
            switch (HRESULT_CODE (hr))
            {
                case ERROR_FILE_NOT_FOUND:
                case ERROR_PATH_NOT_FOUND:
                    return failAbout (f, "n'existe plus à cet endroit. Il a peut-être été déplacé ou supprimé.");

                case ERROR_ACCESS_DENIED:
                case ERROR_SHARING_VIOLATION:
                case ERROR_LOCK_VIOLATION:
                    return failAbout (f, "est bloqué par Windows ou par un autre logiciel. Ferme les logiciels qui l'utilisent, puis réessaie.");

                case ERROR_NOT_READY:
                case ERROR_DEV_NOT_EXIST:
                case ERROR_DEVICE_NOT_CONNECTED:
                case ERROR_NO_SUCH_DEVICE:
                case ERROR_BAD_NETPATH:
                case ERROR_NETNAME_DELETED:
                case ERROR_UNEXP_NET_ERR:
                case ERROR_CRC:
                case ERROR_IO_DEVICE:
                case ERROR_SEM_TIMEOUT:
                case ERROR_TIMEOUT:
                case ERROR_CLOUD_FILE_PROVIDER_NOT_RUNNING:
                case ERROR_CLOUD_FILE_NETWORK_UNAVAILABLE:
                case ERROR_CLOUD_FILE_UNSUCCESSFUL:
                    return failAbout (f, "ne peut pas être lu là où il est. S'il est sur un téléphone, une clé USB ou internet, copie-le d'abord sur ce PC.");

                default:
                    break;      // Windows dit aussi « paramètre incorrect » pour un fichier abîmé
            }
        }

        // Les droits d'auteur : une plage de codes pour Windows Media, une autre pour Media Foundation.
        if (const auto code = HRESULT_CODE (hr); hr == MF_E_DRM_UNSUPPORTED || (code >= 0x2711 && code <= 0x2fff) || (code >= 0x7148 && code <= 0x7187))
            return failAbout (f, "est protégé contre la copie. Un titre acheté ou loué avec cette protection ne peut pas être importé.");

        switch (hr)
        {
            case MF_E_UNSUPPORTED_BYTESTREAM_TYPE:
            case MF_E_TOPO_CODEC_NOT_FOUND:
            case MF_E_INVALIDMEDIATYPE:
            case MF_E_UNSUPPORTED_FORMAT:
            case MF_E_INVALID_FORMAT:
                return failAbout (f, "n'est pas un son que Windows sait lire. Convertis-le en MP3 ou en WAV, puis réessaie.");

            default:
                return failAbout (f, "est abîmé ou incomplet. Recopie-le depuis ton téléphone, puis réessaie.");
        }
    }

    /** Pourquoi le fichier n'a pas pu être écrit. */
    juce::Result writeError (DWORD error, const juce::File& f)
    {
        switch (error)
        {
            case ERROR_DISK_FULL:
            case ERROR_HANDLE_DISK_FULL:
            case ERROR_DISK_QUOTA_EXCEEDED:
                return juce::Result::fail (U ("Le disque est plein. Libère de la place ou choisis un autre disque, puis réessaie."));

            case ERROR_FILE_TOO_LARGE:
                return juce::Result::fail (U ("Ce son est trop gros pour ce disque. Choisis un autre disque, puis réessaie."));

            case ERROR_PATH_NOT_FOUND:
            case ERROR_FILE_NOT_FOUND:
            case ERROR_DIRECTORY:
                return juce::Result::fail (U ("Ce dossier n'existe pas ou plus : ") + f.getParentDirectory().getFullPathName() + U (". Choisis-en un autre."));

            case ERROR_ACCESS_DENIED:
            case ERROR_WRITE_PROTECT:
                return juce::Result::fail (U ("Windows refuse d'écrire dans ce dossier : ") + f.getParentDirectory().getFullPathName() + U (". Choisis-en un autre, par exemple Musique."));

            case ERROR_SHARING_VIOLATION:
            case ERROR_LOCK_VIOLATION:
            case ERROR_USER_MAPPED_FILE:
                return failAbout (f, "est utilisé par un autre logiciel. Ferme ce logiciel ou choisis un autre nom, puis réessaie.");

            case ERROR_INVALID_NAME:
            case ERROR_FILENAME_EXCED_RANGE:
            case ERROR_BUFFER_OVERFLOW:
                return juce::Result::fail (U ("Windows n'accepte pas ce nom de fichier. Choisis-en un plus court, sans signes spéciaux."));

            case ERROR_NOT_READY:
            case ERROR_DEV_NOT_EXIST:
            case ERROR_DEVICE_NOT_CONNECTED:
            case ERROR_NO_SUCH_DEVICE:
            case ERROR_BAD_NETPATH:
            case ERROR_NETNAME_DELETED:
                return juce::Result::fail (U ("Ce disque n'est plus accessible. Rebranche-le ou choisis un autre dossier, puis réessaie."));

            default:
                return juce::Result::fail (U ("L'écriture du fichier a échoué. Vérifie ce disque ou choisis un autre dossier, puis réessaie. (erreur ")
                                             + juce::String ((int) error) + ")");
        }
    }

    //==============================================================================
    /** Le chemin sous une forme que Windows accepte quelle que soit sa longueur. */
    juce::String getLongPath (const juce::File& f)
    {
        const auto path = f.getFullPathName();

        if (path.startsWith ("\\\\?\\"))
            return path;

        return path.startsWith ("\\\\") ? "\\\\?\\UNC" + path.substring (1) : "\\\\?\\" + path;
    }

    /** Le fichier en cours d'écriture, à côté du vrai. Il ne prend sa place qu'une fois complet ; sinon il disparaît. */
    class NewFile
    {
    public:
        explicit NewFile (const juce::File& f)
            : target (f),
              path (getLongPath (f.getSiblingFile ("~posavoix-" + juce::Uuid().toString() + ".tmp")))
        {
            handle = CreateFileW (path.toWideCharPointer(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);

            opened = handle != INVALID_HANDLE_VALUE;

            if (! opened)
                error = GetLastError();
        }

        ~NewFile()
        {
            if (handle != INVALID_HANDLE_VALUE)
                CloseHandle (handle);

            if (opened && ! finished)
                retry ([this] { return DeleteFileW (path.toWideCharPointer()); });
        }

        bool write (const void* data, size_t numBytes)
        {
            DWORD written = 0;

            if (error == 0 && ! WriteFile (handle, data, (DWORD) numBytes, &written, nullptr))
                error = GetLastError();

            if (error == 0 && written != numBytes)
                error = ERROR_DISK_FULL;

            size += written;
            return error == 0;
        }

        bool seek (juce::int64 position)
        {
            LARGE_INTEGER p;
            p.QuadPart = position;

            if (error == 0 && ! SetFilePointerEx (handle, p, nullptr, FILE_BEGIN))
                error = GetLastError();

            return error == 0;
        }

        /** Attend que tout soit vraiment sur le disque, puis donne au fichier sa place et son nom. */
        juce::Result finish()
        {
            if (error == 0 && ! FlushFileBuffers (handle))
                error = GetLastError();

            if (error != 0)
                return getResult();

            const auto closed = CloseHandle (std::exchange (handle, INVALID_HANDLE_VALUE));
            finished = closed && retry ([this] { return MoveFileExW (path.toWideCharPointer(), getLongPath (target).toWideCharPointer(), MOVEFILE_REPLACE_EXISTING); });

            if (finished)
                return juce::Result::ok();

            // Le fichier provisoire s'est bien écrit ici : si l'ancien ne se laisse pas remplacer, c'est qu'il est occupé.
            error = GetLastError();
            return writeError (error == ERROR_ACCESS_DENIED ? ERROR_SHARING_VIOLATION : error, target);
        }

        bool isOk() const               { return error == 0; }
        /** Le nombre d'octets écrits en tout. */
        juce::int64 getSize() const     { return size; }
        juce::Result getResult() const  { return error == 0 ? juce::Result::ok() : writeError (error, target); }

    private:
        /** Un antivirus garde parfois un fichier tout neuf pendant un instant. */
        template <typename Action>
        static bool retry (Action&& action)
        {
            for (int i = 0; i < 6; ++i)
            {
                if (action())
                    return true;

                const auto e = GetLastError();

                if (i < 5)
                    Sleep (60);

                SetLastError (e);
            }

            return false;
        }

        const juce::File target;
        const juce::String path;
        HANDLE handle = INVALID_HANDLE_VALUE;
        DWORD error = 0;
        juce::int64 size = 0;
        bool opened = false, finished = false;

        JUCE_DECLARE_NON_COPYABLE (NewFile)
    };

    /** Le même fichier, sous la forme que JUCE attend. La position est suivie ici : le writer la demande sans cesse. */
    class NewFileStream final : public juce::OutputStream
    {
    public:
        explicit NewFileStream (NewFile& f) : file (f) {}

        void flush() override                               {}
        juce::int64 getPosition() override                  { return position; }
        bool setPosition (juce::int64 p) override           { position = p; return file.seek (p); }

        bool write (const void* data, size_t size) override
        {
            position += (juce::int64) size;
            return file.write (data, size);
        }

    private:
        NewFile& file;
        juce::int64 position = 0;
    };

    //==============================================================================
    /** Le WAV où va le son décodé. Sa fréquence et son nombre de voies sont ceux du premier bloc. */
    class WavOutput
    {
    public:
        explicit WavOutput (const juce::File& target) : file (target) {}

        /** Ajoute un bloc de 1 ou 2 voies. Si le son change de format en cours de route, il est ramené à celui du début. */
        juce::Result write (const juce::AudioBuffer<float>& block, int start, int num, double rate)
        {
            if (writer == nullptr && file.isOk())
            {
                auto stream = std::make_unique<NewFileStream> (file);
                writer.reset (juce::WavAudioFormat().createWriterFor (stream.get(), rate, (unsigned int) block.getNumChannels(), 24, {}, 0));

                if (writer == nullptr)
                    return juce::Result::fail (U ("Ce son a une fréquence que le studio ne sait pas utiliser. Convertis-le en WAV 44,1 kHz, puis réessaie."));

                stream.release();   // le writer en est maintenant propriétaire
            }

            if (! file.isOk() || num <= 0)
                return file.getResult();

            const auto channels = (int) writer->getNumChannels();
            juce::AudioBuffer<float> sound (channels, num);

            for (int c = 0; c < channels; ++c)
                sound.copyFrom (c, 0, block, juce::jmin (c, block.getNumChannels() - 1), start, num);

            if (channels < block.getNumChannels())
            {
                sound.applyGain (0.5f);
                sound.addFrom (0, 0, block, 1, start, num, 0.5f);
            }

            if (! juce::approximatelyEqual (rate, writer->getSampleRate()))
                sound = changeRate (sound, rate / writer->getSampleRate());

            // Le résultat compte moins que l'état du fichier, qui connaît la vraie cause d'un échec.
            if (sound.getNumSamples() > 0 && ! writer->writeFromAudioSampleBuffer (sound, 0, sound.getNumSamples()) && file.isOk())
                return writeError (ERROR_WRITE_FAULT, {});

            written += sound.getNumSamples();
            return file.getResult();
        }

        juce::int64 getNumWritten() const   { return written; }

        /** Termine l'en-tête, puis met le fichier à sa place. */
        juce::Result finish()
        {
            writer.reset();
            return file.finish();
        }

    private:
        juce::AudioBuffer<float> changeRate (const juce::AudioBuffer<float>& in, double ratio)
        {
            juce::AudioBuffer<float> all (in.getNumChannels(), waiting.getNumSamples() + in.getNumSamples());

            for (int c = 0; c < in.getNumChannels(); ++c)
            {
                if (waiting.getNumSamples() > 0)
                    all.copyFrom (c, 0, waiting, c, 0, waiting.getNumSamples());

                all.copyFrom (c, waiting.getNumSamples(), in, c, 0, in.getNumSamples());
            }

            const auto num = juce::jmax (0, (int) ((all.getNumSamples() - 2) / ratio));
            juce::AudioBuffer<float> out (in.getNumChannels(), num);
            int used = 0;

            for (int c = 0; c < in.getNumChannels() && num > 0; ++c)
                used = resamplers[c].process (ratio, all.getReadPointer (c), out.getWritePointer (c), num);

            waiting.setSize (in.getNumChannels(), all.getNumSamples() - used);

            for (int c = 0; c < in.getNumChannels(); ++c)
                waiting.copyFrom (c, 0, all, c, used, waiting.getNumSamples());

            return out;
        }

        NewFile file;
        std::unique_ptr<juce::AudioFormatWriter> writer;    // après le fichier : il y écrit encore en disparaissant
        juce::WindowedSincInterpolator resamplers[2];
        juce::AudioBuffer<float> waiting;
        juce::int64 written = 0;
    };

    /** Range le son décodé en 1 ou 2 voies. mask dit où se place chaque voie, dans l'ordre de Windows. */
    void toStereo (const float* in, int numChannels, juce::uint32 mask, int numFrames, juce::AudioBuffer<float>& out)
    {
        out.setSize (juce::jmin (numChannels, 2), numFrames, false, false, true);

        if (numChannels <= 2)
        {
            for (int c = 0; c < numChannels; ++c)
                for (int i = 0; i < numFrames; ++i)
                    out.getWritePointer (c)[i] = in[i * numChannels + c];

            return;
        }

        if (juce::countNumberOfBits (mask) != numChannels)
            mask = numChannels == 3 ? 0x7u : numChannels == 4 ? 0x33u : numChannels == 5 ? 0x37u : numChannels == 6 ? 0x3fu : numChannels == 8 ? 0x63fu : 0u;

        constexpr juce::uint32 leftSide = 0x9251, rightSide = 0x244a2, bass = 0x8, front = 0x3;
        std::vector<float> left ((size_t) numChannels), right ((size_t) numChannels);
        float sumLeft = 0.0f, sumRight = 0.0f;

        for (int c = 0; c < numChannels; ++c)
        {
            const auto place = mask & (~mask + 1);      // le haut-parleur de cette voie, puis on passe au suivant
            mask &= ~place;

            const auto level = (place & front) != 0 ? 1.0f : (place & bass) != 0 ? 0.0f : 0.7071f;
            left[(size_t) c] = (place & rightSide) != 0 ? 0.0f : level;
            right[(size_t) c] = (place & leftSide) != 0 ? 0.0f : level;
            sumLeft += left[(size_t) c];
            sumRight += right[(size_t) c];
        }

        // Toutes les voies à fond ensemble ne doivent pas saturer.
        const auto scale = 1.0f / juce::jmax (1.0f, sumLeft, sumRight);

        for (int i = 0; i < numFrames; ++i, in += numChannels)
        {
            float l = 0.0f, r = 0.0f;

            for (size_t c = 0; c < left.size(); ++c)
            {
                l += in[c] * left[c];
                r += in[c] * right[c];
            }

            out.getWritePointer (0)[i] = l * scale;
            out.getWritePointer (1)[i] = r * scale;
        }
    }

    //==============================================================================
    using Bytes = std::span<const juce::uint8>;

    /** Un nombre écrit gros bout en tête. Zéro si on déborde du fichier. */
    juce::uint64 readNumber (Bytes data, size_t position, int numBytes)
    {
        juce::uint64 n = 0;

        for (int i = 0; i < numBytes; ++i)
            n = (n << 8) | (position + (size_t) i < data.size() ? data[position + (size_t) i] : 0u);

        return n;
    }

    juce::String readName (Bytes data, size_t position)
    {
        juce::String name;

        for (size_t i = 0; i < 4 && position + i < data.size(); ++i)
            name << juce::String::charToString ((juce::juce_wchar) data[position + i]);

        return name;
    }

    /** L'index d'un fichier M4A, MP4, MOV ou 3GP : ses pistes, et où se trouve chaque paquet de son.

        On le lit nous-mêmes plutôt que de laisser faire Windows : son lecteur de MP4 fait planter ou bloque tout le studio sur
        certains fichiers abîmés. Il oublie aussi de retirer le silence que tout encodeur AAC met au début (20 à 50 ms) :
        une voix importée arriverait en retard sur le beat. Le fichier dit d'habitude où commence et où finit le vrai son.
    */
    struct Mp4Info
    {
        struct Packet
        {
            juce::int64 position = 0;
            juce::uint32 size = 0;
        };

        struct Track
        {
            bool isSound = false, isProtected = false;
            bool isSane = false;                    // tout ce que la piste annonce se trouve bien dans le fichier
            bool isForWindows = false;              // un vieux codec, que Windows doit lire lui-même
            juce::String codec;                     // « mp4a », « alac »…
            std::vector<juce::uint8> setup;         // ce que le codec doit savoir avant le premier paquet ; vide : pas pour nous
            std::vector<Packet> packets;
            juce::uint64 id = 0, usualSize = 0;     // pour les fichiers en morceaux
            double units = 0.0;                     // l'horloge de la piste : tant d'unités par seconde
            double start = 0.0, length = 0.0;       // la partie à garder, en secondes ; longueur 0 : jusqu'au bout
        };

        static constexpr juce::uint64 biggestPacket = 10000000;     // en octets : bien plus qu'un vrai paquet de son

        std::vector<Track> tracks;
        bool isMp4 = false;
        bool isCutShort = false;        // le fichier s'arrête avant ce qu'il annonce

        explicit Mp4Info (const juce::File& file)
        {
            juce::FileInputStream in (juce::File (getLongPath (file)));
            total = in.openedOk() ? in.getTotalLength() : 0;
            juce::int64 at = 0;
            bool hasIndex = false;

            for (int i = 0; i < 100000 && at + 8 <= total; ++i)
            {
                juce::uint8 start[16] {};
                in.setPosition (at);

                if (in.read (start, 16) < 8)
                    break;

                const auto name = readName (start, 4);
                auto size = (juce::int64) readNumber (start, 0, 4);
                const auto header = size == 1 ? 16 : 8;

                if (at == 0)
                    isMp4 = juce::StringArray ("ftyp", "moov", "mdat", "wide", "free", "skip").contains (name);

                if (size == 1)
                    size = (juce::int64) readNumber (start, 8, 8);
                else if (size == 0)
                    size = total - at;      // jusqu'à la fin du fichier

                const auto matters = name == "mdat" || name == "moov" || name == "moof";

                if (size < header || size > total - at)
                {
                    isCutShort = isMp4 && matters;
                    return;
                }

                if ((name == "moov" || name == "moof") && size < 100000000)
                {
                    std::vector<juce::uint8> index ((size_t) (size - header));
                    in.setPosition (at + header);

                    if (in.read (index.data(), (int) index.size()) != (int) index.size())
                        break;

                    if (name == "moov")
                        readIndex (index);
                    else
                        readFragment (index, (juce::uint64) at);
                }

                hasIndex = hasIndex || name == "moov";
                at += size;
            }

            isMp4 = isMp4 || hasIndex;
            // Le téléphone écrit l'index en dernier : sans lui, il manque la fin du fichier.
            isCutShort = isMp4 && ! hasIndex;
        }

    private:
        /** Les boîtes récentes notent les durées sur 8 octets. */
        static bool isLong (Bytes box)      { return readNumber (box, 0, 1) == 1; }

        template <typename Visitor>
        static void forEachBox (Bytes data, Visitor&& visit)
        {
            while (data.size() >= 8)
            {
                auto size = readNumber (data, 0, 4);
                const auto header = size == 1 ? 16u : 8u;

                if (size == 1)
                    size = readNumber (data, 8, 8);
                else if (size == 0)
                    size = data.size();

                if (size < header || size > data.size())
                    return;

                visit (readName (data, 4), data.subspan (header, (size_t) size - header));
                data = data.subspan ((size_t) size);
            }
        }

        /** Ce qui suit ce mot dans les données. Vide s'il n'y est pas. */
        static Bytes findAfter (Bytes data, const char* word)
        {
            const auto length = strlen (word);
            const auto found = std::search (data.begin(), data.end(), word, word + length);
            return found == data.end() ? Bytes() : data.subspan ((size_t) (found - data.begin()) + length);
        }

        void readIndex (Bytes index)
        {
            double fileUnits = 0.0;

            forEachBox (index, [&] (const juce::String& name, Bytes box)
            {
                if (name == "mvhd")
                    fileUnits = (double) readNumber (box, isLong (box) ? 20 : 12, 4);
            });

            forEachBox (index, [&] (const juce::String& name, Bytes box)
            {
                if (name == "trak")
                    readTrack (box, fileUnits);
            });

            forEachBox (index, [&] (const juce::String& name, Bytes box)
            {
                if (name == "mvex")
                    forEachBox (box, [&] (const juce::String& n, Bytes b)
                    {
                        if (auto* track = n == "trex" ? findTrack (readNumber (b, 4, 4)) : nullptr)
                            track->usualSize = readNumber (b, 16, 4);
                    });
            });

            Track* sound = nullptr;
            int numSounds = 0;

            for (auto& t : tracks)
            {
                if (t.isSound)
                {
                    sound = &t;
                    ++numSounds;
                }
            }

            if (numSounds == 1 && sound->start <= 0.0)
                readItunesInfo (index, *sound);
        }

        Track* findTrack (juce::uint64 id)
        {
            const auto found = std::find_if (tracks.begin(), tracks.end(), [id] (auto& t) { return t.id == id; });
            return found == tracks.end() ? nullptr : &*found;
        }

        /** Un enregistreur prudent écrit le son par petits morceaux, chacun avec son propre index. at : la place de cet index. */
        void readFragment (Bytes fragment, juce::uint64 at)
        {
            auto position = at;

            forEachBox (fragment, [&] (const juce::String& name, Bytes trackBox)
            {
                if (name != "traf")
                    return;

                Track* track = nullptr;
                juce::uint64 base = position, usualSize = 0;

                forEachBox (trackBox, [&] (const juce::String& n, Bytes box)
                {
                    const auto flags = readNumber (box, 1, 3);

                    if (n == "tfhd")
                    {
                        track = findTrack (readNumber (box, 4, 4));
                        size_t next = 8;

                        if ((flags & 0x1) != 0)
                        {
                            base = readNumber (box, next, 8);
                            next += 8;
                        }
                        else if ((flags & 0x20000) != 0)
                            base = at;

                        position = base;
                        next += ((flags & 0x2) != 0 ? 4u : 0u) + ((flags & 0x8) != 0 ? 4u : 0u);
                        usualSize = (flags & 0x10) != 0 ? readNumber (box, next, 4) : track != nullptr ? track->usualSize : 0;
                    }
                    else if (n == "trun" && track != nullptr)
                    {
                        const auto num = readNumber (box, 4, 4);
                        size_t next = 8;

                        if ((flags & 0x1) != 0)
                        {
                            position = base + (juce::uint64) (juce::int64) (juce::int32) readNumber (box, next, 4);
                            next += 4;
                        }

                        next += (flags & 0x4) != 0 ? 4u : 0u;

                        // Pour chaque paquet, selon les cas : sa durée, sa taille, ses options, son décalage.
                        const auto sizeAt = (flags & 0x100) != 0 ? 4u : 0u;
                        const auto width = sizeAt + ((flags & 0x200) != 0 ? 4u : 0u) + ((flags & 0x400) != 0 ? 4u : 0u) + ((flags & 0x800) != 0 ? 4u : 0u);

                        if (num > 1000000 || (width > 0 && (next > box.size() || num > (box.size() - next) / width)))
                        {
                            track->isSane = false;
                            return;
                        }

                        for (juce::uint64 i = 0; i < num; ++i, next += width)
                        {
                            const auto size = (flags & 0x200) != 0 ? readNumber (box, next + sizeAt, 4) : usualSize;

                            if (position > (juce::uint64) total || size > (juce::uint64) total - position
                                 || (! track->setup.empty() && size > biggestPacket) || track->packets.size() > 20000000)
                            {
                                track->isSane = false;
                                return;
                            }

                            if (! track->setup.empty())
                                track->packets.push_back ({ (juce::int64) position, (juce::uint32) size });

                            position += size;
                        }
                    }
                });
            });
        }

        void readTrack (Bytes trackBox, double fileUnits)
        {
            Track track;
            Bytes sizes, runs, chunks;
            int chunkWidth = 4, numEdits = 0;
            juce::uint64 editStart = 0, editLength = 0;
            juce::StringArray levels;

            const auto visit = [&] (auto&& self, const juce::String& name, Bytes box) -> void
            {
                if (name == "mdia" || name == "minf" || name == "stbl" || name == "edts")
                {
                    levels.add (name);
                    forEachBox (box, [&] (const juce::String& n, Bytes b) { self (self, n, b); });
                }
                else if (name == "tkhd")
                    track.id = readNumber (box, isLong (box) ? 20 : 12, 4);
                else if (name == "mdhd")
                    track.units = (double) readNumber (box, isLong (box) ? 20 : 12, 4);
                else if (name == "hdlr")
                    track.isSound = track.isSound || readName (box, 8) == "soun";
                else if (name == "stsd")
                    readFormat (box, track);
                else if (name == "stsz")
                    sizes = box;
                else if (name == "stsc")
                    runs = box;
                else if (name == "stco" || name == "co64")
                {
                    chunks = box;
                    chunkWidth = name == "co64" ? 8 : 4;
                }
                else if (name == "elst")
                {
                    const auto width = isLong (box) ? 8 : 4;
                    const auto num = juce::jmin ((size_t) readNumber (box, 4, 4), box.size() / (size_t) (2 * width + 4));

                    for (size_t i = 0; i < num; ++i)
                    {
                        const auto at = 8 + i * (size_t) (2 * width + 4);
                        const auto start = readNumber (box, at + (size_t) width, width);

                        if (start == (width == 8 ? ~juce::uint64() : 0xffffffffu))
                            continue;       // une attente avant l'image ou le son : sans intérêt ici

                        ++numEdits;
                        editStart = start;
                        editLength = readNumber (box, at, width);
                    }
                }
            };

            forEachBox (trackBox, [&] (const juce::String& n, Bytes b) { visit (visit, n, b); });

            track.isSane = levels.contains ("mdia") && levels.contains ("minf") && levels.contains ("stbl")
                             && findPackets (track, sizes, runs, chunks, chunkWidth);

            // Plusieurs morceaux mis bout à bout : trop rare pour risquer d'en perdre un, tout est gardé.
            if (numEdits == 1 && track.units > 0.0)
            {
                track.start = (double) editStart / track.units;
                track.length = fileUnits > 0.0 ? (double) editLength / fileUnits : 0.0;
            }

            tracks.push_back (std::move (track));
        }

        /** Le codec de la piste, et ses réglages. */
        static void readFormat (Bytes box, Track& track)
        {
            track.codec = readName (box, 12);
            track.isProtected = juce::StringArray ("drms", "enca", "encv", "aavd").contains (track.codec);
            track.isForWindows = juce::StringArray ("samr", "sawb", "ac-3", "ec-3", ".mp3", "lpcm", "sowt", "twos", "in24", "in32", "fl32", "fl64", "raw ", "ulaw", "alaw").contains (track.codec);

            if (box.size() < 44)
                return;

            const auto details = box.subspan (44);

            if (track.codec == "alac")
            {
                if (const auto cookie = findAfter (details, "alac"); cookie.size() >= 28)
                    track.setup.assign (cookie.begin() + 4, cookie.begin() + 28);
            }
            else if (track.codec == "mp4a")
            {
                // Des descriptions emboîtées : 3 (la piste), 4 (le codec), 5 (ses réglages). Leur taille prend de 1 à 4 octets.
                const auto description = findAfter (details, "esds");
                size_t at = 4;
                size_t size = 0;

                const auto enter = [&] (juce::uint64 kind)
                {
                    if (readNumber (description, at++, 1) != kind)
                        return false;

                    size = 0;

                    for (int i = 0; i < 4; ++i)
                    {
                        const auto part = (size_t) readNumber (description, at++, 1);
                        size = (size << 7) | (part & 0x7f);

                        if ((part & 0x80) == 0)
                            break;
                    }

                    return at + size <= description.size();
                };

                if (! enter (3))
                    return;

                const auto flags = readNumber (description, at + 2, 1);
                at += 3 + ((flags & 0x80) != 0 ? 2u : 0u) + ((flags & 0x40) != 0 ? 1u + (size_t) readNumber (description, at + 3, 1) : 0u) + ((flags & 0x20) != 0 ? 2u : 0u);

                if (! enter (4))
                    return;

                // « mp4a » peut aussi contenir du MP3, par exemple : seul l'AAC est pour nous.
                const auto kind = readNumber (description, at, 1);
                at += 13;
                track.isForWindows = kind == 0x69 || kind == 0x6b;

                if ((kind == 0x40 || (kind >= 0x66 && kind <= 0x68)) && enter (5) && size >= 2 && size < 1000)
                    track.setup.assign (description.begin() + (std::ptrdiff_t) at, description.begin() + (std::ptrdiff_t) (at + size));
            }
        }

        /** Trouve la place de chaque paquet. Faux si l'un d'eux n'est pas dans le fichier. */
        bool findPackets (Track& track, Bytes sizes, Bytes runs, Bytes chunks, int chunkWidth) const
        {
            // sizes : taille commune, nombre, puis une taille par paquet. runs : à partir de quel bloc, combien de paquets par bloc.
            const auto commonSize = readNumber (sizes, 4, 4), numPackets = readNumber (sizes, 8, 4);
            const auto numRuns = (size_t) readNumber (runs, 4, 4), numChunks = (size_t) readNumber (chunks, 4, 4);
            const auto end = (juce::uint64) total;

            if (sizes.size() < 12 || runs.size() < 8 || chunks.size() < 8
                 || (commonSize == 0 && numPackets > (sizes.size() - 12) / 4)
                 || numRuns > (runs.size() - 8) / 12 || numChunks > (chunks.size() - 8) / (size_t) chunkWidth)
                return false;

            const auto isForUs = ! track.setup.empty() && numPackets < 20000000;
            juce::uint64 packet = 0;

            for (size_t run = 0; run < numRuns; ++run)
            {
                const auto first = readNumber (runs, 8 + run * 12, 4), perChunk = readNumber (runs, 12 + run * 12, 4);
                const auto next = run + 1 < numRuns ? readNumber (runs, 20 + run * 12, 4) : (juce::uint64) numChunks + 1;

                if ((run == 0 && first != 1) || next <= first || next > numChunks + 1 || perChunk < 1)
                    return false;

                for (auto chunk = first; chunk < next; ++chunk)
                {
                    auto position = readNumber (chunks, 8 + (size_t) (chunk - 1) * (size_t) chunkWidth, chunkWidth);

                    if (perChunk > numPackets - packet || position > end || commonSize * perChunk > end - position)
                        return false;

                    for (juce::uint64 i = 0; i < perChunk && (isForUs || commonSize == 0); ++i)
                    {
                        const auto size = commonSize > 0 ? commonSize : readNumber (sizes, (size_t) (12 + (packet + i) * 4), 4);

                        if (size > end - position || (isForUs && size > biggestPacket))
                            return false;

                        if (isForUs)
                            track.packets.push_back ({ (juce::int64) position, (juce::uint32) size });

                        position += size;
                    }

                    packet += perChunk;
                }
            }

            return packet == numPackets;
        }

        /** La même information, à la façon des vieux fichiers iTunes : un texte « 00000000 00000840 000001CA 00000000003F31F6 … ». */
        static void readItunesInfo (Bytes index, Track& track)
        {
            bool done = track.units <= 0.0;

            forEachBox (findAfter (index, "iTunSMPB"), [&] (const juce::String& name, Bytes box)
            {
                if (name != "data" || box.size() < 8 || std::exchange (done, true))
                    return;

                const auto text = box.subspan (8);
                const auto words = juce::StringArray::fromTokens (juce::String::fromUTF8 ((const char*) text.data(), (int) text.size()).trim(), false);

                if (words.size() >= 4)
                {
                    track.start = (double) words[1].getHexValue64() / track.units;
                    track.length = (double) words[3].getHexValue64() / track.units;
                }
            });
        }

        juce::int64 total = 0;      // la taille du fichier
    };

    //==============================================================================
    /** Media Foundation, prêt à servir sur ce thread. Ses DLL sont cherchées au premier usage : elles manquent sur les Windows « N »,
        où le studio doit démarrer quand même. */
    class WindowsMedia
    {
    public:
        struct Functions
        {
            decltype (&MFStartup) startup = nullptr;
            decltype (&MFCreateFile) createFile = nullptr;
            decltype (&MFCreateAttributes) createAttributes = nullptr;
            decltype (&MFCreateMediaType) createMediaType = nullptr;
            decltype (&MFCreateSample) createSample = nullptr;
            decltype (&MFCreateMemoryBuffer) createMemoryBuffer = nullptr;
            decltype (&MFTEnumEx) enumerateCodecs = nullptr;
            decltype (&MFCreateSourceReaderFromByteStream) createSourceReader = nullptr;
            bool found = false;

            Functions()
            {
                const auto platform = LoadLibraryExW (L"mfplat.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
                const auto readWrite = LoadLibraryExW (L"mfreadwrite.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);

                found = platform != nullptr && readWrite != nullptr
                         && get (platform, "MFStartup", startup)
                         && get (platform, "MFCreateFile", createFile)
                         && get (platform, "MFCreateAttributes", createAttributes)
                         && get (platform, "MFCreateMediaType", createMediaType)
                         && get (platform, "MFCreateSample", createSample)
                         && get (platform, "MFCreateMemoryBuffer", createMemoryBuffer)
                         && get (platform, "MFTEnumEx", enumerateCodecs)
                         && get (readWrite, "MFCreateSourceReaderFromByteStream", createSourceReader);
            }

        private:
            template <typename Function>
            static bool get (HMODULE library, const char* name, Function& function)
            {
                function = reinterpret_cast<Function> (reinterpret_cast<void*> (GetProcAddress (library, name)));
                return function != nullptr;
            }
        };

        static const Functions& functions()
        {
            static const Functions f;
            return f;
        }

        // Si ce thread utilise déjà COM d'une autre façon, l'appel échoue sans gêner la suite : il ne faut alors rien refermer.
        WindowsMedia() : comStarted (SUCCEEDED (CoInitializeEx (nullptr, COINIT_MULTITHREADED))) {}

        ~WindowsMedia()
        {
            if (comStarted)
                CoUninitialize();
        }

        /** Démarre Media Foundation au premier appel, pour toute la vie du programme : à chaque arrêt suivi d'un redémarrage,
            Windows perdrait une quinzaine de ressources. */
        bool isReady() const
        {
            static const bool started = []
            {
                // Garde aussi ouvert l'espace commun des threads COM : ce que l'un d'eux y crée doit survivre à sa fin.
                CO_MTA_USAGE_COOKIE cookie {};
                return functions().found && SUCCEEDED (CoIncrementMTAUsage (&cookie)) && SUCCEEDED (functions().startup (MF_VERSION, MFSTARTUP_LITE));
            }();

            return started;
        }

    private:
        const bool comStarted;

        JUCE_DECLARE_NON_COPYABLE (WindowsMedia)
    };

    ComPtr<IMFMediaType> makeSoundType (const GUID& format)
    {
        ComPtr<IMFMediaType> type;

        if (SUCCEEDED (WindowsMedia::functions().createMediaType (&type)))
        {
            type->SetGUID (MF_MT_MAJOR_TYPE, MFMediaType_Audio);
            type->SetGUID (MF_MT_SUBTYPE, format);
        }

        return type;
    }

    juce::uint32 getNumber (IMFMediaType* type, const GUID& key)
    {
        UINT32 n = 0;
        return type != nullptr && SUCCEEDED (type->GetUINT32 (key, &n)) ? n : 0;
    }

    /** Donne le contenu d'un échantillon Windows à use (données, taille en octets). */
    template <typename Use>
    HRESULT withData (IMFSample* sample, Use&& use)
    {
        ComPtr<IMFMediaBuffer> buffer;
        BYTE* data = nullptr;
        DWORD size = 0;

        if (const auto hr = sample->ConvertToContiguousBuffer (&buffer); FAILED (hr))
            return hr;

        if (const auto hr = buffer->Lock (&data, nullptr, &size); FAILED (hr))
            return hr;

        const juce::ScopeGuard unlock { [&] { buffer->Unlock(); } };
        use (data, (size_t) size);
        return S_OK;
    }

    //==============================================================================
    /** Transforme en résultat tout ce qui pourrait mal tourner sans prévenir, comme un manque de mémoire. */
    template <typename Work>
    juce::Result guarded (Work&& work)
    {
        try
        {
            return work();
        }
        catch (...)
        {
            return readError (E_OUTOFMEMORY, {});
        }
    }

    //==============================================================================
    /** Un son à décoder, bloc par bloc. */
    class SoundSource
    {
    public:
        virtual ~SoundSource() = default;

        /** Le bloc suivant, en 1 ou 2 voies, et sa fréquence. À la fin du son, le bloc est vide. */
        virtual juce::Result read (juce::AudioBuffer<float>& block, double& rate, const std::function<bool()>& keepGoing) = 0;
        /** Où on en est, de 0 à 1. */
        virtual float getProgress() = 0;

        double start = 0.0, length = 0.0;       // la partie à garder, en secondes ; longueur 0 : jusqu'au bout
    };

    //==============================================================================
    /** Reçoit chaque bloc décodé par Windows, sur un de ses threads à lui. */
    class BlockReceiver final : public Microsoft::WRL::RuntimeClass<Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>, IMFSourceReaderCallback>
    {
    public:
        STDMETHODIMP OnReadSample (HRESULT hr, DWORD, DWORD newFlags, LONGLONG, IMFSample* newSample) override
        {
            result = hr;
            flags = newFlags;
            sample = newSample;
            arrived.signal();
            return S_OK;
        }

        STDMETHODIMP OnFlush (DWORD) override                       { return S_OK; }
        STDMETHODIMP OnEvent (DWORD, IMFMediaEvent*) override       { return S_OK; }

        juce::WaitableEvent arrived;
        HRESULT result = S_OK;
        DWORD flags = 0;
        ComPtr<IMFSample> sample;
    };

    /** Un fichier que Windows ouvre et décode lui-même. */
    class WindowsSource final : public SoundSource
    {
    public:
        explicit WindowsSource (const juce::File& f) : file (f) {}

        juce::Result open (const std::function<bool()>& keepGoing)
        {
            // Windows peut se bloquer dès l'ouverture d'un fichier abîmé : elle se fait donc sur un thread à part, que l'on abandonne s'il le faut.
            const auto opened = std::make_shared<Opened> (file);

            std::thread ([opened]
            {
                const WindowsMedia media;
                opened->result = guarded ([&] { return opened->open(); });
                opened->done.signal();
            }).detach();

            const auto asked = juce::Time::getMillisecondCounter();

            while (! opened->done.wait (50))
            {
                if (! keepGoing())
                    return stopped();

                if (juce::Time::getMillisecondCounter() - asked > patience)
                    return readError (HRESULT_FROM_WIN32 (ERROR_TIMEOUT), file);
            }

            bytes = std::move (opened->bytes);
            receiver = std::move (opened->receiver);
            reader = std::move (opened->reader);
            stream = opened->stream;
            duration = opened->duration;
            return opened->result;
        }

        juce::Result read (juce::AudioBuffer<float>& block, double& rate, const std::function<bool()>& keepGoing) override
        {
            block.setSize (0, 0);

            // Un fichier abîmé peut ne donner que des blocs vides : pas question d'y rester pour toujours.
            for (int empty = 0; empty < 10000 && ! ended; ++empty)
            {
                if (auto r = readNext (keepGoing); r.failed())
                    return r;

                if (receiver->sample == nullptr)
                    continue;

                // Le vrai format n'est parfois connu qu'au premier bloc : la moitié de la fréquence, ou une seule voie.
                if (format == nullptr || formatChanged)
                {
                    formatChanged = false;

                    if (const auto hr = reader->GetCurrentMediaType (stream, &format); FAILED (hr))
                        return readError (hr, file);
                }

                const auto channels = (int) getNumber (format.Get(), MF_MT_AUDIO_NUM_CHANNELS);
                rate = getNumber (format.Get(), MF_MT_AUDIO_SAMPLES_PER_SECOND);

                if (channels < 1 || channels > 32 || rate < 1000.0 || getNumber (format.Get(), MF_MT_AUDIO_BITS_PER_SAMPLE) != 32)
                    return readError (MF_E_INVALIDMEDIATYPE, file);

                const auto hr = withData (receiver->sample.Get(), [&] (const BYTE* data, size_t size)
                {
                    toStereo (reinterpret_cast<const float*> (data), channels, getNumber (format.Get(), MF_MT_AUDIO_CHANNEL_MASK),
                              (int) (size / sizeof (float)) / channels, block);
                });

                receiver->sample.Reset();

                if (FAILED (hr))
                    return readError (hr, file);

                if (block.getNumSamples() > 0)
                {
                    seconds += block.getNumSamples() / rate;
                    return juce::Result::ok();
                }
            }

            return ended ? juce::Result::ok() : readError (MF_E_INVALID_STREAM_DATA, file);
        }

        float getProgress() override
        {
            if (duration > 0.0)
                return (float) juce::jlimit (0.0, 1.0, seconds / duration);

            // Durée inconnue : la position dans le fichier donne une bonne idée.
            QWORD position = 0, size = 0;
            bytes->GetCurrentPosition (&position);
            bytes->GetLength (&size);
            return size > 0 ? juce::jlimit (0.0f, 1.0f, (float) ((double) position / (double) size)) : 0.0f;
        }

    private:
        static constexpr juce::uint32 patience = 30000;     // en millisecondes

        /** Ce que Windows prépare avant le premier bloc. */
        struct Opened
        {
            explicit Opened (const juce::File& f) : file (f) {}

            juce::Result open()
            {
                const auto& mf = WindowsMedia::functions();
                const auto path = getLongPath (file);
                ComPtr<IMFAttributes> options;
                receiver = Microsoft::WRL::Make<BlockReceiver>();

                // MFCreateFile et pas une adresse : les #, % ou emojis d'un nom de fichier ne posent alors aucun problème.
                if (auto hr = mf.createFile (MF_ACCESSMODE_READ, MF_OPENMODE_FAIL_IF_NOT_EXIST, MF_FILEFLAGS_NONE, path.toWideCharPointer(), &bytes); FAILED (hr))
                    return readError (hr, file);

                if (receiver == nullptr || FAILED (mf.createAttributes (&options, 1)))
                    return readError (E_OUTOFMEMORY, file);

                options->SetUnknown (MF_SOURCE_READER_ASYNC_CALLBACK, receiver.Get());

                if (auto hr = mf.createSourceReader (bytes.Get(), options.Get(), &reader); FAILED (hr))
                    return readError (hr, file);

                if (auto r = chooseStream(); r.failed())
                    return r;

                PROPVARIANT v {};

                if (SUCCEEDED (reader->GetPresentationAttribute ((DWORD) MF_SOURCE_READER_MEDIASOURCE, MF_PD_DURATION, &v)) && v.vt == VT_UI8)
                    duration = (double) v.uhVal.QuadPart / 1.0e7;

                return juce::Result::ok();
            }

            /** Prend la première piste de son que Windows sait décoder. */
            juce::Result chooseStream()
            {
                auto problem = noSoundIn (file);
                reader->SetStreamSelection ((DWORD) MF_SOURCE_READER_ALL_STREAMS, FALSE);

                for (stream = 0; stream < 64; ++stream)
                {
                    ComPtr<IMFMediaType> native;
                    GUID kind {};

                    if (const auto hr = reader->GetNativeMediaType (stream, 0, &native); hr == MF_E_INVALIDSTREAMNUMBER)
                        break;
                    else if (FAILED (hr) || FAILED (native->GetGUID (MF_MT_MAJOR_TYPE, &kind)))
                        continue;

                    if (kind == MFMediaType_Protected)
                        problem = readError (MF_E_DRM_UNSUPPORTED, file);

                    if (kind != MFMediaType_Audio)
                        continue;

                    const auto wanted = makeSoundType (MFAudioFormat_Float);

                    if (const auto hr = reader->SetCurrentMediaType (stream, nullptr, wanted.Get()); FAILED (hr))
                        problem = readError (hr, file);
                    else
                        return reader->SetStreamSelection (stream, TRUE) == S_OK ? juce::Result::ok() : readError (MF_E_INVALID_FORMAT, file);
                }

                return problem;
            }

            const juce::File file;
            ComPtr<IMFByteStream> bytes;
            ComPtr<BlockReceiver> receiver;
            ComPtr<IMFSourceReader> reader;
            DWORD stream = 0;
            double duration = 0.0;
            juce::Result result = juce::Result::ok();
            juce::WaitableEvent done;
        };

        juce::Result readNext (const std::function<bool()>& keepGoing)
        {
            if (const auto hr = reader->ReadSample (stream, 0, nullptr, nullptr, nullptr, nullptr); FAILED (hr))
                return readError (hr, file);

            const auto asked = juce::Time::getMillisecondCounter();

            while (! receiver->arrived.wait (100))
            {
                if (! keepGoing())
                    return stopped();

                // Windows ne répond plus : refermer ce fichier attendrait pour toujours, mieux vaut le laisser en plan.
                if (juce::Time::getMillisecondCounter() - asked > patience)
                {
                    reader.Detach();
                    bytes.Detach();
                    receiver.Detach();
                    return readError (HRESULT_FROM_WIN32 (ERROR_TIMEOUT), file);
                }
            }

            if (FAILED (receiver->result))
                return readError (receiver->result, file);

            if ((receiver->flags & MF_SOURCE_READERF_ERROR) != 0)
                return readError (MF_E_INVALID_STREAM_DATA, file);

            formatChanged = formatChanged || (receiver->flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) != 0;
            ended = (receiver->flags & MF_SOURCE_READERF_ENDOFSTREAM) != 0;
            return juce::Result::ok();
        }

        const juce::File file;
        ComPtr<IMFByteStream> bytes;
        ComPtr<BlockReceiver> receiver;
        ComPtr<IMFSourceReader> reader;
        ComPtr<IMFMediaType> format;
        DWORD stream = 0;
        double seconds = 0.0, duration = 0.0;
        bool ended = false, formatChanged = false;
    };

    //==============================================================================
    /** Un codec de Windows que l'on nourrit nous-mêmes, sans passer par un fichier. */
    class Codec
    {
    public:
        /** Appelée pour chaque morceau qui sort du codec. */
        using Output = std::function<void (const juce::uint8*, size_t)>;

        /** Prend le décodeur de Windows qui porte ce numéro. Pas un autre du même genre : des packs de codecs en installent parfois de mauvais. */
        bool create (const GUID& id)
        {
            return SUCCEEDED (CoCreateInstance (id, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS (&transform)));
        }

        bool findEncoder (const GUID& format)
        {
            const MFT_REGISTER_TYPE_INFO wanted { MFMediaType_Audio, format };
            IMFActivate** found = nullptr;
            UINT32 num = 0;

            if (FAILED (WindowsMedia::functions().enumerateCodecs (MFT_CATEGORY_AUDIO_ENCODER, MFT_ENUM_FLAG_SYNCMFT | MFT_ENUM_FLAG_LOCALMFT | MFT_ENUM_FLAG_SORTANDFILTER,
                                                                   nullptr, &wanted, &found, &num)))
                return false;

            for (UINT32 i = 0; i < num; ++i)
            {
                if (transform == nullptr)
                    found[i]->ActivateObject (IID_PPV_ARGS (&transform));

                found[i]->Release();
            }

            CoTaskMemFree (found);
            return transform != nullptr;
        }

        /** Prend le premier format de sortie proposé qui convienne. Le même choix est refait si le codec change d'avis en route. */
        HRESULT chooseOutput (std::function<bool (IMFMediaType*)> isWanted)
        {
            accept = std::move (isWanted);
            return chooseOutput();
        }

        HRESULT push (const void* data, size_t size, const Output& output)
        {
            const auto sample = makeSample (size);
            ComPtr<IMFMediaBuffer> buffer;
            BYTE* memory = nullptr;

            if (sample == nullptr || FAILED (sample->GetBufferByIndex (0, &buffer)) || FAILED (buffer->Lock (&memory, nullptr, nullptr)))
                return E_OUTOFMEMORY;

            memcpy (memory, data, size);
            buffer->Unlock();
            buffer->SetCurrentLength ((DWORD) size);
            sample->SetSampleTime (packetTime);
            sample->SetSampleDuration (packetDuration);
            packetTime += packetDuration;

            auto hr = transform->ProcessInput (0, sample.Get(), 0);

            if (hr == MF_E_NOTACCEPTING && SUCCEEDED (hr = pull (output)))
                hr = transform->ProcessInput (0, sample.Get(), 0);

            return FAILED (hr) ? hr : pull (output);
        }

        /** Fait sortir tout ce qui reste dans le codec. */
        HRESULT finish (const Output& output)
        {
            transform->ProcessMessage (MFT_MESSAGE_NOTIFY_END_OF_STREAM, 0);

            if (const auto hr = transform->ProcessMessage (MFT_MESSAGE_COMMAND_DRAIN, 0); FAILED (hr))
                return hr;

            return pull (output);
        }

        ComPtr<IMFTransform> transform;
        ComPtr<IMFMediaType> outputType;
        LONGLONG packetDuration = 0;        // en dix-millionièmes de seconde

    private:
        HRESULT chooseOutput()
        {
            for (DWORD i = 0; ; ++i)
            {
                ComPtr<IMFMediaType> type;

                if (const auto hr = transform->GetOutputAvailableType (0, i, &type); FAILED (hr))
                    return hr;

                if (accept (type.Get()))
                {
                    outputType = type;
                    return transform->SetOutputType (0, type.Get(), 0);
                }
            }
        }

        static ComPtr<IMFSample> makeSample (size_t size)
        {
            const auto& mf = WindowsMedia::functions();
            ComPtr<IMFSample> sample;
            ComPtr<IMFMediaBuffer> buffer;

            if (FAILED (mf.createSample (&sample)) || FAILED (mf.createMemoryBuffer ((DWORD) juce::jmax ((size_t) 1, size), &buffer)) || FAILED (sample->AddBuffer (buffer.Get())))
                return {};

            return sample;
        }

        HRESULT pull (const Output& output)
        {
            for (int i = 0; i < 100000; ++i)
            {
                MFT_OUTPUT_STREAM_INFO info {};
                MFT_OUTPUT_DATA_BUFFER out {};
                ComPtr<IMFSample> sample;
                DWORD status = 0;

                if (const auto hr = transform->GetOutputStreamInfo (0, &info); FAILED (hr))
                    return hr;

                if ((info.dwFlags & (MFT_OUTPUT_STREAM_PROVIDES_SAMPLES | MFT_OUTPUT_STREAM_CAN_PROVIDE_SAMPLES)) == 0)
                {
                    sample = makeSample (info.cbSize);

                    if (sample == nullptr)
                        return E_OUTOFMEMORY;

                    out.pSample = sample.Get();
                }

                const auto hr = transform->ProcessOutput (0, 1, &out, &status);

                if (sample == nullptr)
                    sample.Attach (out.pSample);

                if (out.pEvents != nullptr)
                    out.pEvents->Release();

                if (hr == MF_E_TRANSFORM_NEED_MORE_INPUT)
                    return S_OK;

                if (hr == MF_E_TRANSFORM_STREAM_CHANGE)
                {
                    if (const auto r = chooseOutput(); FAILED (r))
                        return r;

                    continue;
                }

                if (FAILED (hr))
                    return hr;

                if (sample != nullptr)
                    if (const auto r = withData (sample.Get(), output); FAILED (r))
                        return r;
            }

            return MF_E_INVALID_STREAM_DATA;
        }

        std::function<bool (IMFMediaType*)> accept;
        LONGLONG packetTime = 0;            // le décodeur ALAC refuse les paquets qui ne disent pas leur heure
    };

    //==============================================================================
    /** Un son dont on lit nous-mêmes les paquets dans le fichier : seul le décodeur est celui de Windows. */
    class PacketSource : public SoundSource
    {
    public:
        explicit PacketSource (const juce::File& f) : file (f), in (juce::File (getLongPath (f))) {}

        juce::Result read (juce::AudioBuffer<float>& block, double& rate, const std::function<bool()>&) override
        {
            while (ready.empty() && ! ended)
            {
                const auto more = readPacket();

                if (isCut)
                    return cutShort (file);

                ended = ! more;
                const auto hr = more ? codec.push (packet.data(), packet.size(), [this] (auto* data, auto size) { add (data, size); })
                                     : codec.finish ([this] (auto* data, auto size) { add (data, size); });

                numBad = FAILED (hr) ? numBad + 1 : 0;

                // Un paquet abîmé devient un petit silence, pour que la suite reste calée. Beaucoup à la suite : le fichier est perdu.
                if (hr == E_OUTOFMEMORY || numBad > 20)
                    return readError (hr, file);

                if (FAILED (hr) && more && ready.empty() && usual.first.getNumSamples() > 0)
                    ready.push_back (usual);
            }

            block.setSize (0, 0);

            if (! ready.empty())
            {
                block = std::move (ready.front().first);
                rate = ready.front().second;
                ready.pop_front();
            }

            return juce::Result::ok();
        }

    protected:
        /** Lit le paquet suivant. Faux à la fin du son. */
        virtual bool readPacket() = 0;

        const juce::File file;
        juce::FileInputStream in;
        Codec codec;
        std::vector<juce::uint8> packet;
        bool isCut = false;         // il manque la fin du fichier

    private:
        /** Convertit ce qui sort du décodeur : des nombres à virgule, ou des entiers de 16 à 32 bits. */
        void add (const juce::uint8* data, size_t size)
        {
            GUID format {};
            codec.outputType->GetGUID (MF_MT_SUBTYPE, &format);

            const auto channels = (int) getNumber (codec.outputType.Get(), MF_MT_AUDIO_NUM_CHANNELS);
            const auto bytes = getNumber (codec.outputType.Get(), MF_MT_AUDIO_BITS_PER_SAMPLE) / 8;
            const auto rate = (double) getNumber (codec.outputType.Get(), MF_MT_AUDIO_SAMPLES_PER_SECOND);

            if (channels < 1 || channels > 32 || bytes < 2 || bytes > 4 || rate < 1000.0 || size < bytes * (size_t) channels)
                return;

            samples.resize (size / bytes);

            if (format == MFAudioFormat_Float)
                memcpy (samples.data(), data, samples.size() * sizeof (float));
            else
                for (size_t i = 0; i < samples.size(); ++i, data += bytes)
                    samples[i] = (float) (bytes == 2 ? (juce::int16) juce::ByteOrder::littleEndianShort (data) * 65536.0
                                                     : bytes == 3 ? juce::ByteOrder::littleEndian24Bit (data) * 256.0
                                                                  : (double) (int) juce::ByteOrder::littleEndianInt (data)) / 2147483648.0f;

            juce::AudioBuffer<float> sound;
            toStereo (samples.data(), channels, getNumber (codec.outputType.Get(), MF_MT_AUDIO_CHANNEL_MASK), (int) samples.size() / channels, sound);

            if (sound.getNumSamples() != usual.first.getNumSamples() || sound.getNumChannels() != usual.first.getNumChannels() || ! juce::exactlyEqual (rate, usual.second))
            {
                usual = { sound, rate };
                usual.first.clear();
            }

            ready.emplace_back (std::move (sound), rate);
        }

        using Block = std::pair<juce::AudioBuffer<float>, double>;      // le son et sa fréquence
        std::deque<Block> ready;
        Block usual;                // un silence de la taille d'un paquet ordinaire
        std::vector<float> samples;
        int numBad = 0;
        bool ended = false;
    };

    //==============================================================================
    /** Une piste AAC ou ALAC d'un fichier M4A, MP4, MOV ou 3GP. */
    class Mp4Source final : public PacketSource
    {
    public:
        Mp4Source (const juce::File& f, const Mp4Info::Track& t) : PacketSource (f), track (t)
        {
            start = t.start;
            length = t.length;
        }

        juce::Result open()
        {
            const auto isAac = track.codec == "mp4a";
            const auto input = makeSoundType (isAac ? MFAudioFormat_AAC : MFAudioFormat_ALAC);
            constexpr GUID alacDecoder { 0xc0cd7d12, 0x31fc, 0x4bbc, { 0xb3, 0x63, 0x73, 0x22, 0xee, 0x3e, 0x18, 0x79 } };

            if (! in.openedOk() || input == nullptr || ! codec.create (isAac ? CLSID_MSAACDecMFT : alacDecoder))
                return readError (MF_E_TOPO_CODEC_NOT_FOUND, file);

            auto setup = track.setup;
            int channels = 0, bits = 16;
            juce::uint32 rate = 0;

            if (isAac)
            {
                readAacSetup (rate, channels);
                setup.insert (setup.begin(), 12, 0);        // l'en-tête que Windows attend : des paquets AAC nus, profil inconnu
                input->SetUINT32 (MF_MT_AAC_PAYLOAD_TYPE, 0);
            }
            else
            {
                bits = setup[5];
                channels = setup[9];
                rate = (juce::uint32) readNumber (setup, 20, 4);
                codec.packetDuration = std::llround ((double) readNumber (setup, 0, 4) * 1.0e7 / juce::jmax (1u, rate));
            }

            input->SetUINT32 (MF_MT_AUDIO_SAMPLES_PER_SECOND, rate);
            input->SetUINT32 (MF_MT_AUDIO_NUM_CHANNELS, (UINT32) channels);
            input->SetUINT32 (MF_MT_AUDIO_BITS_PER_SAMPLE, (UINT32) bits);
            input->SetBlob (MF_MT_USER_DATA, setup.data(), (UINT32) setup.size());

            if (auto hr = codec.transform->SetInputType (0, input.Get(), 0); FAILED (hr))
                return readError (hr, file);

            // Le décodeur AAC propose d'abord des nombres à virgule, avec toutes les voies.
            const auto hr = codec.chooseOutput ([] (IMFMediaType*) { return true; });
            return FAILED (hr) ? readError (hr, file) : juce::Result::ok();
        }

        float getProgress() override        { return (float) next / (float) track.packets.size(); }

    private:
        bool readPacket() override
        {
            // Un paquet vide est permis, mais ne veut rien dire pour le décodeur.
            while (next < track.packets.size() && track.packets[next].size == 0)
                ++next;

            if (next >= track.packets.size())
                return false;

            const auto& p = track.packets[next++];
            packet.resize (p.size);
            isCut = ! in.setPosition (p.position) || in.read (packet.data(), (int) p.size) != (int) p.size;
            return ! isCut;
        }

        /** Les premiers bits des réglages AAC : le profil, la fréquence, les voies. */
        void readAacSetup (juce::uint32& rate, int& channels) const
        {
            size_t at = 0;

            const auto readBits = [&] (int num)
            {
                juce::uint32 n = 0;

                for (; --num >= 0; ++at)
                    n = (n << 1) | (at / 8 < track.setup.size() ? (track.setup[at / 8] >> (7 - at % 8)) & 1u : 0u);

                return n;
            };

            if (readBits (5) == 31)
                readBits (6);

            constexpr juce::uint32 rates[] { 96000, 88200, 64000, 48000, 44100, 32000, 24000, 22050, 16000, 12000, 11025, 8000, 7350 };
            const auto index = readBits (4);
            rate = index == 15 ? readBits (24) : index < 13 ? rates[index] : 0;

            const auto layout = (int) readBits (4);
            channels = layout == 7 ? 8 : layout;
        }

        const Mp4Info::Track track;
        size_t next = 0;
    };

    //==============================================================================
    /** Un message vocal WhatsApp ou Telegram : de l'Opus dans un fichier Ogg. Windows a le décodeur, mais n'ouvre pas l'Ogg. */
    class OpusSource final : public PacketSource
    {
    public:
        using PacketSource::PacketSource;

        /** Vrai si le fichier commence comme un Ogg qui contient de l'Opus. */
        static bool canRead (const juce::File& f)
        {
            juce::FileInputStream stream (juce::File (getLongPath (f)));
            char start[36] {};
            return stream.openedOk() && stream.read (start, 36) == 36 && memcmp (start, "OggS", 4) == 0 && memcmp (start + 28, "OpusHead", 8) == 0;
        }

        juce::Result open()
        {
            // Le premier paquet présente le son : le nombre de voies, et le silence du début, que le décodeur retire lui-même.
            if (! readPacket() || packet.size() < 19)
                return cutShort (file);

            const auto channels = (int) packet[9];
            const auto input = makeSoundType (MFAudioFormat_Opus);

            if (channels < 1 || channels > 2 || input == nullptr || ! codec.create (CLSID_MSOpusDecoder))
                return readError (MF_E_TOPO_CODEC_NOT_FOUND, file);

            input->SetUINT32 (MF_MT_AUDIO_SAMPLES_PER_SECOND, 48000);
            input->SetUINT32 (MF_MT_AUDIO_NUM_CHANNELS, (UINT32) channels);
            input->SetBlob (MF_MT_USER_DATA, packet.data(), (UINT32) packet.size());

            if (auto hr = codec.transform->SetInputType (0, input.Get(), 0); FAILED (hr))
                return readError (hr, file);

            const auto hr = codec.chooseOutput ([channels] (IMFMediaType* type)
            {
                return (int) getNumber (type, MF_MT_AUDIO_NUM_CHANNELS) == channels && getNumber (type, MF_MT_AUDIO_SAMPLES_PER_SECOND) == 48000;
            });

            if (FAILED (hr))
                return readError (hr, file);

            return readPacket() ? juce::Result::ok() : cutShort (file);     // le deuxième paquet ne contient que le titre et l'auteur
        }

        float getProgress() override
        {
            return (float) ((double) in.getPosition() / (double) juce::jmax ((juce::int64) 1, in.getTotalLength()));
        }

    private:
        /** Un paquet est découpé en segments de 255 octets, qui peuvent passer d'une page à l'autre. */
        bool readPacket() override
        {
            packet.clear();

            for (;;)
            {
                if (segment >= segments.size() && ! readPage())
                    return false;

                if (segment < segments.size())
                {
                    const auto size = (size_t) segments[segment++];
                    packet.insert (packet.end(), page.begin() + (std::ptrdiff_t) pagePosition, page.begin() + (std::ptrdiff_t) (pagePosition + size));
                    pagePosition += size;

                    if (size < 255)
                        return true;
                }
            }
        }

        /** Lit la page suivante de notre son. */
        bool readPage()
        {
            for (;;)
            {
                juce::uint8 header[27] {};
                const auto got = in.read (header, 27);

                if (got == 0)
                    return false;

                segments.resize (header[26]);
                isCut = got < 27 || memcmp (header, "OggS", 4) != 0 || in.read (segments.data(), (int) segments.size()) != (int) segments.size();

                if (isCut)
                    return false;

                page.resize (std::accumulate (segments.begin(), segments.end(), (size_t) 0));
                isCut = in.read (page.data(), (int) page.size()) != (int) page.size();

                if (isCut)
                    return false;

                segment = pagePosition = 0;
                const auto id = juce::ByteOrder::littleEndianInt (header + 14);

                if (id == stream.value_or (id))
                {
                    stream = id;
                    return true;
                }

                segments.clear();       // une autre piste, rangée entre nos pages
            }
        }

        std::vector<juce::uint8> page, segments;
        size_t segment = 0, pagePosition = 0;
        std::optional<juce::uint32> stream;
    };

    /** Vrai si le contenu commence comme un son que Windows lit sans danger. Sinon il se fie au nom : un « .m4a » abîmé dès le premier
        octet irait tout de même à son lecteur de MP4, qui bloque ou plante. */
    bool isSafeForWindows (const juce::File& file)
    {
        juce::FileInputStream in (juce::File (getLongPath (file)));
        juce::uint8 start[16] {};

        if (! in.openedOk() || in.read (start, 16) < 16)
            return false;

        const auto startsWith = [&] (std::initializer_list<int> wanted)
        {
            return std::equal (wanted.begin(), wanted.end(), start, [] (int a, juce::uint8 b) { return a == b; });
        };

        return (start[0] == 0xff && (start[1] & 0xe0) == 0xe0)      // AAC sans index, MP3
                || startsWith ({ 'I', 'D', '3' })                   // les mêmes, avec un titre devant
                || startsWith ({ 0x1a, 0x45, 0xdf, 0xa3 })          // WebM
                || startsWith ({ 0x30, 0x26, 0xb2, 0x75 })          // WMA
                || startsWith ({ '#', '!', 'A', 'M', 'R' })
                || startsWith ({ 'R', 'I', 'F', 'F' })
                || startsWith ({ 'f', 'L', 'a', 'C' });
    }

    /** Choisit comment lire ce fichier, et l'ouvre. */
    juce::Result openSound (const juce::File& file, std::unique_ptr<SoundSource>& sound, const std::function<bool()>& keepGoing)
    {
        const auto open = [&] (auto source, auto&&... options)
        {
            const auto result = source->open (options...);
            sound = std::move (source);
            return result;
        };

        if (OpusSource::canRead (file))
            return open (std::make_unique<OpusSource> (file));

        const Mp4Info info (file);

        if (info.isCutShort)
            return cutShort (file);

        bool hasSound = false, allProtected = true;

        for (auto& t : info.tracks)
        {
            if (t.isSound && t.isSane && ! t.packets.empty())
                return open (std::make_unique<Mp4Source> (file, t));

            hasSound = hasSound || t.isSound;
            allProtected = allProtected && (t.isProtected || ! t.isSound);
        }

        if (hasSound && allProtected)
            return readError (MF_E_DRM_UNSUPPORTED, file);

        if (info.isMp4)
        {
            // Windows ne doit jamais voir un index abîmé : il planterait, ou ne répondrait plus.
            if (info.tracks.empty() || ! std::all_of (info.tracks.begin(), info.tracks.end(), [] (auto& t) { return t.isSane; }))
                return readError (MF_E_INVALID_STREAM_DATA, file);

            if (! hasSound)
                return noSoundIn (file);

            for (auto& t : info.tracks)
                if (t.isSound && ! t.isForWindows)
                    return readError (t.codec == "mp4a" || t.codec == "alac" ? MF_E_INVALID_STREAM_DATA : MF_E_TOPO_CODEC_NOT_FOUND, file);
        }
        else if (! isSafeForWindows (file))
            return readError (MF_E_UNSUPPORTED_BYTESTREAM_TYPE, file);

        return open (std::make_unique<WindowsSource> (file), keepGoing);
    }

    /** Décode tout vers le WAV, en ne gardant que la partie que le fichier désigne comme le vrai son. */
    juce::Result decode (const juce::File& source, const juce::File& target, const MediaCodec::Progress& progress)
    {
        float reached = 0.0f;
        const std::function<bool()> keepGoing = [&] { return progress == nullptr || progress (reached); };
        std::unique_ptr<SoundSource> sound;

        if (auto r = openSound (source, sound, keepGoing); r.failed())
            return r;

        if (! keepGoing())
            return stopped();

        WavOutput output (target);
        juce::AudioBuffer<float> block;
        juce::int64 toSkip = -1, toKeep = std::numeric_limits<juce::int64>::max();
        double rate = 0.0;

        while (toKeep > 0)
        {
            if (auto r = sound->read (block, rate, keepGoing); r.failed())
                return r;

            if (block.getNumSamples() == 0)
                break;

            if (toSkip < 0)     // au premier bloc seulement : avant lui, la vraie fréquence n'est pas sûre
            {
                toSkip = std::llround (juce::jlimit (0.0, 1.0e6, sound->start) * rate);

                if (sound->length > 0.0)
                    toKeep = std::llround (juce::jmin (sound->length, 1.0e6) * rate);
            }

            const auto from = (int) juce::jmin ((juce::int64) block.getNumSamples(), toSkip);
            const auto num = (int) juce::jmin ((juce::int64) (block.getNumSamples() - from), toKeep);
            toSkip -= from;
            toKeep -= num;

            if (auto r = output.write (block, from, num, rate); r.failed())
                return r;

            reached = juce::jlimit (reached, 1.0f, sound->getProgress());

            if (! keepGoing())
                return stopped();
        }

        if (output.getNumWritten() == 0)
            return failAbout (source, "ne contient aucun son.");

        sound.reset();
        return output.finish();
    }
}

//==============================================================================
juce::String MediaCodec::getReadableExtensions()
{
    return "m4a;aac;mp4;mov;3gp;webm;opus;wma";
}

juce::Result MediaCodec::decodeToWav (const juce::File& source, const juce::File& target, const Progress& progress)
{
    return guarded ([&]
    {
        WIN32_FILE_ATTRIBUTE_DATA info {};

        if (! GetFileAttributesExW (getLongPath (source).toWideCharPointer(), GetFileExInfoStandard, &info))
            return readError (HRESULT_FROM_WIN32 (GetLastError()), source);

        if ((info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0)
            return failAbout (source, "est un dossier. Choisis un son à l'intérieur.");

        if (info.nFileSizeHigh == 0 && info.nFileSizeLow == 0)
            return failAbout (source, "est vide. Recopie-le depuis ton téléphone, puis réessaie.");

        // Un autre logiciel le garde peut-être pour lui seul : mieux vaut le savoir avant de le croire abîmé.
        const auto handle = CreateFileW (getLongPath (source).toWideCharPointer(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                         nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);

        if (handle == INVALID_HANDLE_VALUE)
            return readError (HRESULT_FROM_WIN32 (GetLastError()), source);

        CloseHandle (handle);

        const WindowsMedia media;
        return media.isReady() ? decode (source, target, progress) : noMediaTools();
    });
}

//==============================================================================
namespace
{
    /** Prépare l'encodeur MP3 de Windows. numChannels passe à 2 si ce débit n'existe pas en mono. */
    bool prepareMp3 (Codec& codec, int rate, int& numChannels, int kbps)
    {
        if (! codec.findEncoder (MFAudioFormat_MP3))
            return false;

        const auto choose = [&]
        {
            return SUCCEEDED (codec.chooseOutput ([rate, numChannels, kbps] (IMFMediaType* type)
            {
                return (int) getNumber (type, MF_MT_AUDIO_SAMPLES_PER_SECOND) == rate
                        && (int) getNumber (type, MF_MT_AUDIO_NUM_CHANNELS) == numChannels
                        && (int) getNumber (type, MF_MT_AUDIO_AVG_BYTES_PER_SECOND) == kbps * 125;
            }));
        };

        if (! choose())
        {
            if (numChannels == 2)
                return false;

            numChannels = 2;

            if (! choose())
                return false;
        }

        const auto input = makeSoundType (MFAudioFormat_PCM);

        if (input == nullptr)
            return false;

        input->SetUINT32 (MF_MT_AUDIO_SAMPLES_PER_SECOND, (UINT32) rate);
        input->SetUINT32 (MF_MT_AUDIO_NUM_CHANNELS, (UINT32) numChannels);
        input->SetUINT32 (MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
        input->SetUINT32 (MF_MT_AUDIO_BLOCK_ALIGNMENT, (UINT32) numChannels * 2);
        input->SetUINT32 (MF_MT_AUDIO_AVG_BYTES_PER_SECOND, (UINT32) (rate * numChannels * 2));
        return SUCCEEDED (codec.transform->SetInputType (0, input.Get(), 0));
    }
}

bool MediaCodec::canWriteMp3()
{
    static const bool possible = []
    {
        const WindowsMedia media;
        Codec codec;
        int numChannels = 2;
        return media.isReady() && prepareMp3 (codec, 44100, numChannels, 192);
    }();

    return possible;
}

juce::Result MediaCodec::writeMp3 (juce::AudioFormatReader& source, float gain, const juce::File& target, int kbps, const Progress& progress)
{
    return guarded ([&]
    {
        const auto rate = juce::roundToInt (source.sampleRate);
        const auto length = source.lengthInSamples;
        auto numChannels = juce::jlimit (1, 2, (int) source.numChannels);

        if (length <= 0 || source.numChannels == 0)
            return juce::Result::fail (U ("Il n'y a aucun son à exporter."));

        const WindowsMedia media;
        Codec codec;

        if (! media.isReady())
            return noMediaTools();

        if (! prepareMp3 (codec, rate, numChannels, kbps))
            return canWriteMp3() ? juce::Result::fail (U ("Windows ne sait pas écrire un MP3 avec ces réglages. Choisis 192 ou 320 kbps, en 44,1 ou 48 kHz."))
                                 : noMediaTools();

        NewFile file (target);
        const Codec::Output write = [&] (const juce::uint8* data, size_t size) { file.write (data, size); };

        if (! file.isOk())
            return file.getResult();

        // Un MP3 est fait de trames de 1152 échantillons. Le codec en garde toujours un peu en réserve :
        // trois trames de silence à la fin poussent dehors les dernières notes.
        constexpr int frame = 1152, blockSize = 4 * frame;
        const auto end = length + 3 * frame;
        juce::AudioBuffer<float> sound (numChannels, blockSize);
        std::vector<juce::int16> samples ((size_t) (blockSize * numChannels));

        for (juce::int64 position = 0; position < end; position += blockSize)
        {
            if (progress != nullptr && ! progress ((float) ((double) position / (double) end)))
                return stopped();

            const auto num = (int) juce::jlimit ((juce::int64) 0, (juce::int64) blockSize, length - position);
            sound.clear();

            if (num > 0 && ! source.read (&sound, 0, num, position, true, true))
                return juce::Result::fail (U ("Le son à exporter n'a pas pu être relu. Réessaie l'export."));

            for (int c = 0; c < numChannels; ++c)
            {
                const auto* in = sound.getReadPointer (c);

                for (int i = 0; i < blockSize; ++i)
                {
                    const auto x = in[i] * gain;
                    samples[(size_t) (i * numChannels + c)] = (juce::int16) juce::roundToInt (std::isfinite (x) ? juce::jlimit (-1.0f, 1.0f, x) * 32767.0f : 0.0f);
                }
            }

            const auto hr = codec.push (samples.data(), samples.size() * sizeof (juce::int16), write);

            if (! file.isOk())
                return file.getResult();

            if (FAILED (hr))
                return juce::Result::fail (U ("Windows n'a pas réussi à écrire ce MP3. Réessaie, ou exporte en WAV."));
        }

        const auto hr = codec.finish (write);

        if (! file.isOk())
            return file.getResult();

        // À débit constant, la taille du fichier dit s'il contient bien toute la chanson.
        if (FAILED (hr) || file.getSize() < (length / frame) * (frame / 8 * kbps * 1000 / rate))
            return juce::Result::fail (U ("Windows n'a pas réussi à écrire ce MP3. Réessaie, ou exporte en WAV."));

        return file.finish();
    });
}
