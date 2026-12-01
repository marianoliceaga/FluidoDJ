#pragma once

#include <juce_events/juce_events.h>

namespace bati
{

/** Manages the active UI language.

    Source strings are written in English and wrapped in TRANS(). Every other
    language is a JUCE LocalisedStrings file embedded from resources/translations.
    Components that show text listen for changes and re-apply their labels, so the
    language can be switched while the app is running.
*/
class Localisation : public juce::ChangeBroadcaster
{
public:
    /** Selection code meaning "follow the operating system language". */
    static constexpr const char* systemCode = "system";

    struct Language
    {
        juce::String code;       // ISO 639-1, e.g. "en", "es"
        juce::String nativeName; // Name shown in the selector, never translated
    };

    /** Languages the application ships with. */
    static const juce::Array<Language>& available();

    /** Selects "system" or one of the codes in available(). */
    void setLanguage (const juce::String& selectionCode);

    /** The code passed to setLanguage(). */
    juce::String getSelection() const { return selection; }

    /** The language actually in use after resolving "system". */
    juce::String getEffectiveLanguage() const { return effective; }

private:
    static juce::String resolve (const juce::String& selectionCode);

    juce::String selection { systemCode };
    juce::String effective { "en" };
};

} // namespace bati
