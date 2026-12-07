#include "audio/TrackRepair.h"

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <mfapi.h>
 #include <mfidl.h>
 #include <mfreadwrite.h>
 #include <mferror.h>
 #if JUCE_MSVC
  #pragma comment (lib, "mfplat.lib")
  #pragma comment (lib, "mfreadwrite.lib")
  #pragma comment (lib, "mfuuid.lib")
 #endif
#endif

#include <optional>

namespace bati::TrackRepair
{

namespace
{
    juce::CriticalSection folderLock;
    juce::File folderOverride;

    constexpr double maxSeconds = 60.0 * 60.0; // longer files are cut at an hour
    constexpr int minFrames = 10;

    //== Decoded audio ============================================================
    struct Decoded
    {
        juce::AudioBuffer<float> audio; // stereo
        double sampleRate = 0.0;
        int length = 0;
    };

    /** At least a second of audio that isn't silence. */
    bool isUsable (const Decoded& d)
    {
        if (d.sampleRate <= 0.0 || d.length < (int) d.sampleRate)
            return false;

        return d.audio.getMagnitude (0, d.length) > 1.0e-4f || d.audio.getMagnitude (1, d.length) > 1.0e-4f;
    }

    /** Drops the exact zeros a reader pads after the real end (a cut file). */
    void trimTrailingZeros (Decoded& d)
    {
        const auto* l = d.audio.getReadPointer (0);
        const auto* r = d.audio.getReadPointer (1);
        while (d.length > 0 && juce::exactlyEqual (l[d.length - 1], 0.0f) && juce::exactlyEqual (r[d.length - 1], 0.0f))
            --d.length;
    }

    std::optional<Decoded> decodeReader (juce::AudioFormatReader& reader, const std::atomic<bool>* cancel)
    {
        if (reader.sampleRate <= 0.0 || reader.lengthInSamples <= 0)
            return std::nullopt;

        Decoded d;
        d.sampleRate = reader.sampleRate;
        const auto length = (int) juce::jmin ((juce::int64) reader.lengthInSamples, (juce::int64) (reader.sampleRate * maxSeconds));
        d.audio.setSize (2, length);
        d.audio.clear();

        constexpr int block = 65536;
        int done = 0;

        while (done < length)
        {
            if (cancel != nullptr && cancel->load())
                return std::nullopt;

            const auto n = juce::jmin (block, length - done);
            if (! reader.read (&d.audio, done, n, done, true, true))
                break; // keep what was read before the damage

            done += n;
        }

        d.length = done;
        trimTrailingZeros (d);
        return d;
    }

    //== 1. Every format, by content =============================================
    std::optional<Decoded> decodeByContent (juce::AudioFormatManager& formats, const juce::MemoryBlock& data,
                                            const std::atomic<bool>* cancel)
    {
        for (int i = 0; i < formats.getNumKnownFormats(); ++i)
        {
            auto* format = formats.getKnownFormat (i);
            std::unique_ptr<juce::AudioFormatReader> reader (
                format->createReaderFor (new juce::MemoryInputStream (data, false), true));

            if (reader == nullptr)
                continue;

            if (auto d = decodeReader (*reader, cancel); d && isUsable (*d))
                return d;
        }

        return std::nullopt;
    }

    //== 2. The system's decoder (Windows Media Foundation) ======================
   #if JUCE_WINDOWS
    template <typename T>
    struct Com
    {
        T* p = nullptr;
        ~Com() { if (p != nullptr) p->Release(); }
        T** operator&() { return &p; }
        T* operator->() const { return p; }
    };

