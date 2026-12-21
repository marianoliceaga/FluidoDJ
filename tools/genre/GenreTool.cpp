// Command-line tool for the offline genre model (see docs/GENRE.md).
//
//   FluidoDJGenreTool features <list.csv> <out.csv> [threads]
//       list.csv columns: file,label,group (more columns are ignored; paths absolute or
//       relative to the list). Writes file,label,group and the features of each file
//       that could be decoded, in the list's order.
//   FluidoDJGenreTool clap <list.csv> <out.csv> [threads]
//       The same with CLAP embeddings (clap_0..clap_511), computed as the app does: needs
//       clap_audio.onnx and onnxruntime.dll next to the tool and a trained CLAP classifier.
//       tools/genre/clap_features.py gives the same numbers faster, for training.
//   FluidoDJGenreTool families
//       Reads genre names from stdin, one per line, and prints "name<TAB>family" with
//       the app's own mapping (styles::genreFamily), so training labels match the app.
//   FluidoDJGenreTool synthetic <folder> [count]
//       Writes synthetic tracks (the analysis bench's) and a list.csv labelled with
//       their family: a small set to test the training pipeline end to end.
//   FluidoDJGenreTool predict <file>...
//       Prints the family the app's best model gives each file (CLAP when available).

#include <juce_audio_formats/juce_audio_formats.h>

#include "SyntheticMusic.h"
#include "genre/ClapGenre.h"
#include "genre/GenreFeatures.h"
#include "genre/GenreModel.h"
#include "genre/StyleCatalog.h"

#include <iostream>

using namespace bati;

namespace
{
    int features (const juce::File& list, const juce::File& out, int threads, bool clap)
    {
        juce::StringArray lines;
        list.readLines (lines);
        lines.removeEmptyStrings();
        if (lines.isEmpty())
        {
            std::cerr << "empty list\n";
            return 1;
        }

        struct Row { juce::File file; juce::String label, group; juce::String result; };
        std::vector<Row> rows;
        for (int i = 1; i < lines.size(); ++i)
        {
            const auto cells = juce::StringArray::fromTokens (lines[i], ",", "\"");
            if (cells.size() < 2)
                continue;
            const auto path = cells[0].unquoted().trim();
            rows.push_back ({ juce::File::isAbsolutePath (path) ? juce::File (path) : list.getSiblingFile (path),
                              cells[1].unquoted().trim(), cells.size() > 2 ? cells[2].unquoted().trim() : juce::String() });
        }

        std::atomic<int> done { 0 }, failed { 0 };
        juce::ThreadPool pool (juce::jmax (1, threads));
        for (auto& row : rows)
        {
            pool.addJob ([&row, &done, &failed, clap, total = (int) rows.size()]
            {
                juce::AudioFormatManager formats;
                formats.registerBasicFormats();
                // for training the shipped classifier: the middle 30 seconds only
                const auto f = clap ? genre::clap::middleView (genre::clap::embedFile (row.file, formats))
                                    : genre::extractFromFile (row.file, formats);

                if (f.empty())
                {
                    ++failed;
                }
                else
                {
                    juce::String line;
                    for (auto v : f)
                        line << "," << juce::String (v, 6);
                    row.result = line;
                }

                if (const auto n = ++done; n % 100 == 0 || n == total)
                    std::cerr << n << " / " << total << "\n";
            });
        }

        while (pool.getNumJobs() > 0)
            juce::Thread::sleep (200);

        // Quoted, so file names and artists with commas stay one cell.
        const auto cell = [] (const juce::String& s) { return "\"" + s.replace ("\"", "\"\"") + "\""; };
        juce::StringArray names (genre::featureNames());
        if (clap)
        {
            names.clear();
            for (int i = 0; i < genre::clap::embeddingSize; ++i)
                names.add ("clap_" + juce::String (i));
        }
        juce::String text ("file,label,group," + names.joinIntoString (",") + "\n");
        for (const auto& row : rows)
            if (row.result.isNotEmpty())
                text << cell (row.file.getFileName()) << "," << cell (row.label) << "," << cell (row.group) << row.result << "\n";

        if (! out.replaceWithText (text))
        {
            std::cerr << "cannot write " << out.getFullPathName() << "\n";
            return 1;
        }

        std::cerr << "features of " << (int) rows.size() - failed.load() << " files, " << failed.load() << " failed\n";
        return 0;
    }

