#pragma once

#include <juce_audio_formats/juce_audio_formats.h>

#include <array>
#include <atomic>

namespace bati
{

/** Eight one-shot sounds played over the mix (the controllers' SAMPLER pads).

    A pad plays its sound from the start; pressing it again while it plays starts it
    over. The sounds go to the master after the master volume's input, at the
    sampler's own level. Each slot holds a built-in sound until the user picks a file.
*/
class Sampler
{
public:
    static constexpr int numSlots = 8;

    /** Longest file a slot takes (longer files are cut). */
    static constexpr double maxSeconds = 30.0;

    struct Sound : public juce::ReferenceCountedObject
    {
        using Ptr = juce::ReferenceCountedObjectPtr<Sound>;

        juce::AudioBuffer<float> audio; // stereo
        double sampleRate = 44100.0;
        juce::String name;
        juce::File file;                // empty for a built-in sound
    };

    Sampler();

    /** Audio thread setup. */
    void prepare (double sampleRate);

    /** Message thread. A null sound empties the slot. */
    void setSound (int slot, Sound::Ptr);
    Sound::Ptr getSound (int slot) const;

    /** Any thread: plays the slot from the start (again if it is playing). */
    void trigger (int slot);
    void stop (int slot);
    bool isPlaying (int slot) const;

    /** Sampler level, 0..1 (fader law of the channel faders). */
    std::atomic<float> volume { 0.8f };

    /** Audio thread: adds the playing sounds to the buffers. */
    void render (float* left, float* right, int numSamples) noexcept;

    /** The built-in sound of a slot: air horn, siren, laser, riser, impact, clap, kick, snare roll. */
    static Sound::Ptr makeBuiltIn (int slot);
    static juce::String getBuiltInName (int slot);

    /** Reads a file (any thread); null if it cannot be read. */
    static Sound::Ptr load (juce::AudioFormatManager&, const juce::File&);

private:
    struct Voice
    {
        std::atomic<int> requests { 0 }; // triggers not yet seen by the audio thread
        std::atomic<bool> stopRequested { false };
        std::atomic<bool> playing { false };
        double position = 0.0;           // audio thread, in the sound's samples
        int seen = 0;
    };

    std::array<Sound::Ptr, numSlots> sounds;
    mutable juce::SpinLock soundLock;
    std::array<Voice, numSlots> voices;
    double outputRate = 44100.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Sampler)
};

} // namespace bati