    std::optional<Decoded> decodeWithSystem (const juce::File& file, const std::atomic<bool>* cancel)
    {
        const auto com = CoInitializeEx (nullptr, COINIT_MULTITHREADED);
        const auto comOwned = SUCCEEDED (com);
        const juce::ScopeGuard comGuard { [comOwned] { if (comOwned) CoUninitialize(); } };

        if (FAILED (MFStartup (MF_VERSION, MFSTARTUP_LITE)))
            return std::nullopt;

        const juce::ScopeGuard mfGuard { [] { MFShutdown(); } };

        Com<IMFSourceReader> reader;
        if (FAILED (MFCreateSourceReaderFromURL (file.getFullPathName().toWideCharPointer(), nullptr, &reader)))
            return std::nullopt;

        const auto stream = (DWORD) MF_SOURCE_READER_FIRST_AUDIO_STREAM;
        reader->SetStreamSelection ((DWORD) MF_SOURCE_READER_ALL_STREAMS, FALSE);
        reader->SetStreamSelection (stream, TRUE);

        Com<IMFMediaType> wanted;
        if (FAILED (MFCreateMediaType (&wanted)))
            return std::nullopt;

        wanted->SetGUID (MF_MT_MAJOR_TYPE, MFMediaType_Audio);
        wanted->SetGUID (MF_MT_SUBTYPE, MFAudioFormat_Float);

        if (FAILED (reader->SetCurrentMediaType (stream, nullptr, wanted.p)))
            return std::nullopt;

        Com<IMFMediaType> actual;
        if (FAILED (reader->GetCurrentMediaType (stream, &actual)))
            return std::nullopt;

        const auto channels = (int) MFGetAttributeUINT32 (actual.p, MF_MT_AUDIO_NUM_CHANNELS, 0);
        const auto rate = (double) MFGetAttributeUINT32 (actual.p, MF_MT_AUDIO_SAMPLES_PER_SECOND, 0);

        if (channels <= 0 || rate <= 0.0)
            return std::nullopt;

        std::vector<float> left, right;
        const auto maxLength = (size_t) (rate * maxSeconds);

        while (left.size() < maxLength)
        {
            if (cancel != nullptr && cancel->load())
                return std::nullopt;

            DWORD flags = 0;
            Com<IMFSample> sample;

            if (FAILED (reader->ReadSample (stream, 0, nullptr, &flags, nullptr, &sample)))
                break; // damaged from here on: keep what came before

            if ((flags & MF_SOURCE_READERF_ENDOFSTREAM) != 0)
                break;

            if (sample.p == nullptr)
                continue;

            Com<IMFMediaBuffer> buffer;
            if (FAILED (sample->ConvertToContiguousBuffer (&buffer)))
                break;

            BYTE* bytes = nullptr;
            DWORD size = 0;
            if (FAILED (buffer->Lock (&bytes, nullptr, &size)))
                break;

            const auto* samples = reinterpret_cast<const float*> (bytes);
            const auto frames = (size_t) size / (sizeof (float) * (size_t) channels);

            for (size_t f = 0; f < frames; ++f)
            {
                left.push_back (samples[f * (size_t) channels]);
                right.push_back (samples[f * (size_t) channels + (channels > 1 ? 1 : 0)]);
            }

            buffer->Unlock();
        }

        Decoded d;
        d.sampleRate = rate;
        d.length = (int) juce::jmin (left.size(), maxLength);
        d.audio.setSize (2, juce::jmax (1, d.length));
        d.audio.clear();
        if (d.length > 0)
        {
            d.audio.copyFrom (0, 0, left.data(), d.length);
            d.audio.copyFrom (1, 0, right.data(), d.length);
        }
        trimTrailingZeros (d);
        return d;
    }
   #endif

    //== 3. MP3 frames ============================================================
    struct Mp3Header
    {
        int versionBits = 0; // 3 = MPEG-1, 2 = MPEG-2, 0 = MPEG-2.5
        int sampleRate = 0;
        int frameBytes = 0;
        int channelMode = 0; // 3 = mono

        bool sameStream (const Mp3Header& o) const { return versionBits == o.versionBits && sampleRate == o.sampleRate; }
    };

