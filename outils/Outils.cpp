// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
// Outils de fabrication, à lancer dans une console :
//   PosavoixOutils mesures <liste.txt> <sortie.bin>     relève les notes de chaque morceau de la liste, pour régler le détecteur de tonalité
//   PosavoixOutils tonalite <liste.txt> <sortie.txt>                    donne la tonalité trouvée pour chaque morceau
//   PosavoixOutils sons <dossier wav> <dossier ogg> <dossier relu>      convertit les sons, puis les relit pour pouvoir les mesurer
#include "KeyFinder.h"

#include <atomic>
#include <iostream>
#include <mutex>
#include <thread>

namespace
{
    juce::StringArray readList (const juce::File& f)
    {
        juce::StringArray lines;
        f.readLines (lines);
        lines.trim();
        lines.removeEmptyStrings();
        return lines;
    }

    void forEach (int num, const std::function<void (int)>& work)
    {
        std::atomic<int> next { 0 };
        std::vector<std::thread> threads;

        for (int t = 0; t < 6; ++t)
            threads.emplace_back ([&] { for (int i; (i = next++) < num;) work (i); });

        for (auto& t : threads)
            t.join();
    }

    int measure (const juce::File& listFile, const juce::File& output)
    {
        const auto files = readList (listFile);
        std::vector<KeyFinder::Measures> all ((size_t) files.size());

        forEach (files.size(), [&] (int i)
        {
            juce::AudioFormatManager formats;
            formats.registerBasicFormats();

            if (std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (juce::File (files[i]))); reader != nullptr)
                all[(size_t) i] = KeyFinder::measure (*reader);
        });

        output.deleteFile();
        juce::FileOutputStream out (output);

        for (auto& m : all)
        {
            out.writeInt (m.ok ? (int) m.moments.size() : 0);
            out.writeFloat (m.tuning);
            out.writeFloat (m.tuningClarity);
            out.writeFloat ((float) m.seconds);

            if (m.ok)
                for (auto& b : m.moments)
                    out.write (&b, sizeof (b));
        }

        std::cout << files.size() << " morceaux" << std::endl;
        return 0;
    }

    int findKeys (const juce::File& listFile, const juce::File& output)
    {
        const auto files = readList (listFile);
        std::vector<juce::String> lines ((size_t) files.size());

        forEach (files.size(), [&] (int i)
        {
            const auto a = KeyFinder::analyse (juce::File (files[i]));
            const auto best = a.getBest();
            auto& line = lines[(size_t) i];
            line << (int) a.status << "\t" << best.toIndex() << "\t" << a.chances[(size_t) best.toIndex()] << "\t" << KeyAnalysis::getNotesChance (a.chances, best)
                 << "\t" << a.tuning << "\t" << a.seconds << "\t";

            for (auto& s : a.sections)
                line << s.key.toIndex() << "@" << juce::String (s.start, 1) << " ";
        });

        juce::StringArray text;

        for (auto& l : lines)
            text.add (l);

        output.replaceWithText (text.joinIntoString ("\n"));
        return 0;
    }

    int encodeSounds (const juce::File& source, const juce::File& encoded, const juce::File& decoded)
    {
        const auto files = source.findChildFiles (juce::File::findFiles, false, "*.wav");
        encoded.createDirectory();
        decoded.createDirectory();
        std::atomic<int> failures { 0 };

        forEach (files.size(), [&] (int i)
        {
            juce::WavAudioFormat wav;
            juce::OggVorbisAudioFormat ogg;
            const auto oggFile = encoded.getChildFile (files[i].getFileNameWithoutExtension() + ".ogg"), back = decoded.getChildFile (files[i].getFileName());

            auto copy = [&] (juce::AudioFormat& from, const juce::File& in, juce::AudioFormat& to, const juce::File& out, int bits, int quality)
            {
                std::unique_ptr<juce::AudioFormatReader> reader (from.createReaderFor (in.createInputStream().release(), true));
                out.deleteFile();

                if (reader == nullptr)
                    return false;

                std::unique_ptr<juce::AudioFormatWriter> writer (to.createWriterFor (new juce::FileOutputStream (out), reader->sampleRate, reader->numChannels, bits, {}, quality));
                return writer != nullptr && writer->writeFromAudioReader (*reader, 0, reader->lengthInSamples);
            };

            const auto quality = files[i].getSize() > 1200000 ? 6 : 8;      // 192 ou 256 kbit/s

            if (! copy (wav, files[i], ogg, oggFile, 16, quality) || ! copy (ogg, oggFile, wav, back, 32, 0))
                ++failures;
        });

        std::cout << files.size() << " sons, " << failures.load() << " rates" << std::endl;
        return failures.load();
    }
}

int main (int argc, char* argv[])
{
    const juce::StringArray args (argv + 1, argc - 1);
    auto file = [&] (int i) { return juce::File::getCurrentWorkingDirectory().getChildFile (args[i]); };

    if (args[0] == "mesures" && args.size() == 3)
        return measure (file (1), file (2));

    if (args[0] == "tonalite" && args.size() == 3)
        return findKeys (file (1), file (2));

    if (args[0] == "sons" && args.size() == 4)
        return encodeSounds (file (1), file (2), file (3));

    std::cout << "Voir le debut de outils/Outils.cpp" << std::endl;
    return 1;
}
