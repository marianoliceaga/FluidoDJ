// Accuracy bench for the BPM and key analyser.
//
//   FluidoDJAnalysisBench generate <folder> [count]
//       Writes `count` synthetic tracks (default 108) and truth.csv into the folder.
//   FluidoDJAnalysisBench score <truth.csv> [results.csv] [--genre]
//       Analyses every file listed in truth.csv (paths relative to it, or absolute) and
//       prints the accuracy. With results.csv (file,bpm,key from another analyser), scores
//       those results instead, so other programs can be compared on the same files.
//       With --genre, the style column is given to the analyser as the track's genre, as
//       the app does when the tags have one.
//
// truth.csv columns: file,bpm,key,style[,downbeat]. Leave bpm or key empty when unknown;
// the key can be in any notation the app reads ("Am", "8A", "F# minor"). downbeat is the
// time of beat 1 of any bar, in seconds; with it the beat grid is scored too (beat lines
// within 10 ms, and beat 1 of the bar found). Use your own tracks by writing a truth.csv
// for them.

#include <juce_audio_formats/juce_audio_formats.h>

#include "analysis/TrackAnalyzer.h"
#include "SyntheticMusic.h"

#include <iostream>
#include <map>

using namespace bati;

namespace
{
    struct Row { juce::String file, style; double bpm = 0.0; MusicalKey key; double downbeat = -1.0; };

    /** Tonic (pitch class) of a key, found by inverting MusicalKey::fromPitchClass. */
    int tonicOf (const MusicalKey& key)
    {
        for (int pc = 0; pc < 12; ++pc)
            if (MusicalKey::fromPitchClass (pc, key.major) == key)
                return pc;
        return -1;
    }

    std::vector<Row> readCsv (const juce::File& csv)
    {
        std::vector<Row> rows;
        juce::StringArray lines;
        csv.readLines (lines);

        for (int i = 1; i < lines.size(); ++i)
        {
            const auto cells = juce::StringArray::fromTokens (lines[i], ",", "\"");
            if (cells.size() < 2 || cells[0].trim().isEmpty())
                continue;

            Row row;
            row.file = cells[0].trim().unquoted();
            row.bpm = cells[1].trim().getDoubleValue();
            row.key = cells.size() > 2 ? MusicalKey::parse (cells[2].trim()) : MusicalKey {};
            row.style = cells.size() > 3 ? cells[3].trim() : juce::String ("-");
            if (cells.size() > 4 && cells[4].trim().isNotEmpty())
                row.downbeat = cells[4].trim().getDoubleValue();
            rows.push_back (row);
        }

        return rows;
    }

    int generate (const juce::File& folder, int count)
    {
        folder.createDirectory();
        juce::WavAudioFormat wav;
        juce::String truth ("file,bpm,key,style,downbeat\n");
        constexpr double rate = 44100.0;

        for (const auto& spec : bench::makeCorpus (count))
        {
            auto audio = bench::render (spec, rate);

            // Real tracks rarely start exactly on beat 1: cut 0-3 beats from the start
            // (so it starts on beat 1, 2, 3 or 4) and put up to 1.5 s of silence before.
            juce::Random random (spec.seed * 7919);
            const auto beat = 60.0 / spec.bpm;
            const auto cutBeats = (int) (spec.seed % 4);
            const auto silence = random.nextDouble() * 1.5;
            const auto cut = juce::jmin (audio.size(), (size_t) std::round (cutBeats * beat * rate));
            audio.erase (audio.begin(), audio.begin() + (std::ptrdiff_t) cut);
            audio.insert (audio.begin(), (size_t) std::round (silence * rate), 0.0f);
            const auto downbeat = silence + (cutBeats == 0 ? 0.0 : (4 - cutBeats) * beat);

            const auto key = MusicalKey::fromPitchClass (spec.tonic, spec.major);
            const auto name = juce::String ((int) spec.seed).paddedLeft ('0', 3) + "_" + bench::styleName (spec.style) + ".wav";
            const auto file = folder.getChildFile (name);
            file.deleteFile();

            std::unique_ptr<juce::OutputStream> stream (file.createOutputStream().release());
            std::unique_ptr<juce::AudioFormatWriter> writer (wav.createWriterFor (stream.get(), rate, 1, 16, {}, 0));
            if (writer == nullptr)
            {
                std::cerr << "cannot write " << file.getFullPathName() << "\n";
                return 1;
            }
            stream.release();

            const float* channels[] { audio.data() };
            writer->writeFromFloatArrays (channels, 1, (int) audio.size());
            writer.reset();

            // Ambient tracks have no beat to speak of: only their key is scored.
            truth << name << "," << (spec.style == bench::Style::ambient ? juce::String() : juce::String (spec.bpm))
                  << "," << key.toString (KeyNotation::musical) << "," << bench::styleName (spec.style)
                  << "," << (spec.style == bench::Style::ambient ? juce::String() : juce::String (downbeat, 6)) << "\n";
            std::cout << name << "\n";
        }

        folder.getChildFile ("truth.csv").replaceWithText (truth);
        return 0;
    }

