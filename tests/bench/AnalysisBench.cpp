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
//   FluidoDJAnalysisBench variable [per kind]
//       Scores the variable-tempo grids on tracks that drift or change tempo.
//   FluidoDJAnalysisBench inspect <folder>
//       Prints the tempo and grid of every file in a folder (for real recordings).
//   FluidoDJAnalysisBench phrases <folder>
//       Prints the phrases of every file in a folder and what they were decided on.
//   FluidoDJAnalysisBench vocals <folder> [labels folder]
//       Prints where every file in a folder has vocals (needs the Spleeter models next to
//       the bench). With <name>.lab files ("start end sing|nosing" lines, in seconds, as
//       the Jamendo corpus has them), also how much of the time is right.
//
// truth.csv columns: file,bpm,key,style[,downbeat]. Leave bpm or key empty when unknown;
// the key can be in any notation the app reads ("Am", "8A", "F# minor"). downbeat is the
// time of beat 1 of any bar, in seconds; with it the beat grid is scored too (beat lines
// within 10 ms, and beat 1 of the bar found). Use your own tracks by writing a truth.csv
// for them.

#include <juce_audio_formats/juce_audio_formats.h>

#include "analysis/PhraseAnalyzer.h"
#include "analysis/TrackAnalyzer.h"
#include "analysis/VocalDetector.h"
#include "SyntheticMusic.h"

#include <future>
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

namespace
{
    /** Tracks whose tempo is not steady, and steady ones played by hand (which must keep a
        fixed grid). Rendered in memory: prints how many get a variable grid, how many of
        its beats fall within 25 ms of the real ones, and in how many beat 1 is right. */
    int variable (int perKind)
    {
        struct Kind { const char* name; double driftPercent, changePercent, jitter; bool isVariable; };
        const Kind kinds[] { { "steady", 0, 0, 0, false }, { "steady, live", 0, 0, 0.012, false },
                             { "drifts 1 %", 1, 0, 0.010, true }, { "drifts 3 %", 3, 0, 0.012, true },
                             { "drifts 6 %", 6, 0, 0.012, true }, { "changes 8 %", 0, 8, 0.0, true },
                             { "changes 20 %", 0, 20, 0.005, true } };
        constexpr double rate = 44100.0;
        const auto corpus = bench::makeCorpus (108);

        struct Outcome { bool found = false, bar = false; double close = 0.0, bpm = 0.0, mine = 0.0; juce::String style; };
        for (const auto& kind : kinds)
        {
            std::vector<std::future<Outcome>> jobs;
            std::vector<Outcome> outcomes;
            const auto collect = [&] { for (auto& j : jobs) outcomes.push_back (j.get()); jobs.clear(); };

            for (int i = 0, made = 0; made < perKind; ++i)
            {
                auto spec = corpus[(size_t) (i * 5 % 108)];
                if (spec.style == bench::Style::ambient)
                    continue;
                ++made;
                spec.jitterSeconds = kind.jitter;

                jobs.push_back (std::async (std::launch::async, [spec, kind, i]() mutable
                {
                    // Tempo beat by beat: slow waves of different lengths, or a change half way.
                    juce::Random random (i * 31 + 7);
                    std::vector<double> times { 0.0 };
                    const auto p1 = random.nextDouble() * 6.28, p2 = random.nextDouble() * 6.28;
                    const auto changeAt = 64 + 4 * random.nextInt (8), sign = random.nextBool() ? 1 : -1;
                    for (int b = 0; b < 200; ++b)
                    {
                        const auto wave = 0.6 * std::sin (b / 160.0 * 6.28 * 1.1 + p1) + 0.4 * std::sin (b / 160.0 * 6.28 * 2.7 + p2);
                        const auto bpm = spec.bpm * (1.0 + kind.driftPercent / 100.0 * wave)
                                                  * (b >= changeAt ? 1.0 + sign * kind.changePercent / 100.0 : 1.0);
                        times.push_back (times.back() + 60.0 / bpm);
                    }
                    if (kind.isVariable)
                        spec.timeOfBeat = [times] (double beat)
                        {
                            const auto k = juce::jlimit (0, (int) times.size() - 2, (int) std::floor (beat));
                            return times[(size_t) k] + (beat - k) * (times[(size_t) k + 1] - times[(size_t) k]);
                        };

                    const auto audio = bench::render (spec, rate);
                    const auto tempo = TrackAnalyzer::detectTempo (audio.data(), (int) audio.size(), rate, styles::tempoRanges (bench::styleName (spec.style)));
                    Outcome o;
                    o.style = bench::styleName (spec.style);
                    o.bpm = spec.bpm;
                    o.mine = tempo.bpm;
                    const auto map = TrackAnalyzer::detectTempoMap (audio.data(), (int) audio.size(), rate, tempo.bpm);
                    o.found = map.isVariable();
                    int close = 0, bars = 0, total = 0;
                    if (o.found)
                        for (int b = 0; b < 160; ++b)
                        {
                            const auto t = times[(size_t) b];
                            const auto nearest = (juce::int64) std::llround (map.beatAt (t));
                            const auto near = std::abs (map.timeOfBeat ((double) nearest) - t) < 0.025;
                            ++total;
                            close += near;
                            bars += near && map.beatInBar (nearest) == b % 4;
                        }
                    o.close = total > 0 ? 100.0 * close / total : 0.0;
                    o.bar = total > 0 && bars > total / 2;
                    return o;
                }));
                if (jobs.size() == 4)
                    collect();
            }
            collect();

            int found = 0, bar = 0;
            double close = 0.0;
            for (const auto& o : outcomes)
            {
                found += o.found; bar += o.bar; close += o.close;
                if (o.found != kind.isVariable || (o.found && o.close < 90.0))
                    std::cout << "    " << o.style << " " << o.bpm << " read " << o.mine << (o.found ? " variable" : " fixed") << ", beats " << o.close << "%\n";
            }
            std::cout << juce::String (kind.name).paddedRight (' ', 14) << " variable grid " << found << "/" << outcomes.size();
            if (found > 0)
                std::cout << "  beats within 25 ms " << juce::String (close / found, 1) << "%  beat 1 " << bar << "/" << found;
            std::cout << std::endl;
        }
        return 0;
    }

