// Repairing files that can't be decoded (TrackRepair) and the engine running it after
// a failed load: the copy goes to its own folder, the original is never changed, and
// the next load of the original plays the copy.

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_events/juce_events.h>

#include "app/Settings.h"
#include "audio/AudioEngine.h"
#include "audio/TrackRepair.h"

#include <lame.h>

namespace bati
{

namespace
{
    constexpr double rate = 44100.0;

    juce::AudioBuffer<float> tone (double seconds)
    {
        const auto n = (int) (seconds * rate);
        juce::AudioBuffer<float> audio (2, n);
        for (int i = 0; i < n; ++i)
            for (int c = 0; c < 2; ++c)
                audio.setSample (c, i, 0.3f * (float) std::sin (juce::MathConstants<double>::twoPi * 440.0 * i / rate));
        return audio;
    }

    juce::MemoryBlock encodeMp3 (const juce::AudioBuffer<float>& audio)
    {
        auto* lame = lame_init();
        lame_set_in_samplerate (lame, (int) rate);
        lame_set_num_channels (lame, 2);
        lame_set_brate (lame, 192);
        lame_set_VBR (lame, vbr_off);
        lame_set_bWriteVbrTag (lame, 1); // an "Info" frame first, as most encoders write
        lame_set_write_id3tag_automatic (lame, 0);
        lame_init_params (lame);

        juce::MemoryBlock out;
        std::vector<unsigned char> buffer ((size_t) audio.getNumSamples() * 2 + 7200);
        auto bytes = lame_encode_buffer_ieee_float (lame, audio.getReadPointer (0), audio.getReadPointer (1),
                                                    audio.getNumSamples(), buffer.data(), (int) buffer.size());
        out.append (buffer.data(), (size_t) bytes);
        bytes = lame_encode_flush (lame, buffer.data(), (int) buffer.size());
        out.append (buffer.data(), (size_t) bytes);
        lame_close (lame);
        return out;
    }

    juce::MemoryBlock junk (size_t size, int seed)
    {
        juce::Random random (seed);
        juce::MemoryBlock block (size);
        for (size_t i = 0; i < size; ++i)
            static_cast<juce::uint8*> (block.getData())[i] = (juce::uint8) random.nextInt (256);
        return block;
    }

    double secondsIn (juce::AudioFormatManager& formats, const juce::File& file)
    {
        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
        return reader != nullptr ? (double) reader->lengthInSamples / reader->sampleRate : 0.0;
    }
}

class TrackRepairTests : public juce::UnitTest
{
public:
    TrackRepairTests() : juce::UnitTest ("Track repair", "FluidoDJ") {}

    void runTest() override
    {
        const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("fluidodj-repair");
        dir.deleteRecursively();
        dir.createDirectory();
        const auto repaired = dir.getChildFile ("Reparados");
        TrackRepair::setFolder (repaired);

        juce::AudioFormatManager formats;
        formats.registerBasicFormats();

        const auto mp3 = encodeMp3 (tone (10.0));

        beginTest ("MP3 frames: tags, junk and damage are skipped");
        {
            juce::MemoryBlock damaged;
            // An ID3v2 header whose size is wrong, then junk.
            const char id3[] { 'I', 'D', '3', 3, 0, 0, 0x7f, 0x7f, 0x7f, 0x7f };
            damaged.append (id3, sizeof (id3));
            damaged.append (junk (300000, 1).getData(), 300000);
            // The first half, junk in the middle, the second half cut short.
            const auto half = mp3.getSize() / 2;
            damaged.append (mp3.getData(), half);
            damaged.append (junk (5000, 2).getData(), 5000);
            damaged.append (static_cast<const char*> (mp3.getData()) + half, mp3.getSize() - half - 777);

            const auto frames = TrackRepair::extractMp3Frames (damaged.getData(), damaged.getSize());
            expectGreaterThan ((int) frames.getSize(), (int) (mp3.getSize() * 9 / 10));
            expectLessOrEqual ((int) frames.getSize(), (int) mp3.getSize());

            const auto file = dir.getChildFile ("damaged.mp3");
            file.replaceWithData (damaged.getData(), damaged.getSize());

            std::unique_ptr<juce::AudioFormatReader> direct (formats.createReaderFor (file));
            logMessage ("decoder opens the damaged file directly: " + juce::String (direct != nullptr ? "yes" : "no"));
            direct.reset();

            const auto result = TrackRepair::repair (formats, file);
            logMessage ("repaired by: " + result.method);
            expect (result.ok, "repaired");
            expect (result.copy.isAChildOf (repaired), "copy in the repaired folder");
            expect (result.copy.hasFileExtension (".flac"));
            expectWithinAbsoluteError (secondsIn (formats, result.copy), 10.0, 0.5);
            expect (TrackRepair::findCopy (file) == result.copy, "found again");

            juce::MemoryBlock now;
            file.loadFileAsData (now);
            expect (now == damaged, "the original is not changed");

            // A changed original no longer uses the old copy.
            file.appendData ("x", 1);
            expect (TrackRepair::findCopy (file) == juce::File());
        }

        beginTest ("Plain junk has nothing to rescue");
        {
            const auto block = junk (200000, 3);
            expect (TrackRepair::extractMp3Frames (block.getData(), block.getSize()).isEmpty());

            const auto file = dir.getChildFile ("junk.mp3");
            file.replaceWithData (block.getData(), block.getSize());
            expect (! TrackRepair::repair (formats, file).ok);
        }

        beginTest ("The engine repairs after a failed load, then loads the copy");
        {
            // A WAV named .mp3: the decks open .mp3 with the MP3 decoder only.
            const auto wav = dir.getChildFile ("really-a-wav.mp3");
            {
                std::unique_ptr<juce::OutputStream> stream (new juce::FileOutputStream (wav));
                juce::WavAudioFormat format;
                auto writer = format.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (rate)
                                                                                         .withNumChannels (2)
                                                                                         .withBitsPerSample (16));
                const auto audio = tone (5.0);
                writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples());
            }

            Settings settings;
            AudioEngine engine (settings);
            auto& deck = engine.getDeck (0);
            const auto pump = [] { juce::MessageManager::getInstance()->runDispatchLoopUntil (20); };

            int failures = 0, finished = 0;
            bool repairedOk = false;
            engine.onLoadFailed = [&] (int, const juce::File&) { ++failures; };
            engine.onRepairFinished = [&] (const juce::File&, bool ok) { ++finished; repairedOk = ok; };

            expect (engine.loadTrack (0, wav));
            for (int i = 0; i < 300 && (deck.isLoading() || failures == 0); ++i)
                pump();

            expectEquals (failures, 1);
            expect (! deck.hasTrack());
            expect (engine.isRepairing (wav) || finished == 1, "repair started");

            for (int i = 0; i < 500 && finished == 0; ++i)
                pump();

            expectEquals (finished, 1);
            expect (repairedOk);
            expect (! engine.isRepairing (wav));

            expect (engine.loadTrack (0, wav));
            for (int i = 0; i < 300 && deck.isLoading(); ++i)
                pump();
            pump();

            expect (deck.hasTrack(), "the copy loads");
            expect (deck.hasTrack() && deck.getTrack()->file == wav, "the deck still names the original");
            expectWithinAbsoluteError (deck.getLengthSeconds(), 5.0, 0.1);
            expectEquals (failures, 1);

            engine.onLoadFailed = nullptr;
            engine.onRepairFinished = nullptr;
        }

        TrackRepair::setFolder ({});
        dir.deleteRecursively();
    }
};

static TrackRepairTests trackRepairTests;

} // namespace bati
