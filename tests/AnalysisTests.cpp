#include <juce_core/juce_core.h>

#include "analysis/TrackAnalyzer.h"
#include "genre/ClapGenre.h"
#include "genre/GenreFeatures.h"
#include "SyntheticMusic.h"

namespace bati
{

namespace
{
    constexpr double rate = 44100.0;

    /** A drum-like pattern: kick on every beat, hi-hat on the off-beats, 40 seconds. */
    std::vector<float> beatTrack (double bpm, double firstBeat = 0.0, double seconds = 40.0)
    {
        std::vector<float> audio ((size_t) (rate * seconds), 0.0f);
        const auto beat = rate * 60.0 / bpm;
        juce::Random random (42);

        for (double t = firstBeat * rate; t < audio.size(); t += beat)
        {
            for (int i = 0; i < 4000 && (size_t) t + i < audio.size(); ++i)   // kick: 60 Hz decaying sine
                audio[(size_t) t + i] += 0.8f * std::exp (-i / 900.0f) * (float) std::sin (juce::MathConstants<double>::twoPi * 60.0 * i / rate);

            const auto off = (size_t) (t + beat / 2.0);
            for (int i = 0; i < 1500 && off + i < audio.size(); ++i)          // hat: decaying noise
                audio[off + i] += 0.25f * std::exp (-i / 250.0f) * (random.nextFloat() * 2.0f - 1.0f);
        }

        return audio;
    }

    /** Sustained notes (sine with two harmonics) from MIDI note numbers, 20 seconds. */
    std::vector<float> chords (std::initializer_list<int> notes)
    {
        std::vector<float> audio ((size_t) (rate * 20.0), 0.0f);

        for (auto note : notes)
        {
            const auto f = 440.0 * std::pow (2.0, (note - 69) / 12.0);
            for (size_t i = 0; i < audio.size(); ++i)
            {
                const auto phase = juce::MathConstants<double>::twoPi * f * (double) i / rate;
                audio[i] += 0.1f * (float) (std::sin (phase) + 0.4 * std::sin (2 * phase) + 0.2 * std::sin (3 * phase));
            }
        }

        return audio;
    }
}

class AnalysisTests : public juce::UnitTest
{
public:
    AnalysisTests() : juce::UnitTest ("TrackAnalyzer", "FluidoDJ") {}

