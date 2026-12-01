#include "library/TagReader.h"

#include <fileref.h>
#include <tpropertymap.h>

namespace bati
{

namespace
{
    juce::String toJuce (const TagLib::String& s)
    {
        return juce::String::fromUTF8 (s.toCString (true)).trim();
    }

    /** First value of the first property found, e.g. "INITIALKEY" or "KEY". */
    juce::String firstValue (const TagLib::PropertyMap& properties, std::initializer_list<const char*> names)
    {
        for (const auto* name : names)
        {
            const auto it = properties.find (name);

            if (it != properties.end() && ! it->second.isEmpty())
                return toJuce (it->second.front());
        }

        return {};
    }

    /** The path as TagLib takes it: wide characters on Windows, UTF-8 elsewhere.
        It points into the string, which must outlive it. */
    auto toPath (const juce::String& path)
    {
       #if JUCE_WINDOWS
        return path.toWideCharPointer();
       #else
        return path.toRawUTF8();
       #endif
    }

    double parseBpm (juce::String text)
    {
        // Some tools write "128,00" or "128 BPM".
        text = text.replaceCharacter (',', '.').retainCharacters ("0123456789.");
        const auto bpm = text.getDoubleValue();
        return bpm >= 20.0 && bpm <= 400.0 ? bpm : 0.0;
    }
}

bool TagReader::writeTags (const juce::File& file, double bpm, const MusicalKey& key, const juce::String& genre)
{
    try
    {
        const auto path = file.getFullPathName();
        TagLib::FileRef ref (toPath (path), false);

        if (ref.isNull() || ref.file() == nullptr || ref.file()->readOnly())
            return false;

        auto properties = ref.properties();

        if (bpm > 0.0)
        {
            // Whole numbers are written without decimals, as most DJ software does.
            const auto rounded = std::round (bpm);
            const auto text = std::abs (bpm - rounded) < 0.005 ? juce::String ((int) rounded) : juce::String (bpm, 2);
            properties.replace ("BPM", TagLib::StringList (TagLib::String (text.toRawUTF8(), TagLib::String::UTF8)));
        }

        if (key.isValid())
            properties.replace ("INITIALKEY", TagLib::StringList (TagLib::String (key.toString (KeyNotation::musical).toRawUTF8(),
                                                                                   TagLib::String::UTF8)));

        if (genre.isNotEmpty())
            properties.replace ("GENRE", TagLib::StringList (TagLib::String (genre.toRawUTF8(), TagLib::String::UTF8)));

        ref.setProperties (properties);
        return ref.save();
    }
    catch (...)
    {
        return false;
    }
}

TrackInfo TagReader::read (const juce::File& file)
{
    TrackInfo info;
    info.file     = file;
    info.modified = file.getLastModificationTime().toMilliseconds();
    info.size     = file.getSize();

    try
    {
        const auto path = file.getFullPathName();
        TagLib::FileRef ref (toPath (path), true, TagLib::AudioProperties::Average);

        if (ref.isNull())
            return info;

        if (auto* tag = ref.tag())
        {
            info.artist = toJuce (tag->artist());
            info.title  = toJuce (tag->title());
        }

        const auto properties = ref.properties();
        info.bpm = parseBpm (firstValue (properties, { "BPM", "TEMPO" }));
        info.key = MusicalKey::parse (firstValue (properties, { "INITIALKEY", "KEY" }));
        info.genre = firstValue (properties, { "GENRE" });

        if (auto* audio = ref.audioProperties())
            info.duration = audio->lengthInMilliseconds() / 1000.0;
    }
    catch (...)
    {
        // A damaged file must not stop a library scan.
    }

    return info;
}

} // namespace bati
