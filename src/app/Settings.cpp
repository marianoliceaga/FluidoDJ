#include "app/Settings.h"

#include "i18n/Localisation.h"

namespace bati
{

namespace keys
{
    static constexpr const char* language    = "language";
    static constexpr const char* audioDevice = "audioDevice";
    static constexpr const char* masterPair  = "masterOutputPair";
    static constexpr const char* cuePair     = "cueOutputPair";
    static constexpr const char* window      = "windowState";
    static constexpr const char* keyMap      = "keyMap";
    static constexpr const char* remaining   = "showRemainingTime";
    static constexpr const char* notation    = "keyNotation";
    static constexpr const char* trialPlayed = "trialPlayedMs";
    static constexpr const char* trialNotice = "trialNotice";
    static constexpr const char* licenceKey  = "licenceKey";
    static constexpr const char* activation  = "licenceActivation";
}

juce::int64 Settings::getTrialPlayedMs() const
{
    return file().getValue (keys::trialPlayed).getLargeIntValue();
}

void Settings::setTrialPlayedMs (juce::int64 ms)
{
    file().setValue (keys::trialPlayed, juce::String (ms));
    file().saveIfNeeded();
}

int Settings::getTrialNotice() const
{
    return file().getIntValue (keys::trialNotice);
}

void Settings::setTrialNotice (int hours)
{
    file().setValue (keys::trialNotice, hours);
    file().saveIfNeeded();
}

juce::String Settings::getLicenceKey() const        { return file().getValue (keys::licenceKey); }
juce::String Settings::getLicenceActivation() const { return file().getValue (keys::activation); }

void Settings::setLicence (const juce::String& key, const juce::String& activationId)
{
    file().setValue (keys::licenceKey, key);
    file().setValue (keys::activation, activationId);
    file().saveIfNeeded();
}

KeyNotation Settings::getKeyNotation() const
{
    const auto value = file().getIntValue (keys::notation, (int) KeyNotation::openKey);
    return juce::isPositiveAndNotGreaterThan (value, (int) KeyNotation::musical) ? (KeyNotation) value
                                                                                  : KeyNotation::openKey;
}

void Settings::setKeyNotation (KeyNotation notation)
{
    file().setValue (keys::notation, (int) notation);
    file().saveIfNeeded();
    sendChangeMessage();
}

bool Settings::getShowPhrases() const { return file().getBoolValue ("showPhrases", true); }
bool Settings::getShowVocals() const  { return file().getBoolValue ("showVocals", true); }

void Settings::setShowPhrases (bool show)
{
    file().setValue ("showPhrases", show);
    sendChangeMessage();
}

void Settings::setShowVocals (bool show)
{
    file().setValue ("showVocals", show);
    sendChangeMessage();
}

Settings::LibraryTextSize Settings::getLibraryTextSize() const
{
    const auto value = file().getIntValue ("libraryTextSize", (int) LibraryTextSize::large);
    return juce::isPositiveAndNotGreaterThan (value, (int) LibraryTextSize::large) ? (LibraryTextSize) value
                                                                                    : LibraryTextSize::large;
}

void Settings::setLibraryTextSize (LibraryTextSize size)
{
    file().setValue ("libraryTextSize", (int) size);
    file().saveIfNeeded();
    sendChangeMessage();
}

juce::File Settings::getDataFolder()
{
    // %APPDATA%\FluidoDJ (~/.config/FluidoDJ in the Linux test builds): the folder the
    // settings file is in.
    auto folder = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory);

    folder = folder.getChildFile ("FluidoDJ");
    folder.createDirectory();
    return folder;
}

std::unique_ptr<juce::XmlElement> Settings::getKeyMap() const
{
    return file().getXmlValue (keys::keyMap);
}

void Settings::setKeyMap (const juce::XmlElement& xml)
{
    file().setValue (keys::keyMap, &xml);
    file().saveIfNeeded();
}

juce::File Settings::getRecordFolder() const
{
    const auto saved = file().getValue ("recordFolder");
    if (saved.isNotEmpty() && juce::File::isAbsolutePath (saved))
        return juce::File (saved);
    return juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("FluidoDJ");
}

void Settings::setRecordFolder (const juce::File& folder)
{
    file().setValue ("recordFolder", folder.getFullPathName());
    file().saveIfNeeded();
}

bool Settings::getRecordAsMp3() const
{
    return file().getBoolValue ("recordMp3", false);
}

void Settings::setRecordAsMp3 (bool mp3)
{
    file().setValue ("recordMp3", mp3);
    file().saveIfNeeded();
}