    int families()
    {
        std::string line;
        while (std::getline (std::cin, line))
        {
            const auto text = juce::String::fromUTF8 (line.c_str()).trim();
            std::cout << text << "\t" << styles::genreFamily (text) << "\n";
        }
        return 0;
    }

    juce::String familyOf (bench::Style style)
    {
        switch (style)
        {
            case bench::Style::house:       return "House";
            case bench::Style::techno:      return "Techno";
            case bench::Style::trance:      return "Trance";
            case bench::Style::drumAndBass: return "Drum & Bass";
            case bench::Style::hipHop:      return "Hip-hop y R&B";
            case bench::Style::reggaeton:   return "Latino y urbano";
            case bench::Style::dubstep:     return "UK Bass y Club";
            case bench::Style::disco:       return "Disco y afines";
            case bench::Style::ambient:     return "Otros";
        }
        return {};
    }

    int synthetic (const juce::File& folder, int count)
    {
        folder.createDirectory();
        juce::WavAudioFormat wav;
        juce::String list ("file,label,group\n");

        for (const auto& spec : bench::makeCorpus (count))
        {
            const auto audio = bench::render (spec, 44100.0);
            const auto name = juce::String ((int) spec.seed).paddedLeft ('0', 4) + "_" + bench::styleName (spec.style) + ".wav";
            const auto file = folder.getChildFile (name);
            file.deleteFile();

            std::unique_ptr<juce::OutputStream> stream (file.createOutputStream().release());
            std::unique_ptr<juce::AudioFormatWriter> writer (wav.createWriterFor (stream.get(), 44100.0, 1, 16, {}, 0));
            stream.release();
            const float* channels[] { audio.data() };
            writer->writeFromFloatArrays (channels, 1, (int) audio.size());

            list << name << ",\"" << familyOf (spec.style) << "\"," << (int) spec.seed << "\n";
        }

        folder.getChildFile ("list.csv").replaceWithText (list);
        return 0;
    }

    int predict (const juce::StringArray& files)
    {
        if (! genre::clap::isAvailable() && ! genre::isModelAvailable())
            std::cerr << "(the built-in model is not trained on real music: " << genre::modelData().trainedOn << ")\n";

        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        for (const auto& path : files)
        {
            const auto p = genre::predictWithBestModel (genre::modelInputFromFile (juce::File::getCurrentWorkingDirectory().getChildFile (path), formats));
            std::cout << path << "\t" << p.family << "\t" << juce::String (p.confidence, 2) << (p.sure ? "\tsure" : "") << "\n";
        }
        return 0;
    }
}

int main (int argc, char* argv[])
{
    const juce::StringArray args (argv + 1, argc - 1);
    const auto cwd = juce::File::getCurrentWorkingDirectory();

    if (args.size() >= 3 && args[0] == "features")
        return features (cwd.getChildFile (args[1]), cwd.getChildFile (args[2]),
                         args.size() > 3 ? args[3].getIntValue() : juce::SystemStats::getNumCpus(), false);
    if (args.size() >= 3 && args[0] == "clap")
    {
        if (! genre::clap::isAvailable())
        {
            std::cerr << "CLAP is not available (clap_audio.onnx, onnxruntime.dll or a trained classifier missing)\n";
            return 1;
        }
        return features (cwd.getChildFile (args[1]), cwd.getChildFile (args[2]),
                         args.size() > 3 ? args[3].getIntValue() : 2, true);
    }
    if (args.size() >= 1 && args[0] == "families")
        return families();
    if (args.size() >= 2 && args[0] == "synthetic")
        return synthetic (cwd.getChildFile (args[1]), args.size() > 2 ? args[2].getIntValue() : 216);
    if (args.size() >= 2 && args[0] == "predict")
        return predict (juce::StringArray (args.begin() + 1, args.size() - 1));

    std::cerr << "usage: FluidoDJGenreTool features|clap <list.csv> <out.csv> [threads] | families"
                 " | synthetic <folder> [count] | predict <file>...\n";
    return 2;
}