    void runTest() override
    {
        beginTest ("BPM of synthetic drum patterns");
        for (auto bpm : { 124.0, 128.0, 135.0, 142.0, 174.0, 95.0 })
        {
            const auto audio = beatTrack (bpm);
            const auto detected = TrackAnalyzer::detectBpm (audio.data(), (int) audio.size(), rate);
            expectWithinAbsoluteError (detected, bpm, 0.01, "expected " + juce::String (bpm) + ", got " + juce::String (detected));
        }

        beginTest ("Tempo precision over a whole track (non-integer tempos)");
        for (auto bpm : { 128.37, 133.333, 124.85 })
        {
            const auto audio = beatTrack (bpm, 0.1, 180.0);
            const auto detected = TrackAnalyzer::detectTempo (audio.data(), (int) audio.size(), rate).bpm;
            logMessage ("precision " + juce::String (bpm, 3) + ": got " + juce::String (detected, 4));
            // 0.003 BPM = less than 2 ms of drift per 5 minutes at 128 BPM
            expectWithinAbsoluteError (detected, bpm, 0.003);
        }

        beginTest ("Beat grid anchor");
        for (auto [bpm, first] : { std::pair { 128.0, 0.1234 }, std::pair { 140.0, 0.3 }, std::pair { 124.0, 0.0 } })
        {
            const auto audio = beatTrack (bpm, first);
            const auto tempo = TrackAnalyzer::detectTempo (audio.data(), (int) audio.size(), rate);
            const auto period = 60.0 / bpm;
            auto error = std::fmod (tempo.firstBeat - first + 10.0 * period, period);
            if (error > period / 2) error -= period;
            logMessage ("grid " + juce::String (bpm) + ": expected " + juce::String (first, 4) + ", got "
                        + juce::String (tempo.firstBeat, 4) + " (error " + juce::String (error * 1000.0, 1) + " ms)");
            expectLessThan (std::abs (error), 0.010, "within 10 ms");
        }

        beginTest ("Beat 1 of the bar");
        {
            // Synthetic tracks that start on beat 2, 3 or 4 after some silence: the grid's
            // anchor must be a downbeat, not just any beat.
            const auto corpus = bench::makeCorpus (18);
            for (const auto& spec : corpus)
            {
                if (spec.style == bench::Style::ambient || spec.style == bench::Style::hipHop)
                    continue;

                auto audio = bench::render (spec, rate);
                const auto beat = 60.0 / spec.bpm;
                const auto cutBeats = 1 + (int) (spec.seed % 3);
                audio.erase (audio.begin(), audio.begin() + (std::ptrdiff_t) std::round (cutBeats * beat * rate));
                audio.insert (audio.begin(), (size_t) (0.37 * rate), 0.0f);
                const auto downbeat = 0.37 + (4 - cutBeats) * beat;

                const auto tempo = TrackAnalyzer::detectTempo (audio.data(), (int) audio.size(), rate);
                const auto bar = 4.0 * beat;
                auto error = std::fmod (tempo.firstBeat - downbeat + 10.0 * bar, bar);
                if (error > bar / 2) error -= bar;
                expectLessThan (std::abs (error), 0.010, bench::styleName (spec.style) + " " + juce::String (spec.bpm)
                                                           + ": beat 1 within 10 ms (error " + juce::String (error, 3) + " s)");
                expect (tempo.firstBeat >= 0.0 && tempo.firstBeat < bar + 1e-9, "anchor within the first bar");
            }
        }

        beginTest ("Too short or silent audio gives no BPM");
        {
            std::vector<float> silence ((size_t) rate * 2, 0.0f);
            expectEquals (TrackAnalyzer::detectBpm (silence.data(), (int) silence.size(), rate), 0.0);
        }

        beginTest ("Key of sustained chords");
        {
            // A minor: A C E plus the bass A
            const auto am = chords ({ 45, 57, 60, 64 });
            expect (TrackAnalyzer::detectKey (am.data(), (int) am.size(), rate) == MusicalKey { 8, false }, "A minor");

            // C major: C E G plus the bass C
            const auto c = chords ({ 48, 60, 64, 67 });
            expect (TrackAnalyzer::detectKey (c.data(), (int) c.size(), rate) == MusicalKey { 8, true }, "C major");

            // F# minor: F# A C#
            const auto fsm = chords ({ 42, 54, 57, 61 });
            expect (TrackAnalyzer::detectKey (fsm.data(), (int) fsm.size(), rate) == MusicalKey { 11, false }, "F# minor");
        }
    }
};

static AnalysisTests analysisTests;

/** Prints BPM/key for the files listed in FLUIDODJ_ANALYSE (separated by '|'),
    without modifying them. For checking the detectors against real music. */
class AnalyseRealFiles : public juce::UnitTest
{
public:
    AnalyseRealFiles() : juce::UnitTest ("Analyse real files", "FluidoDJ") {}