    std::optional<Mp3Header> parseHeader (const juce::uint8* p)
    {
        if (p[0] != 0xff || (p[1] & 0xe0) != 0xe0)
            return std::nullopt;

        const auto versionBits = (p[1] >> 3) & 3;
        const auto layerBits   = (p[1] >> 1) & 3;
        const auto bitrateIdx  = p[2] >> 4;
        const auto rateIdx     = (p[2] >> 2) & 3;

        if (versionBits == 1 || layerBits != 1 || bitrateIdx == 0 || bitrateIdx == 15 || rateIdx == 3 || (p[3] & 3) == 2)
            return std::nullopt; // reserved values, or not Layer III

        static constexpr int mpeg1Rates[] { 0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320 };
        static constexpr int mpeg2Rates[] { 0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160 };
        static constexpr int sampleRates[] { 44100, 48000, 32000 };

        const auto mpeg1 = versionBits == 3;
        Mp3Header h;
        h.versionBits = versionBits;
        h.sampleRate  = sampleRates[rateIdx] / (mpeg1 ? 1 : versionBits == 2 ? 2 : 4);
        h.channelMode = p[3] >> 6;
        const auto kbps = mpeg1 ? mpeg1Rates[bitrateIdx] : mpeg2Rates[bitrateIdx];
        h.frameBytes = (mpeg1 ? 144 : 72) * kbps * 1000 / h.sampleRate + ((p[2] >> 1) & 1);
        return h;
    }

    /** A Xing/Info/VBRI frame carries counts for the whole old file: not audio. */
    bool isVbrHeaderFrame (const juce::uint8* frame, const Mp3Header& h)
    {
        const auto mono = h.channelMode == 3;
        const auto sideInfo = h.versionBits == 3 ? (mono ? 17 : 32) : (mono ? 9 : 17);
        const auto at = [&] (int offset, const char* tag)
        {
            return offset + 4 <= h.frameBytes && std::memcmp (frame + offset, tag, 4) == 0;
        };
        return at (4 + sideInfo, "Xing") || at (4 + sideInfo, "Info") || at (36, "VBRI");
    }

    size_t skipId3v2 (const juce::uint8* p, size_t size)
    {
        if (size < 10 || std::memcmp (p, "ID3", 3) != 0)
            return 0;

        if ((p[6] | p[7] | p[8] | p[9]) & 0x80)
            return 0; // not a valid synchsafe size: scan instead

        const auto tagSize = (size_t) ((p[6] << 21) | (p[7] << 14) | (p[8] << 7) | p[9]) + 10 + ((p[5] & 0x10) ? 10 : 0);
        return tagSize < size ? tagSize : 0;
    }
}

//==============================================================================
juce::File getFolder()
{
    const juce::ScopedLock sl (folderLock);
    if (folderOverride != juce::File())
        return folderOverride;

    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
               .getChildFile ("FluidoDJ").getChildFile ("Reparados");
}

void setFolder (const juce::File& folder)
{
    const juce::ScopedLock sl (folderLock);
    folderOverride = folder;
}

static juce::File copyFor (const juce::File& original)
{
    // Windows paths don't depend on case.
    const auto key = original.getFullPathName().toLowerCase() + "|" + juce::String (original.getSize()) + "|"
                   + juce::String (original.getLastModificationTime().toMilliseconds());
    const auto stem = juce::File::createLegalFileName (original.getFileNameWithoutExtension()).substring (0, 60);
    return getFolder().getChildFile (stem + "-" + juce::String::toHexString (key.hashCode64()) + ".flac");
}

juce::File findCopy (const juce::File& original)
{
    if (! original.existsAsFile())
        return {};

    const auto copy = copyFor (original);
    return copy.existsAsFile() ? copy : juce::File();
}

std::unique_ptr<juce::AudioFormatReader> openReader (juce::AudioFormatManager& formats, const juce::File& file)
{
    if (const auto copy = findCopy (file); copy != juce::File())
        if (std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (copy)); reader != nullptr)
            return reader;