    struct Tally
    {
        int bpmCount = 0, bpmFine = 0, bpmExact = 0, bpmClose = 0, bpmOctave = 0;
        int keyCount = 0, keyExact = 0;
        int gridCount = 0, gridBeat = 0, gridBar = 0;
        double keyScore = 0.0, seconds = 0.0;

        void add (const Row& truth, double bpm, const MusicalKey& key, double firstBeat = -2.0)
        {
            // The grid is scored at the true tempo only (a wrong tempo drifts anyway).
            if (truth.downbeat >= 0.0 && truth.bpm > 0.0 && firstBeat > -2.0)
            {
                ++gridCount;
                if (firstBeat >= 0.0 && std::abs (bpm - truth.bpm) <= 0.1)
                {
                    const auto period = 60.0 / truth.bpm;
                    const auto beats = (firstBeat - truth.downbeat) / period;
                    const auto nearest = std::round (beats);
                    if (std::abs (beats - nearest) * period <= 0.010)
                    {
                        ++gridBeat;
                        if (((juce::int64) nearest % 4 + 4) % 4 == 0)
                            ++gridBar;
                    }
                }
            }

            if (truth.bpm > 0.0)
            {
                ++bpmCount;
                const auto near = [&] (double target, double tolerance) { return std::abs (bpm - target) <= tolerance; };
                if (near (truth.bpm, 0.01)) ++bpmFine;
                if (near (truth.bpm, 0.1)) ++bpmExact;
                if (near (truth.bpm, truth.bpm * 0.04)) ++bpmClose;
                for (auto f : { 1.0, 2.0, 0.5, 3.0, 1.0 / 3.0, 1.5, 2.0 / 3.0 })
                    if (near (truth.bpm * f, truth.bpm * f * 0.04)) { ++bpmOctave; break; }
            }

            if (truth.key.isValid())
            {
                ++keyCount;
                if (key.isValid())
                {
                    const auto s = bench::keyScore (tonicOf (truth.key), truth.key.major, tonicOf (key), key.major);
                    keyScore += s;
                    if (s == 1.0) ++keyExact;
                }
            }
        }