    void runTest() override
    {
        beginTest ("Real files");
        const auto list = juce::SystemStats::getEnvironmentVariable ("FLUIDODJ_ANALYSE", {});

        if (list.isEmpty())
            return;

        juce::AudioFormatManager formats;
        formats.registerBasicFormats();

        for (const auto& path : juce::StringArray::fromTokens (list, "|", ""))
        {
            const auto start = juce::Time::getMillisecondCounterHiRes();
            const auto result = TrackAnalyzer::analyseFile (juce::File (path), formats);
            const auto seconds = (juce::Time::getMillisecondCounterHiRes() - start) / 1000.0;

            // Folded low-end energy around the detected beat: 5 ms per character,
            // from 60 ms before the beat; '|' marks the detected beat.
            {
                std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (juce::File (path)));
                juce::AudioBuffer<float> buffer (2, (int) reader->lengthInSamples);
                reader->read (&buffer, 0, buffer.getNumSamples(), 0, true, true);
                std::vector<float> mono ((size_t) buffer.getNumSamples());
                for (size_t i = 0; i < mono.size(); ++i)
                    mono[i] = 0.5f * (buffer.getSample (0, (int) i) + buffer.getSample (1, (int) i));

                const auto tempo = TrackAnalyzer::detectTempo (mono.data(), (int) mono.size(), reader->sampleRate);
                const auto profile = TrackAnalyzer::foldedBassProfile (mono.data(), (int) mono.size(), reader->sampleRate,
                                                                       tempo.bpm, tempo.firstBeat, 0.060);
                const auto peak = *std::max_element (profile.begin(), profile.end());
                juce::String line;
                const juce::String levels (" .:-=+*#%@");
                for (size_t ms = 0; ms + 5 <= profile.size(); ms += 5)
                {
                    float v = 0.0f;
                    for (size_t k = 0; k < 5; ++k) v = juce::jmax (v, profile[ms + k]);
                    line << (ms == 60 ? juce::String ("|") : juce::String::charToString (levels[juce::jlimit (0, 9, (int) (9.0f * v / peak))]));
                }
                logMessage ("profile " + juce::File (path).getFileNameWithoutExtension().substring (0, 18).paddedRight (' ', 18) + " " + line);
            }

            logMessage (juce::File (path).getFileNameWithoutExtension() + "  ->  "
                        + juce::String (result.bpm, 2) + " BPM, " + result.key.toString (KeyNotation::camelot)
                        + " (" + result.key.toString (KeyNotation::musical) + ")  [" + juce::String (seconds, 1) + " s]");
        }
    }
};

static AnalyseRealFiles analyseRealFiles;

} // namespace bati

//==============================================================================
#include "analysis/AnalysisQueue.h"
#include "app/Settings.h"
#include "library/Database.h"
#include "library/TagReader.h"
#include "SyntheticMusic.h"

namespace bati
{

/** The analysis queue writes only the missing BPM and key into the tags, except the
    explicit "Analyse BPM/Key" command, which replaces them. */
class AnalysisQueueTests : public juce::UnitTest
{
public:
    AnalysisQueueTests() : juce::UnitTest ("Analysis queue and tags", "FluidoDJ") {}

