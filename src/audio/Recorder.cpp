#include "audio/Recorder.h"

#include <lame.h>

namespace bati
{

struct Recorder::Encoder
{
    virtual ~Encoder() = default;
    virtual bool write (const float* left, const float* right, int numSamples) = 0;
    virtual void finish() = 0;
};

namespace
{
    struct WavEncoder : Recorder::Encoder
    {
        std::unique_ptr<juce::AudioFormatWriter> writer;

        bool write (const float* left, const float* right, int numSamples) override
        {
            const float* channels[] { left, right };
            return writer->writeFromFloatArrays (channels, 2, numSamples);
        }

        void finish() override { writer.reset(); }
    };

    struct Mp3Encoder : Recorder::Encoder
    {
        lame_global_flags* lame = nullptr;
        std::unique_ptr<juce::FileOutputStream> stream;
        juce::HeapBlock<unsigned char> buffer;
        int bufferSize = 0;

        ~Mp3Encoder() override
        {
            if (lame != nullptr)
                lame_close (lame);
        }

        bool write (const float* left, const float* right, int numSamples) override
        {
            const auto needed = (int) (1.25 * numSamples) + 7200;
            if (needed > bufferSize)
            {
                buffer.realloc ((size_t) needed);
                bufferSize = needed;
            }

            const auto bytes = lame_encode_buffer_ieee_float (lame, left, right, numSamples, buffer.get(), bufferSize);
            return bytes >= 0 && stream->write (buffer.get(), (size_t) bytes);
        }

        void finish() override
        {
            if (bufferSize < 7200)
            {
                buffer.realloc (7200);
                bufferSize = 7200;
            }

            const auto bytes = lame_encode_flush (lame, buffer.get(), bufferSize);
            if (bytes > 0)
                stream->write (buffer.get(), (size_t) bytes);

            stream->flush();
            stream.reset();
        }
    };
}

Recorder::Recorder() : juce::Thread ("Recorder") {}

Recorder::~Recorder()
{
    stop();
}

bool Recorder::start (const juce::File& target, Format format, double sampleRate)
{
    stop();

    target.getParentDirectory().createDirectory();
    target.deleteFile();

    auto stream = std::make_unique<juce::FileOutputStream> (target);
    if (stream->failedToOpen())
        return false;

    if (format == Format::wav)
    {
        auto wav = std::make_unique<WavEncoder>();
        juce::WavAudioFormat wavFormat;
        std::unique_ptr<juce::OutputStream> out (std::move (stream));
        wav->writer = wavFormat.createWriterFor (out, juce::AudioFormatWriterOptions{}
                                                          .withSampleRate (sampleRate)
                                                          .withNumChannels (2)
                                                          .withBitsPerSample (24));
        if (wav->writer == nullptr)
            return false;

        encoder = std::move (wav);
    }
    else
    {
        auto mp3 = std::make_unique<Mp3Encoder>();
        mp3->lame = lame_init();
        if (mp3->lame == nullptr)
            return false;

        lame_set_in_samplerate (mp3->lame, juce::roundToInt (sampleRate));
        lame_set_out_samplerate (mp3->lame, sampleRate > 48000.0 ? 48000 : juce::roundToInt (sampleRate));
        lame_set_num_channels (mp3->lame, 2);
        lame_set_mode (mp3->lame, JOINT_STEREO);
        lame_set_brate (mp3->lame, 320);
        lame_set_VBR (mp3->lame, vbr_off);
        lame_set_quality (mp3->lame, 2);
        lame_set_write_id3tag_automatic (mp3->lame, 0);

        if (lame_init_params (mp3->lame) < 0)
            return false;

        mp3->stream = std::move (stream);
        encoder = std::move (mp3);
    }

    file = target;
    rate = sampleRate;

    const auto fifoSize = (int) (sampleRate * 10.0);
    fifoBuffer.setSize (2, fifoSize);
    chunk.setSize (2, 8192);
    fifo.setTotalSize (fifoSize);
    fifo.reset();
    samplesWritten = 0;
    dropped = 0;

    recording = true;
    startThread();
    return true;
}

void Recorder::stop()
{
    if (! recording.exchange (false) && ! isThreadRunning())
        return;

    stopThread (10000);
    drain();

    if (encoder != nullptr)
    {
        encoder->finish();
        encoder.reset();
    }
}

void Recorder::push (const float* left, const float* right, int numSamples) noexcept
{
    if (! recording.load())
        return;

    const auto scope = fifo.write (numSamples);

    if (scope.blockSize1 + scope.blockSize2 < numSamples)
        ++dropped;

    if (scope.blockSize1 > 0)
    {
        fifoBuffer.copyFrom (0, scope.startIndex1, left, scope.blockSize1);
        fifoBuffer.copyFrom (1, scope.startIndex1, right, scope.blockSize1);
    }

    if (scope.blockSize2 > 0)
    {
        fifoBuffer.copyFrom (0, scope.startIndex2, left + scope.blockSize1, scope.blockSize2);
        fifoBuffer.copyFrom (1, scope.startIndex2, right + scope.blockSize1, scope.blockSize2);
    }
}

void Recorder::drain()
{
    if (encoder == nullptr)
        return;

    while (fifo.getNumReady() > 0)
    {
        const auto scope = fifo.read (juce::jmin (fifo.getNumReady(), chunk.getNumSamples()));

        const auto writeRange = [&] (int start, int size)
        {
            if (size > 0)
            {
                encoder->write (fifoBuffer.getReadPointer (0, start), fifoBuffer.getReadPointer (1, start), size);
                samplesWritten += size;
            }
        };

        writeRange (scope.startIndex1, scope.blockSize1);
        writeRange (scope.startIndex2, scope.blockSize2);
    }
}

void Recorder::run()
{
    while (! threadShouldExit())
    {
        drain();
        wait (50);
    }
}

} // namespace bati