        juce::String line (const juce::String& name) const
        {
            const auto pct = [] (int a, int b) { return b > 0 ? juce::String (100.0 * a / b, 1) + "%" : juce::String ("-"); };
            return name.paddedRight (' ', 11)
                 + " BPM n=" + juce::String (bpmCount).paddedRight (' ', 4)
                 + " 0.01 " + pct (bpmFine, bpmCount).paddedRight (' ', 7)
                 + " 0.1 " + pct (bpmExact, bpmCount).paddedRight (' ', 7)
                 + " 4% " + pct (bpmClose, bpmCount).paddedRight (' ', 7)
                 + " x2/x3 " + pct (bpmOctave, bpmCount).paddedRight (' ', 7)
                 + " | key n=" + juce::String (keyCount).paddedRight (' ', 4)
                 + " exact " + pct (keyExact, keyCount).paddedRight (' ', 7)
                 + " MIREX " + (keyCount > 0 ? juce::String (100.0 * keyScore / keyCount, 1) + "%" : juce::String ("-")).paddedRight (' ', 7)
                 + (gridCount > 0 ? " | grid n=" + juce::String (gridCount).paddedRight (' ', 4)
                                      + " beat " + pct (gridBeat, gridCount).paddedRight (' ', 7)
                                      + " bar " + pct (gridBar, gridCount)
                                  : juce::String());
        }
    };

    int score (const juce::File& truthCsv, const juce::File& resultsCsv, bool useGenre)
    {
        const auto truth = readCsv (truthCsv);
        std::map<juce::String, Row> external;
        if (resultsCsv != juce::File())
            for (const auto& r : readCsv (resultsCsv))
                external[juce::File (r.file).getFileName()] = r;

        juce::AudioFormatManager formats;
        formats.registerBasicFormats();

        std::map<juce::String, Tally> byStyle;
        Tally all;

        for (const auto& row : truth)
        {
            const auto file = juce::File::isAbsolutePath (row.file) ? juce::File (row.file)
                                                                   : truthCsv.getSiblingFile (row.file);
            double bpm = 0.0, firstBeat = -2.0; // -2 = not scored (other programs)
            MusicalKey key;
            double seconds = 0.0;

            if (resultsCsv != juce::File())
            {
                const auto found = external.find (file.getFileName());
                if (found != external.end()) { bpm = found->second.bpm; key = found->second.key; }
            }
            else
            {
                const auto start = juce::Time::getMillisecondCounterHiRes();
                const auto result = TrackAnalyzer::analyseFile (file, formats, nullptr,
                                                                useGenre ? styles::tempoRanges (row.style)
                                                                         : std::vector<styles::BpmRange> {});
                seconds = (juce::Time::getMillisecondCounterHiRes() - start) / 1000.0;
                bpm = result.bpm;
                key = result.key;
                firstBeat = result.firstBeat;
            }

            std::cout << file.getFileName() << "," << bpm << "," << key.toString (KeyNotation::musical)
                      << " grid " << firstBeat << "  (truth " << row.bpm << " " << row.key.toString (KeyNotation::musical)
                      << " " << row.downbeat << ")\n";

            byStyle[row.style].add (row, bpm, key, firstBeat);
            byStyle[row.style].seconds += seconds;
            all.add (row, bpm, key, firstBeat);
            all.seconds += seconds;
        }

        std::cout << "\n";
        for (const auto& [style, tally] : byStyle)
            std::cout << tally.line (style) << "\n";
        std::cout << all.line ("ALL") << "\n";
        if (all.seconds > 0.0)
            std::cout << "time " << juce::String (all.seconds / juce::jmax<size_t> (1, truth.size()), 2) << " s per track\n";
        return 0;
    }
}

int main (int argc, char* argv[])
{
    const juce::StringArray args (argv + 1, argc - 1);

    if (args.size() >= 2 && args[0] == "generate")
        return generate (juce::File::getCurrentWorkingDirectory().getChildFile (args[1]),
                         args.size() > 2 ? args[2].getIntValue() : 108);

    if (args.size() >= 2 && args[0] == "score")
    {
        auto rest = args;
        const auto useGenre = rest.contains ("--genre");
        rest.removeString ("--genre");
        return score (juce::File::getCurrentWorkingDirectory().getChildFile (rest[1]),
                      rest.size() > 2 ? juce::File::getCurrentWorkingDirectory().getChildFile (rest[2]) : juce::File(),
                      useGenre);
    }

    std::cerr << "usage: FluidoDJAnalysisBench generate <folder> [count] | score <truth.csv> [results.csv] [--genre]\n";
    return 2;
}