bool Settings::getOnlineGenreLookup() const
{
    return file().getBoolValue ("onlineGenres", true);
}

void Settings::setOnlineGenreLookup (bool on)
{
    file().setValue ("onlineGenres", on);
    file().saveIfNeeded();
}

double Settings::getInterfaceScale() const
{
    return juce::jlimit (1.0, 2.0, file().getDoubleValue ("interfaceScale", 1.0));
}

void Settings::setInterfaceScale (double scale)
{
    file().setValue ("interfaceScale", scale);
    file().saveIfNeeded();
}

juce::File Settings::getSamplerFile (int slot) const
{
    const auto path = file().getValue ("samplerFile" + juce::String (slot));
    return juce::File::isAbsolutePath (path) ? juce::File (path) : juce::File();
}

void Settings::setSamplerFile (int slot, const juce::File& f)
{
    file().setValue ("samplerFile" + juce::String (slot), f.getFullPathName());
    file().saveIfNeeded();
}

float Settings::getSamplerVolume() const
{
    return (float) file().getDoubleValue ("samplerVolume", 0.8);
}

void Settings::setSamplerVolume (float v)
{
    file().setValue ("samplerVolume", (double) v);
    file().saveIfNeeded();
}

juce::StringArray Settings::getMidiPresetsOff() const
{
    return juce::StringArray::fromLines (file().getValue ("midiPresetsOff"));
}

void Settings::setMidiPresetsOff (const juce::StringArray& names)
{
    file().setValue ("midiPresetsOff", names.joinIntoString ("\n"));
    file().saveIfNeeded();
}

juce::String Settings::getLibraryColumns() const { return file().getValue ("libraryColumns"); }
juce::String Settings::getLibraryTree() const    { return file().getValue ("libraryTree"); }

void Settings::setLibraryColumns (const juce::String& state)
{
    file().setValue ("libraryColumns", state);
    file().saveIfNeeded();
}

void Settings::setLibraryTree (const juce::String& state)
{
    file().setValue ("libraryTree", state);
    file().saveIfNeeded();
}

bool Settings::getDeckRowsFolded (int deck) const
{
    return file().getBoolValue ("deckRowsFolded" + juce::String (deck), false);
}

void Settings::setDeckRowsFolded (int deck, bool folded)
{
    file().setValue ("deckRowsFolded" + juce::String (deck), folded);
    file().saveIfNeeded();
}

bool Settings::getShowRemainingTime() const
{
    return file().getBoolValue (keys::remaining, true);
}

void Settings::setShowRemainingTime (bool remaining)
{
    file().setValue (keys::remaining, remaining);
    file().saveIfNeeded();
}

juce::String Settings::getAlbumWallForm() const
{
    return file().getValue ("albumWallForm");
}

void Settings::setAlbumWallForm (const juce::String& json)
{
    file().setValue ("albumWallForm", json);
    file().saveIfNeeded();
}

juce::String Settings::getWindowState() const
{
    return file().getValue (keys::window);
}

void Settings::setWindowState (const juce::String& state)
{
    file().setValue (keys::window, state);
    file().saveIfNeeded();
}

Settings::Settings()
{
    juce::PropertiesFile::Options options;
    options.applicationName     = "FluidoDJ";
    options.folderName          = "FluidoDJ";
    options.filenameSuffix      = ".settings";
    options.osxLibrarySubFolder = "Application Support";
    properties.setStorageParameters (options);
}

juce::PropertiesFile& Settings::file() const
{
    return *properties.getUserSettings();
}

juce::String Settings::getLanguage() const
{
    return file().getValue (keys::language, Localisation::systemCode);
}

void Settings::setLanguage (const juce::String& code)
{
    file().setValue (keys::language, code);
    file().saveIfNeeded();
}

std::unique_ptr<juce::XmlElement> Settings::getAudioDeviceState() const
{
    return file().getXmlValue (keys::audioDevice);
}

void Settings::setAudioDeviceState (const juce::XmlElement& state)
{
    file().setValue (keys::audioDevice, &state);
    file().saveIfNeeded();
}

int Settings::getMasterOutputPair() const
{
    return file().getIntValue (keys::masterPair, 0);
}

int Settings::getCueOutputPair() const
{
    return file().getIntValue (keys::cuePair, 1);
}

void Settings::setOutputPairs (int masterPair, int cuePair)
{
    file().setValue (keys::masterPair, masterPair);
    file().setValue (keys::cuePair, cuePair);
    file().saveIfNeeded();
}

} // namespace bati