    /** For real recordings: the grid each file in a folder gets. */
    int inspect (const juce::File& folder)
    {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        auto files = folder.findChildFiles (juce::File::findFiles, true, "*.mp3;*.wav;*.flac;*.ogg");
        files.sort();
        for (const auto& file : files)
        {
            const auto result = TrackAnalyzer::analyseFile (file, formats);
            const auto& markers = result.map.getMarkers();
            std::cout << file.getFileName() << "\t" << result.bpm << "\t" << (result.map.isVariable() ? "variable" : "fixed");
            if (result.map.isVariable())
            {
                auto low = 1000.0, high = 0.0;
                for (const auto& m : markers) { low = juce::jmin (low, m.bpm); high = juce::jmax (high, m.bpm); }
                std::cout << "\t" << markers.size() << " markers, " << juce::String (low, 1) << " to " << juce::String (high, 1) << " BPM";
            }
            std::cout << std::endl;
        }
        return 0;
    }

    int phrases (const juce::File& folder)
    {
        static constexpr const char* names[] { "intro", "groove", "build", "drop", "break", "outro" };
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        auto files = folder.findChildFiles (juce::File::findFiles, true, "*.mp3;*.wav;*.flac;*.ogg");
        files.sort();

        for (const auto& file : files)
        {
            const auto audio = TrackAnalyzer::decodeMono (file, formats);
            const auto n = (int) audio.samples.size();
            const auto grids = TrackAnalyzer::detectGrids (audio.samples.data(), n, audio.sampleRate);
            const auto grid = grids.map.isVariable() ? grids.map : TempoMap::fixed (grids.tempo.bpm, grids.tempo.firstBeat);

            std::cout << file.getFileName() << "\t" << juce::String (grids.tempo.bpm, 2) << " BPM\n";
            for (const auto& s : PhraseAnalyzer::findStretches (audio.samples.data(), n, audio.sampleRate, grid))
                std::cout << "\t" << juce::String (s.start, 2) << "\t" << names[(size_t) s.kind] << "\t" << s.numBars << " bars\tbass "
                          << juce::String (s.bassDb, 1) << "\tloudness " << juce::String (s.loudnessDb, 1) << "\ttexture " << juce::String (s.textureDb, 1) << "\trise "
                          << juce::String (s.riseDb, 1) << "\n";
            std::cout << std::flush;
        }
        return 0;
    }