    return std::unique_ptr<juce::AudioFormatReader> (formats.createReaderFor (file));
}

juce::MemoryBlock extractMp3Frames (const void* data, size_t size)
{
    const auto* p = static_cast<const juce::uint8*> (data);
    juce::MemoryBlock out;
    std::optional<Mp3Header> locked;
    int frames = 0;

    const auto headerAt = [&] (size_t pos) -> std::optional<Mp3Header>
    {
        if (pos + 4 > size)
            return std::nullopt;
        auto h = parseHeader (p + pos);
        if (h && locked && ! h->sameStream (*locked))
            return std::nullopt;
        return h;
    };

    for (size_t pos = skipId3v2 (p, size); pos + 4 <= size;)
    {
        const auto h = headerAt (pos);
        if (! h || pos + (size_t) h->frameBytes > size)
        {
            ++pos;
            continue;
        }

        const auto next = pos + (size_t) h->frameBytes;

        if (! locked)
        {
            // The stream starts where three frames follow each other.
            const auto second = headerAt (next);
            const auto third = second && second->sameStream (*h) ? headerAt (next + (size_t) second->frameBytes) : std::nullopt;

            if (! third || ! third->sameStream (*h))
            {
                ++pos;
                continue;
            }

            locked = h;
        }
        else if (next != size && ! headerAt (next))
        {
            // Not followed by a frame: damaged, or a false sync inside junk.
            ++pos;
            continue;
        }

        if (! isVbrHeaderFrame (p + pos, *h))
        {
            out.append (p + pos, (size_t) h->frameBytes);
            ++frames;
        }

        pos = next;
    }

    if (frames < minFrames)
        out.reset();

    return out;
}

Result repair (juce::AudioFormatManager& formats, const juce::File& original, const std::atomic<bool>* cancel)
{
    Result result;
    juce::MemoryBlock data;

    if (! original.existsAsFile() || original.getSize() > (juce::int64) 1 << 30 || ! original.loadFileAsData (data))
        return result;

    std::optional<Decoded> decoded;

    decoded = decodeByContent (formats, data, cancel);
    if (decoded)
        result.method = "format";

   #if JUCE_WINDOWS
    if (! decoded)
    {
        decoded = decodeWithSystem (original, cancel);
        if (decoded && isUsable (*decoded))
            result.method = "system";
        else
            decoded.reset();
    }
   #endif

   #if JUCE_USE_MP3AUDIOFORMAT
    if (! decoded)
    {
        if (const auto frames = extractMp3Frames (data.getData(), data.getSize()); frames.getSize() > 0)
        {
            juce::MP3AudioFormat mp3;
            std::unique_ptr<juce::AudioFormatReader> reader (mp3.createReaderFor (new juce::MemoryInputStream (frames, false), true));

            if (reader != nullptr)
            {
                decoded = decodeReader (*reader, cancel);
                if (decoded && isUsable (*decoded))
                    result.method = "frames";
                else
                    decoded.reset();
            }
        }
    }
   #endif

    if (! decoded || (cancel != nullptr && cancel->load()))
        return result;

    const auto copy = copyFor (original);
    copy.getParentDirectory().createDirectory();
    const auto part = copy.withFileExtension (".part");
    part.deleteFile();

    {
        std::unique_ptr<juce::OutputStream> stream (new juce::FileOutputStream (part));
        juce::FlacAudioFormat flac;
        auto writer = flac.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (decoded->sampleRate)
                                                                                    .withNumChannels (2)
                                                                                    .withBitsPerSample (24));
        if (writer == nullptr || ! writer->writeFromAudioSampleBuffer (decoded->audio, 0, decoded->length))
        {
            writer.reset();
            part.deleteFile();
            return result;
        }
    }

    if (! part.moveFileTo (copy))
    {
        part.deleteFile();
        return result;
    }

    result.ok = true;
    result.copy = copy;
    return result;
}

} // namespace bati::TrackRepair
