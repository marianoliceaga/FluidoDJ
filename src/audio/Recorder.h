#pragma once

#include <juce_audio_formats/juce_audio_formats.h>

#include <atomic>

namespace bati
{

/** Records the master output to a WAV (24-bit) or MP3 (320 kbps, LAME) file.

    The audio thread only copies samples into a lock-free FIFO; a background thread
    encodes and writes them.
*/
class Recorder : private juce::Thread
{
public:
    enum class Format { wav, mp3 };

    Recorder();
    ~Recorder() override;

    /** Message thread. Returns false (and keeps not recording) if the file can't be created. */
    bool start (const juce::File&, Format, double sampleRate);
    void stop();

    bool isRecording() const { return recording.load(); }
    juce::File getFile() const { return file; }
    double getRecordedSeconds() const { return (double) samplesWritten.load() / juce::jmax (1.0, rate); }

    /** Audio thread. */
    void push (const float* left, const float* right, int numSamples) noexcept;

    static juce::String getExtension (Format f) { return f == Format::mp3 ? ".mp3" : ".wav"; }

    struct Encoder; // implementation detail (WAV or MP3)

private:

    void run() override;
    void drain();

    juce::AbstractFifo fifo { 1 };
    juce::AudioBuffer<float> fifoBuffer;
    juce::AudioBuffer<float> chunk;
    std::unique_ptr<Encoder> encoder;
    juce::File file;
    double rate = 44100.0;
    std::atomic<bool> recording { false };
    std::atomic<juce::int64> samplesWritten { 0 };
    std::atomic<int> dropped { 0 };
};

} // namespace bati

