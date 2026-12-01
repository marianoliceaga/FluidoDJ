#include "i18n/Localisation.h"

#include <BinaryData.h>

namespace bati
{

namespace
{
    /** Returns the embedded translation file for a language, or empty for English. */
    juce::String translationFileFor (const juce::String& code)
    {
        if (code == "es")
            return juce::String::fromUTF8 (BinaryData::es_txt, BinaryData::es_txtSize);

        return {};
    }
}

const juce::Array<Localisation::Language>& Localisation::available()
{
    static const juce::Array<Language> languages = []
    {
        juce::Array<Language> list;
        list.add ({ "en", "English" });
        list.add ({ "es", juce::String (juce::CharPointer_UTF8 ("Espa\xc3\xb1ol")) });
        return list;
    }();
    return languages;
}

juce::String Localisation::resolve (const juce::String& selectionCode)
{
    auto code = selectionCode;

    if (code.isEmpty() || code == systemCode)
        code = juce::SystemStats::getUserLanguage().substring (0, 2).toLowerCase();

    for (const auto& language : available())
        if (language.code == code)
            return code;

    return "en";
}

void Localisation::setLanguage (const juce::String& selectionCode)
{
    selection = selectionCode.isEmpty() ? juce::String (systemCode) : selectionCode;
    effective = resolve (selection);

    const auto file = translationFileFor (effective);
    juce::LocalisedStrings::setCurrentMappings (file.isEmpty() ? nullptr
                                                               : new juce::LocalisedStrings (file, false));
    sendChangeMessage();
}

} // namespace bati
