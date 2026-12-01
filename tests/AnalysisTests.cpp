#include <juce_core/juce_core.h>

#include "analysis/TrackAnalyzer.h"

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
