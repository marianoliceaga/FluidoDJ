// A deck that is playing never takes a new track: AudioEngine::loadTrack refuses it,
// reports it through onLoadRefused, and a track decoded while the deck started
// playing is dropped. A paused deck loads as before.

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_events/juce_events.h>

#include "app/Settings.h"
#include "audio/AudioEngine.h"

namespace bati
{

class LoadGuardTests : public juce::UnitTest
{
public:
    LoadGuardTests() : juce::UnitTest ("Load guard", "FluidoDJ") {}

    void runTest() override
    {
        const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("fluidodj-load-guard");
        dir.deleteRecursively();
        dir.createDirectory();
        const auto first  = writeTone (dir.getChildFile ("first.wav"), 2.0);
        const auto second = writeTone (dir.getChildFile ("second.wav"), 3.0);

        Settings settings;
        AudioEngine engine (settings);
        auto& deck = engine.getDeck (0);

        std::vector<int> refused;
        engine.onLoadRefused = [&refused] (int d) { refused.push_back (d); };

        const auto waitForLoad = [&deck]
        {
            for (int i = 0; i < 200 && deck.isLoading(); ++i)
                juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
            juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
        };

        beginTest ("A paused deck loads");
        expect (engine.canLoadOnto (0));
        expect (engine.loadTrack (0, first));
        waitForLoad();
        expect (deck.hasTrack() && deck.getTrack()->file == first);
        expect (refused.empty());

        beginTest ("A playing deck refuses a new track");
        deck.setPlaying (true);
        expect (! engine.canLoadOnto (0));
        expect (! engine.loadTrack (0, second), "loadTrack returns false");
        expect (! deck.isLoading(), "no load started");
        expect (deck.isPlaying(), "keeps playing");
        expect (deck.getTrack()->file == first, "keeps its track");
        expectEquals ((int) refused.size(), 1);
        expectEquals (refused.empty() ? -1 : refused.front(), 0);

        beginTest ("The other deck still loads");
        expect (engine.canLoadOnto (1));
        expect (engine.loadTrack (1, second));
        for (int i = 0; i < 200 && engine.getDeck (1).isLoading(); ++i)
            juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
        expect (engine.getDeck (1).hasTrack() && engine.getDeck (1).getTrack()->file == second);

        beginTest ("After pausing, the deck loads again");
        deck.setPlaying (false);
        expect (engine.loadTrack (0, second));
        waitForLoad();
        expect (deck.getTrack()->file == second);

        beginTest ("A track decoded while the deck started playing is dropped");
        refused.clear();
        expect (engine.loadTrack (0, first));
        deck.setPlaying (true); // play pressed on the old track during the decode
        waitForLoad();
        expect (! deck.isLoading());
        expect (deck.isPlaying(), "keeps playing");
        expect (deck.getTrack()->file == second, "keeps the track it plays");
        expectEquals ((int) refused.size(), 1);

        beginTest ("A missing or undecodable file is reported, and the deck keeps its track");
        deck.setPlaying (false);
        std::vector<juce::File> failed;
        engine.onLoadFailed = [&failed] (int, const juce::File& f) { failed.push_back (f); };

        const auto missing = dir.getChildFile ("missing.mp3");
        expect (! engine.loadTrack (0, missing));
        expectEquals ((int) failed.size(), 1);

        const auto broken = dir.getChildFile ("broken.mp3");
        broken.replaceWithText ("not audio at all");
        expect (engine.loadTrack (0, broken), "a supported type starts loading");
        waitForLoad();
        expectEquals ((int) failed.size(), 2);
        expect (failed.size() == 2 && failed[1] == broken);
        expect (! deck.isLoading());
        expect (deck.getTrack()->file == second, "keeps its track");

        engine.onLoadFailed = nullptr;
        engine.onLoadRefused = nullptr;
        dir.deleteRecursively();
    }

private:
    static juce::File writeTone (const juce::File& file, double seconds)
    {
        constexpr double rate = 44100.0;
        const auto n = (int) (seconds * rate);
        juce::AudioBuffer<float> audio (2, n);

        for (int i = 0; i < n; ++i)
            for (int c = 0; c < 2; ++c)
                audio.setSample (c, i, 0.3f * (float) std::sin (juce::MathConstants<double>::twoPi * 440.0 * i / rate));

        file.deleteFile();
        std::unique_ptr<juce::OutputStream> stream (new juce::FileOutputStream (file));
        juce::WavAudioFormat wav;
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (rate)
                                                                                   .withNumChannels (2)
                                                                                   .withBitsPerSample (16));
        if (writer != nullptr)
            writer->writeFromAudioSampleBuffer (audio, 0, n);
        return file;
    }
};

static LoadGuardTests loadGuardTests;

} // namespace bati