    void runTest() override
    {
        const auto dir = juce::File::createTempFile ("fluidodj-analysis");
        dir.createDirectory();

        bench::TrackSpec spec;              // house at 124 BPM in C major
        spec.bpm = 124.0;
        spec.tonic = 0;
        spec.major = true;
        const auto audio = bench::render (spec, 44100.0);

        const auto writeWav = [&] (const juce::File& file)
        {
            juce::WavAudioFormat wav;
            std::unique_ptr<juce::OutputStream> stream (file.createOutputStream().release());
            std::unique_ptr<juce::AudioFormatWriter> writer (wav.createWriterFor (stream.get(), 44100.0, 1, 16, {}, 0));
            stream.release();
            const float* channels[] { audio.data() };
            writer->writeFromFloatArrays (channels, 1, (int) audio.size());
        };

        Settings settings;
        AudioEngine engine (settings);
        Database db (":memory:");
        Library library (db);
        AnalysisQueue queue (library, engine);

        const auto waitForQueue = [&]
        {
            const auto deadline = juce::Time::getMillisecondCounter() + 120000;
            do
                juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
            while (queue.isBusy() && juce::Time::getMillisecondCounter() < deadline);
            juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
        };

        const auto c = MusicalKey::fromPitchClass (0, true);
        const auto am = MusicalKey::fromPitchClass (9, false);

        beginTest ("Filling in keeps a BPM the tags already have");
        {
            const auto file = dir.getChildFile ("half.wav");
            writeWav (file);
            expect (TagReader::writeTags (file, 62.0, {}));

            queue.add ({ file });
            waitForQueue();

            const auto tags = TagReader::read (file);
            expectWithinAbsoluteError (tags.bpm, 62.0, 0.001);
            expect (tags.key == c, "key filled in: " + tags.key.toString (KeyNotation::musical));
        }

        beginTest ("Analyse BPM/Key replaces both");
        {
            const auto file = dir.getChildFile ("half.wav");
            queue.add ({ file }, AnalysisQueue::Mode::replace);
            waitForQueue();

            const auto tags = TagReader::read (file);
            expectWithinAbsoluteError (tags.bpm, 124.0, 0.01);
            expect (tags.key == c);
        }

        beginTest ("A folder and its subfolders: only what is missing");
        {
            const auto folder = dir.getChildFile ("music");
            const auto tagged = folder.getChildFile ("tagged.wav");
            const auto untagged = folder.getChildFile ("sub/untagged.wav");
            untagged.getParentDirectory().createDirectory();
            writeWav (tagged);
            writeWav (untagged);
            expect (TagReader::writeTags (tagged, 100.0, am, "Techno"));

            expectEquals (queue.addFolder (folder), 2);
            waitForQueue();

            // BPM, key and genre stay; only the grid is added, at the tags' BPM (far from
            // the 124 the audio has: set by hand, so it is respected).
            const auto kept = TagReader::read (tagged);
            expectWithinAbsoluteError (kept.bpm, 100.0, 0.001);
            expect (kept.key == am);
            expectEquals (kept.genre, juce::String ("Techno"));
            expect (kept.firstBeat >= 0.0 && kept.firstBeat < 2.4, "grid added at the tags' BPM");

            const auto filled = TagReader::read (untagged);
            expectWithinAbsoluteError (filled.bpm, 124.0, 0.01);
            expect (filled.key == c);
            expect (filled.firstBeat >= 0.0 && filled.firstBeat < 4.0 * 60.0 / 124.0, "grid written");
            expectEquals (queue.getWriteFailures(), 0);

            // Now that both have everything, a second pass touches nothing.
            const auto taggedDate = tagged.getLastModificationTime();
            const auto filledDate = untagged.getLastModificationTime();
            juce::Thread::sleep (1100);
            expectEquals (queue.addFolder (folder), 2);
            waitForQueue();
            expect (tagged.getLastModificationTime() == taggedDate, "a file with BPM, key, genre and grid is not touched");
            expect (untagged.getLastModificationTime() == filledDate);
        }

        beginTest ("Phrases: found with the rest, filled in, and never over a correction");
        {
            const auto file = dir.getChildFile ("phrases.wav");
            writeWav (file);
            queue.add ({ file });
            waitForQueue();
            const auto found = TagReader::read (file);
            expect (found.phrases.isKnown() && ! found.phrases.isEmpty() && ! found.phrases.isEdited(), found.phrases.toString());
            expect (! AnalysisQueue::lacksMarks (found));

            // Everything but the phrases there: only they are added.
            const auto other = dir.getChildFile ("phrases2.wav");
            writeWav (other);
            expect (TagReader::writeTags (other, 124.0, am, "Techno", 124.0, found.firstBeat));
            queue.add ({ other });
            waitForQueue();
            const auto filled = TagReader::read (other);
            expect (filled.phrases == found.phrases, filled.phrases.toString());
            expect (filled.key == am && filled.genre == "Techno");
            expectWithinAbsoluteError (filled.firstBeat, found.firstBeat, 1.0e-6);

            const auto corrected = found.phrases.withKind (0, PhraseKind::drop);
            expect (TagReader::writeMarks (file, corrected, {}));
            queue.add ({ file }, AnalysisQueue::Mode::replace);
            waitForQueue();
            expect (TagReader::read (file).phrases == corrected);
        }

        beginTest ("Analyse the grids: only the grid, only where there is none");
        {
            const auto folder = dir.getChildFile ("grids");
            const auto bare = folder.getChildFile ("bare.wav");
            const auto withBpm = folder.getChildFile ("bpm.wav");
            folder.createDirectory();
            writeWav (bare);
            writeWav (withBpm);
            expect (TagReader::writeTags (withBpm, 100.0, {}));

            queue.add ({ bare, withBpm }, AnalysisQueue::Mode::gridOnly);
            waitForQueue();

            // No BPM, key or genre written; the grid carries its own tempo.
            const auto b = TagReader::read (bare);
            expect (! b.key.isValid(), "no key written");
            expect (b.genre.isEmpty(), "no genre written");
            expect (b.firstBeat >= 0.0 && b.firstBeat < 4.0 * 60.0 / 124.0, "grid written");

            // The tags' BPM stays and the grid is built at it.
            const auto w = TagReader::read (withBpm);
            expectWithinAbsoluteError (w.bpm, 100.0, 0.001);
            expect (! w.key.isValid());
            expect (w.firstBeat >= 0.0 && w.firstBeat < 2.4, "grid at the tags' BPM");

            // A file that already has a grid is not analysed again.
            const auto date = withBpm.getLastModificationTime();
            juce::Thread::sleep (1100);
            queue.add ({ withBpm }, AnalysisQueue::Mode::gridOnly);
            waitForQueue();
            expect (withBpm.getLastModificationTime() == date, "a file with a grid is not touched");
        }

        beginTest ("Find variable tempo: only tracks that vary change their grid");
        {
            const auto folder = dir.getChildFile ("variable");
            const auto steady = folder.getChildFile ("steady.wav"), live = folder.getChildFile ("live.wav");
            folder.createDirectory();
            writeWav (steady);

            const auto corpus = bench::makeCorpus (108);
            auto spec = *std::find_if (corpus.begin(), corpus.end(), [] (const bench::TrackSpec& t) { return t.style == bench::Style::disco; });
            spec.timeOfBeat = [bpm = spec.bpm] (double beat) { return beat * 60.0 / bpm + 0.4 * std::sin (beat / 25.0); };
            const auto audio = bench::render (spec, 44100.0);
            {
                juce::WavAudioFormat wav;
                std::unique_ptr<juce::OutputStream> stream (live.createOutputStream().release());
                auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions {}.withSampleRate (44100.0).withNumChannels (1).withBitsPerSample (16));
                const float* channels[] { audio.data() };
                writer->writeFromFloatArrays (channels, 1, (int) audio.size());
            }

            const auto written = std::round (spec.bpm) + 1.0; // another program's figure
            expect (TagReader::writeTags (steady, 124.0, {}, {}, 124.0, 0.25));
            expect (TagReader::writeTags (live, written, {}, {}, written, 0.25));

            queue.add ({ steady, live }, AnalysisQueue::Mode::findVariable);
            waitForQueue();

            const auto s = TagReader::read (steady);
            expect (! s.tempoMap.isVariable());
            expectWithinAbsoluteError (s.firstBeat, 0.25, 1e-6, "a steady track keeps its grid");

            const auto l = TagReader::read (live);
            expect (l.tempoMap.isVariable(), "the other gets markers");
            expectWithinAbsoluteError (l.bpm, spec.bpm, 1.0, "and their average as its BPM");
            expect (l.genre.isEmpty() && ! l.key.isValid(), "nothing else is written");
        }

