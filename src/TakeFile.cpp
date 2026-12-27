// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
#include "TakeFile.h"

#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

//==============================================================================
/** Appelé par le moteur sur son fil d'écriture, jamais sur celui du son : attendre le disque ici ne coupe rien. */
struct TakeWriter  : public juce::AudioFormatWriter
{
    TakeWriter (std::unique_ptr<juce::AudioFormatWriter> w, juce::OutputStream& s)
        : juce::AudioFormatWriter (nullptr, TakeFormat::name, w->getSampleRate(), (unsigned int) w->getNumChannels(), (unsigned int) w->getBitsPerSample()),
          stream (s), inner (std::move (w))
    {
        usesFloatingPointData = inner->isFloatingPoint();
    }

    ~TakeWriter() override
    {
        flush();
    }

    bool write (const int** data, int numSamples) override
    {
        if (! safefile::canWrite ((juce::int64) numSamples * getNumChannels() * getBitsPerSample() / 8) || ! inner->write (data, numSamples))
            return false;

        unflushed += numSamples;

        // Dès le premier bloc, puis toutes les 3 secondes.
        if (std::exchange (isNew, false) || unflushed > (juce::int64) (3.0 * getSampleRate()))
            flush();

        return true;
    }

    bool flush() override
    {
        unflushed = 0;
        const bool ok = inner->flush();     // réécrit l'en-tête avec la longueur atteinte
        stream.flush();                     // attend l'écriture réelle
        return ok;
    }

    juce::OutputStream& stream;     // appartient à inner
    std::unique_ptr<juce::AudioFormatWriter> inner;
    juce::int64 unflushed = 0;
    bool isNew = true;
};

juce::AudioFormatWriter* TakeFormat::createWriterFor (juce::OutputStream* stream, double sampleRate, unsigned int numChannels, int bits,
                                                      const juce::StringPairArray& metadata, int quality)
{
    if (stream == nullptr)
        return nullptr;

    if (std::unique_ptr<juce::AudioFormatWriter> inner (wav.createWriterFor (stream, sampleRate, numChannels, bits, metadata, quality)); inner != nullptr)
        return new TakeWriter (std::move (inner), *stream);

    return nullptr;
}