    int vocals (const juce::File& folder, const juce::File& labels)
    {
        if (! VocalDetector::isAvailable())
        {
            std::cerr << "The Spleeter models or ONNX Runtime are missing\n";
            return 1;
        }

        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        auto files = folder.findChildFiles (juce::File::findFiles, true, "*.mp3;*.wav;*.flac;*.ogg");
        files.sort();
        double right = 0.0, sung = 0.0, found = 0.0, both = 0.0, all = 0.0;

        for (const auto& file : files)
        {
            const auto audio = TrackAnalyzer::decodeMono (file, formats);
            const auto n = (int) audio.samples.size();
            const auto started = juce::Time::getMillisecondCounterHiRes();
            const auto map = VocalDetector::analyse (audio.samples.data(), n, audio.sampleRate);
            const auto took = (juce::Time::getMillisecondCounterHiRes() - started) / 1000.0;
            const auto seconds = n / audio.sampleRate;

            auto covered = 0.0;
            for (const auto& s : map.getStretches())
                covered += s.end - s.start;
            std::cout << file.getFileName() << "\t" << juce::String (took, 1) << " s\t" << juce::String (100.0 * covered / seconds, 0) << " % vocal";

            if (const auto lab = labels.getChildFile (file.getFileNameWithoutExtension() + ".lab"); lab.existsAsFile())
            {
                juce::StringArray lines;
                lab.readLines (lines);
                std::vector<VocalMap::Stretch> truth;
                for (const auto& line : lines)
                    if (const auto cells = juce::StringArray::fromTokens (line, " \t", {}); cells.size() >= 3 && cells[2] == "sing")
                        truth.push_back ({ cells[0].getDoubleValue(), cells[1].getDoubleValue() });

                const VocalMap wanted (truth);
                double hits = 0.0;
                constexpr double step = 0.02;
                for (double t = 0.0; t < seconds; t += step)
                {
                    const auto a = wanted.isVocalAt (t), b = map.isVocalAt (t);
                    hits += a == b ? step : 0.0;
                    sung += a ? step : 0.0;
                    found += b ? step : 0.0;
                    both += a && b ? step : 0.0;
                }
                right += hits;
                all += seconds;
                std::cout << "\t" << juce::String (100.0 * hits / seconds, 0) << " % right";
            }
            else
            {
                for (const auto& s : map.getStretches())
                    std::cout << "\t" << juce::String (s.start, 1) << "-" << juce::String (s.end, 1);
            }
            std::cout << std::endl;
        }

        if (all > 0.0)
            std::cout << "right " << juce::String (100.0 * right / all, 1) << " %, precision " << juce::String (100.0 * both / juce::jmax (0.001, found), 1)
                      << " %, recall " << juce::String (100.0 * both / juce::jmax (0.001, sung), 1) << " %" << std::endl;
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

    if (args.size() >= 1 && args[0] == "variable")
        return variable (args.size() > 1 ? args[1].getIntValue() : 24);

    if (args.size() >= 2 && args[0] == "inspect")
        return inspect (juce::File::getCurrentWorkingDirectory().getChildFile (args[1]));

    if (args.size() >= 2 && args[0] == "phrases")
        return phrases (juce::File::getCurrentWorkingDirectory().getChildFile (args[1]));

    if (args.size() >= 2 && args[0] == "vocals")
        return vocals (juce::File::getCurrentWorkingDirectory().getChildFile (args[1]),
                       args.size() > 2 ? juce::File::getCurrentWorkingDirectory().getChildFile (args[2]) : juce::File());

    std::cerr << "usage: FluidoDJAnalysisBench generate <folder> [count] | score <truth.csv> [results.csv] [--genre] | variable [per kind] | inspect <folder> | phrases <folder> | vocals <folder> [labels folder]\n";
    return 2;
}