        beginTest ("Variable tempo: a steady track whose beat shifts by a quarter keeps a fixed grid");
        {
            const auto corpus = bench::makeCorpus (108);
            auto spec = *std::find_if (corpus.begin(), corpus.end(), [] (const bench::TrackSpec& t) { return t.style == bench::Style::disco; });
            const auto beatLength = 60.0 / spec.bpm;
            const auto isVariable = [&]
            {
                const auto audio = bench::render (spec, 44100.0);
                return TrackAnalyzer::detectTempoMap (audio.data(), (int) audio.size(), 44100.0, spec.bpm).isVariable();
            };

            spec.timeOfBeat = [beatLength] (double beat) { return (beat + (beat >= 80.0 ? 0.25 : 0.0)) * beatLength; };
            expect (! isVariable(), "the tempo never changes");

            spec.timeOfBeat = [beatLength] (double beat) { return (beat + (beat >= 80.0 ? (beat - 80.0) * 0.08 : 0.0)) * beatLength; };
            expect (isVariable(), "here it does");
        }

        beginTest ("The genre in the tags settles a double-tempo reading");
        {
            // A hip-hop track the analyser hears at double tempo when it has no genre.
            const auto corpus = bench::makeCorpus (108);
            const auto hipHop = std::find_if (corpus.begin(), corpus.end(), [] (const bench::TrackSpec& t)
                                              { return t.style == bench::Style::hipHop && t.bpm < 88.0; });
            expect (hipHop != corpus.end());
            const auto beat = bench::render (*hipHop, 44100.0);

            const auto file = dir.getChildFile ("hiphop.wav");
            juce::WavAudioFormat wav;
            std::unique_ptr<juce::OutputStream> stream (file.createOutputStream().release());
            std::unique_ptr<juce::AudioFormatWriter> writer (wav.createWriterFor (stream.get(), 44100.0, 1, 16, {}, 0));
            stream.release();
            const float* channels[] { beat.data() };
            writer->writeFromFloatArrays (channels, 1, (int) beat.size());
            writer.reset();

            expect (TagReader::writeTags (file, 0.0, {}, "Hip-Hop/Rap"));
            queue.add ({ file });
            waitForQueue();

            const auto tags = TagReader::read (file);
            expectWithinAbsoluteError (tags.bpm, hipHop->bpm, 0.1);
            expectEquals (tags.genre, juce::String ("Hip-Hop/Rap"), "the genre is kept");
        }