//==============================================================================
TakeLock::TakeLock (const juce::File& file)
{
    // Pas de FILE_SHARE_DELETE : c'est ce qui interdit l'effacement.
    if (const auto h = CreateFileW (file.getFullPathName().toWideCharPointer(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                    nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr); h != INVALID_HANDLE_VALUE)
        handle = h;
}

TakeLock::~TakeLock()
{
    if (handle != nullptr)
        CloseHandle ((HANDLE) handle);
}

//==============================================================================
namespace takefile
{
    struct Layout
    {
        juce::int64 dataStart = 0, declared = 0, available = 0;
        int frameSize = 0, numChannels = 0;
        double sampleRate = 0.0;
        bool isValid() const    { return dataStart > 0 && frameSize > 0 && sampleRate > 0.0; }
    };

    static Layout readLayout (const juce::File& file)
    {
        Layout layout;
        juce::FileInputStream in (file);

        if (! in.openedOk())
            return layout;

        char id[4] {};
        auto readID = [&] { return in.read (id, 4) == 4; };
        auto is = [&] (const char* text) { return std::memcmp (id, text, 4) == 0; };

        if (! readID() || ! is ("RIFF"))
            return layout;

        in.readInt();

        if (! readID() || ! is ("WAVE"))
            return layout;

        while (in.getPosition() < juce::jmin<juce::int64> (in.getTotalLength(), 1 << 20) && readID())
        {
            const auto size = (juce::uint32) in.readInt();
            const auto start = in.getPosition();

            if (is ("fmt "))
            {
                in.readShort();
                layout.numChannels = in.readShort();
                layout.sampleRate = in.readInt();
                in.readInt();
                layout.frameSize = in.readShort();
            }
            else if (is ("data"))
            {
                layout.dataStart = start;
                layout.declared = size;
                layout.available = juce::jmax ((juce::int64) 0, in.getTotalLength() - start);
                break;
            }

            in.setPosition (start + size + (size & 1));
        }

        return layout;
    }

    double getSeconds (const juce::File& file)
    {
        const auto l = readLayout (file);
        return l.isValid() ? (double) (juce::jmin (l.declared, l.available) / l.frameSize) / l.sampleRate : 0.0;
    }

    bool isInterrupted (const juce::File& file)
    {
        const auto l = readLayout (file);

        // Un en-tête terminé peut être suivi de quelques octets d'informations : on ne compte qu'à partir d'un dixième de seconde.
        return l.isValid() && l.available - l.declared > (juce::int64) (l.sampleRate * 0.1) * l.frameSize;
    }

    std::optional<int> countSounds (const juce::File& file, float quietest, juce::int64& position)
    {
        const auto l = readLayout (file);
        const auto bytes = l.numChannels > 0 ? l.frameSize / l.numChannels : 0;
        const auto length = (int) (0.1 * l.sampleRate) * l.frameSize;

        if (! l.isValid() || bytes < 2 || bytes > 4 || l.available - position < length)
            return {};

        juce::FileInputStream in (file);
        juce::HeapBlock<juce::uint8> block ((size_t) length);

        if (! in.openedOk() || ! in.setPosition (l.dataStart + position))
            return {};

        const auto limit = (juce::int64) (4294967296.0 * juce::Decibels::decibelsToGain ((double) quietest, -200.0));
        int count = 0;

        for (; l.available - position >= length && in.read (block, length) == length; position += length)
        {
            juce::int64 widest = 0;

            for (int ch = 0; ch < l.numChannels; ++ch)
            {
                auto lowest = std::numeric_limits<juce::int64>::max(), highest = std::numeric_limits<juce::int64>::min();

                for (int i = ch * bytes; i < length; i += l.frameSize)
                {
                    // Aligné à gauche sur 32 bits, quel que soit le format.
                    juce::uint32 v = 0;

                    for (int b = 0; b < bytes; ++b)
                        v |= (juce::uint32) block[i + b] << (8 * (4 - bytes + b));

                    lowest = juce::jmin (lowest, (juce::int64) (juce::int32) v);
                    highest = juce::jmax (highest, (juce::int64) (juce::int32) v);
                }

                widest = juce::jmax (widest, highest - lowest);
            }

            if (widest > limit)
                ++count;
        }

        return count;
    }

    bool startsWithBlank (const juce::File& file, double seconds)
    {
        const auto l = readLayout (file);
        auto remaining = (juce::int64) (seconds * l.sampleRate) * l.frameSize;

        if (! l.isValid() || remaining > l.available)
            return false;

        juce::FileInputStream in (file);
        juce::HeapBlock<char> block (1 << 16);

        if (! in.openedOk() || ! in.setPosition (l.dataStart))
            return false;

        while (remaining > 0)
        {
            const auto bytes = (int) juce::jmin<juce::int64> (remaining, 1 << 16);

            if (in.read (block, bytes) != bytes || std::any_of (block.get(), block + bytes, [] (char c) { return c != 0; }))
                return false;

            remaining -= bytes;
        }

        return true;
    }

    juce::Result repair (const juce::File& file)
    {
        const auto l = readLayout (file);

        if (! l.isValid())
            return juce::Result::fail (U ("Le fichier de la prise est illisible : ") + file.getFileName());

        // Après un écran bleu, la fin du fichier peut n'être que des zéros : on s'arrête au dernier vrai son.
        auto frames = l.available / l.frameSize;
        const auto declaredFrames = juce::jmin (l.declared, l.available) / l.frameSize;

        {
            juce::FileInputStream in (file);
            constexpr int blockFrames = 4096;
            juce::HeapBlock<char> block ((size_t) (blockFrames * l.frameSize));

            while (in.openedOk() && frames > declaredFrames)
            {
                const auto first = juce::jmax (declaredFrames, frames - blockFrames);
                const auto bytes = (int) ((frames - first) * l.frameSize);
                in.setPosition (l.dataStart + first * l.frameSize);

                if (in.read (block, bytes) != bytes)
                    break;

                int used = bytes;

                while (used > 0 && block[used - 1] == 0)
                    --used;

                frames = first + (used + l.frameSize - 1) / l.frameSize;

                if (used > 0)
                    break;
            }
        }

        const auto bytes = frames * l.frameSize;

        if (l.dataStart + bytes > 0xfffffff0ll)
            return juce::Result::ok();      // plus de 4 Go : l'en-tête d'un WAV simple ne sait pas l'écrire, on garde ce qui est annoncé

        {
            juce::FileOutputStream out (file);

            if (! out.openedOk() || ! out.setPosition (4) || ! out.writeInt ((int) (juce::uint32) (l.dataStart + bytes - 8))
                 || ! out.setPosition (l.dataStart - 4) || ! out.writeInt ((int) (juce::uint32) bytes))
                return juce::Result::fail (safefile::explainFailure (file));

            out.flush();

            if (out.getStatus().failed())
                return juce::Result::fail (safefile::explainFailure (file));
        }

        return juce::Result::ok();
    }
}
