#pragma once

#include <juce_data_structures/juce_data_structures.h>

#include "library/MusicalKey.h"

namespace bati
{

/** User preferences, stored in %APPDATA%\FluidoDJ\FluidoDJ.settings.
    Sends a change message when a display option (key notation, library
    text size, phrases and vocals) changes. */
class Settings : public juce::ChangeBroadcaster
{
public:
    Settings();

    juce::String getLanguage() const;
    void setLanguage (const juce::String& code);

    /** Saved juce::AudioDeviceManager state, or nullptr on first run. */
    std::unique_ptr<juce::XmlElement> getAudioDeviceState() const;
    void setAudioDeviceState (const juce::XmlElement& state);

    /** Stereo pair indices of the active outputs; -1 means "not used". */
    int getMasterOutputPair() const;
    int getCueOutputPair() const;
    void setOutputPairs (int masterPair, int cuePair);

    /** Main window position and size (juce::ResizableWindow state string). */
    /** AlbumWall's form, as JSON (empty: the defaults). */
    juce::String getAlbumWallForm() const;
    void setAlbumWallForm (const juce::String& json);

    juce::String getWindowState() const;
    void setWindowState (const juce::String& state);

    /** Keyboard shortcuts (KeyMap XML), or nullptr to use the defaults. */
    std::unique_ptr<juce::XmlElement> getKeyMap() const;
    void setKeyMap (const juce::XmlElement&);

    /** Deck time display: remaining (true, default) or elapsed. */
    bool getShowRemainingTime() const;
    void setShowRemainingTime (bool);

    /** Recordings: folder (default Music\FluidoDJ) and format (false = WAV, true = MP3). */
    juce::File getRecordFolder() const;
    void setRecordFolder (const juce::File&);
    bool getRecordAsMp3() const;
    void setRecordAsMp3 (bool);

    /** Look missing genres up online (Discogs; sends artist and title). Default on. */
    bool getOnlineGenreLookup() const;
    void setOnlineGenreLookup (bool);

    /** Interface scale chosen for the screen the window was on (restored before the
        window position, which is stored in scaled coordinates). */
    double getInterfaceScale() const;
    void setInterfaceScale (double);

    /** Hotcue / loop rows of a deck folded away by the user. */
    bool getDeckRowsFolded (int deck) const;
    void setDeckRowsFolded (int deck, bool);

    /** Sampler: the file in each slot (empty = the built-in sound) and the sampler's level. */
    juce::File getSamplerFile (int slot) const;
    void setSamplerFile (int slot, const juce::File&);
    float getSamplerVolume() const;
    void setSamplerVolume (float);

    /** MIDI controllers whose built-in mapping the user turned off (device names). */
    juce::StringArray getMidiPresetsOff() const;
    void setMidiPresetsOff (const juce::StringArray&);

    /** Library browser: the track table's columns (juce::TableHeaderComponent state:
        which are shown, their order, widths and sorting) and which tree folders are open
        (XML). Empty = the defaults. */
    juce::String getLibraryColumns() const;
    void setLibraryColumns (const juce::String&);
    juce::String getLibraryTree() const;
    void setLibraryTree (const juce::String&);

    KeyNotation getKeyNotation() const;
    void setKeyNotation (KeyNotation);

    /** What the waveforms show on top of the sound (both on by default). */
    bool getShowPhrases() const;
    void setShowPhrases (bool);
    bool getShowVocals() const;
    void setShowVocals (bool);

    /** Text size of the library tree and track lists (History and streaming included).
        Large is the default. */
    enum class LibraryTextSize { small = 0, medium = 1, large = 2 };
    LibraryTextSize getLibraryTextSize() const;
    void setLibraryTextSize (LibraryTextSize);

    /** Trial: the time played so far (ms) and the smallest "hours left" notice shown
        (0 = none). */
    juce::int64 getTrialPlayedMs() const;
    void setTrialPlayedMs (juce::int64);
    int getTrialNotice() const;
    void setTrialNotice (int hours);

    /** Licence (direct channel): the licence key and its Polar activation id. */
    juce::String getLicenceKey() const;
    juce::String getLicenceActivation() const;
    void setLicence (const juce::String& key, const juce::String& activationId);

    /** Folder for the app's own files (library database). */
    static juce::File getDataFolder();

private:
    juce::PropertiesFile& file() const;

    mutable juce::ApplicationProperties properties;
};

} // namespace bati