        beginTest ("A genre found online is written only when the file has none");
        {
            juce::StringArray asked;
            queue.setOnlineGenreLookup ([] { return true; });
            queue.setGenreLookup ([&asked] (const juce::String& artist, const juce::String& title)
            {
                asked.add (artist + " / " + title);
                discogs::GenreMatch match;
                match.genre = "Deep House";
                match.family = "House";
                match.confidence = 1.0;
                match.releases = 2;
                match.pageUrl = "https://www.discogs.com/release/1";
                return match;
            });

            const auto folder = dir.getChildFile ("online");
            const auto named = folder.getChildFile ("Kerri Chandler - Rain.wav"); // artist and title from the name
            const auto withGenre = folder.getChildFile ("Someone - Else.wav");
            folder.createDirectory();
            writeWav (named);
            writeWav (withGenre);
            expect (TagReader::writeTags (withGenre, 0.0, {}, "Techno"));

            queue.addFolder (folder);
            waitForQueue();

            expectEquals (TagReader::read (named).genre, juce::String ("Deep House"));
            expectEquals (TagReader::read (withGenre).genre, juce::String ("Techno"), "never overwritten");
            expectEquals (asked.joinIntoString ("|"), juce::String ("Kerri Chandler / Rain"), "no lookup for a file with a genre");

            queue.add ({ named });
            waitForQueue();
            expectEquals (asked.size(), 1, "asked once per session");

            queue.setOnlineGenreLookup ([] { return false; });
        }

        beginTest ("The offline model: every guess is written, unsure ones marked in the library");
        {
            auto sure = true;
            queue.setGenreModel ([&sure] (const std::vector<float>& features)
            {
                genre::Prediction p;
                // The model gets features, or CLAP's embedding when the tests have CLAP.
                if (features.size() == (size_t) (genre::clap::isAvailable() ? genre::clap::inputSize
                                                                             : genre::numFeatures()))
                {
                    p.family = "Techno";
                    p.confidence = sure ? 0.95 : 0.4;
                    p.sure = sure;
                }
                return p;
            });

            const auto folder = dir.getChildFile ("model");
            folder.createDirectory();
            const auto first = folder.getChildFile ("first.wav");
            const auto second = folder.getChildFile ("second.wav");
            writeWav (first);
            writeWav (second);

            queue.add ({ first });
            waitForQueue();
            expectEquals (TagReader::read (first).genre, juce::String ("Techno"));

            sure = false;
            library.addFolder (folder);
            {
                const auto deadline = juce::Time::getMillisecondCounter() + 30000;
                while (library.findTrack (second) == nullptr && juce::Time::getMillisecondCounter() < deadline)
                    juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
            }
            queue.add ({ second });
            waitForQueue();
            expectEquals (TagReader::read (second).genre, juce::String ("Techno"), "an unsure guess is written too");
            if (const auto* track = library.findTrack (second))
            {
                expect (track->isGenreGuess(), "marked as a guess in the library");
                expectEquals (track->getDisplayGenre(), juce::String ("Techno?"));
            }
            else
            {
                expect (false, "the folder was scanned");
            }

            queue.setGenreModel (nullptr);
        }

        beginTest ("Analyse BPM/Key/Genre on chosen tracks replaces the genre too");
        {
            const auto folder = dir.getChildFile ("redo");
            folder.createDirectory();
            const auto file = folder.getChildFile ("labelled.wav");
            writeWav (file);
            expect (TagReader::writeTags (file, 124.0, c, "Trance"));

            juce::String model = "House";
            queue.setGenreModel ([&model] (const std::vector<float>& features)
            {
                genre::Prediction p;
                if (features.size() == (size_t) (genre::clap::isAvailable() ? genre::clap::inputSize
                                                                             : genre::numFeatures()))
                {
                    p.family = model;
                    p.confidence = 0.95;
                    p.sure = true;
                }
                return p;
            });

            queue.add ({ file });
            waitForQueue();
            expectEquals (TagReader::read (file).genre, juce::String ("Trance"), "filling in keeps the genre");

            queue.add ({ file }, AnalysisQueue::Mode::replace);
            waitForQueue();
            expectEquals (TagReader::read (file).genre, juce::String ("House"), "replaced");

            model = "Otros"; // no genre found: the old one stays
            queue.add ({ file }, AnalysisQueue::Mode::replace);
            waitForQueue();
            expectEquals (TagReader::read (file).genre, juce::String ("House"));

            queue.setGenreModel (nullptr);
        }

        dir.deleteRecursively();
    }
};

static AnalysisQueueTests analysisQueueTests;

/** A small slice of the analysis bench (one track of each style), so a change that
    makes detection worse fails the tests. The full bench is tests/bench. */
class AnalysisBenchSlice : public juce::UnitTest
{
public:
    AnalysisBenchSlice() : juce::UnitTest ("Analysis bench slice", "FluidoDJ") {}

    void runTest() override
    {
        beginTest ("Nine synthetic tracks, one per style, mixed chord progressions");
        double keyScore = 0.0;
        int keys = 0;
        const auto corpus = bench::makeCorpus (108);

        for (size_t i = 0; i < corpus.size(); i += 13) // 13: every style, mixed progressions
        {
            const auto& spec = corpus[i];
            const auto audio = bench::render (spec, 44100.0);
            const auto tempo = TrackAnalyzer::detectTempo (audio.data(), (int) audio.size(), 44100.0);
            const auto key = TrackAnalyzer::estimateKey (audio.data(), (int) audio.size(), 44100.0).key;

            int tonic = -1;
            for (int pc = 0; pc < 12; ++pc)
                if (MusicalKey::fromPitchClass (pc, key.major) == key)
                    tonic = pc;
            keyScore += bench::keyScore (spec.tonic, spec.major, tonic, key.major);
            ++keys;

            logMessage (bench::styleName (spec.style) + ": " + juce::String (spec.bpm) + " BPM -> " + juce::String (tempo.bpm, 3)
                        + ", key " + MusicalKey::fromPitchClass (spec.tonic, spec.major).toString (KeyNotation::musical)
                        + " -> " + key.toString (KeyNotation::musical));

            if (spec.style == bench::Style::ambient)
                continue;

            // Within 0.1 BPM, at the tempo or (hip-hop) its double.
            const auto near = [&] (double f) { return std::abs (tempo.bpm - spec.bpm * f) <= 0.1; };
            expect (near (1.0) || near (2.0) || near (0.5), bench::styleName (spec.style) + " tempo");
        }

        beginTest ("With the genre known, every hip-hop track at its own tempo");
        for (const auto& spec : corpus)
        {
            if (spec.style != bench::Style::hipHop)
                continue;

            const auto audio = bench::render (spec, 44100.0);
            const auto tempo = TrackAnalyzer::detectTempo (audio.data(), (int) audio.size(), 44100.0,
                                                           styles::tempoRanges ("Hip-Hop"));
            expectWithinAbsoluteError (tempo.bpm, spec.bpm, 0.1, "hip-hop at " + juce::String (spec.bpm));
        }

        // A floor just under today's result on these tracks (MIREX score 0.71 on the
        // whole bench): it catches a change that makes key detection worse.
        logMessage ("MIREX key score " + juce::String (keyScore / keys, 3));
        expectGreaterOrEqual (keyScore / keys, 0.6, "MIREX key score");
    }
};

static AnalysisBenchSlice analysisBenchSlice;

} // namespace bati
