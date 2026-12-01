#pragma once

#include <juce_core/juce_core.h>

#include "library/MusicalKey.h"

#include <vector>

namespace bati
{

/** A track found on a streaming service, as shown in the browser before it is loaded. */
struct StreamingTrack
{
    juce::String provider;      // provider id, e.g. "audius"
    juce::String id;            // the track's id on that service
    juce::String artist, title, genre;
    double duration = 0.0;      // seconds, 0 = unknown
    double bpm = 0.0;           // reported by the service, 0 = unknown
    MusicalKey key;             // reported by the service
    juce::String artworkUrl;
    juce::String pageUrl;       // the track's page on the service (attribution link)
    juce::StringArray streamUrls; // full-length audio, preferred first, then fallbacks
    juce::String fileExtension { "mp3" }; // format of the audio at streamUrls
    juce::String licence;       // short licence name ("CC BY 4.0") when it differs per track
    bool playable = true;       // false: the service does not let it be streamed

    /** "audius:AK3w5q0": unique across services. */
    juce::String getUid() const { return provider + ":" + id; }
};

/** One page of results from a provider. An error message means the request failed. */
struct StreamingResults
{
    std::vector<StreamingTrack> tracks;
    juce::String error;
    bool hasMore = false; // another page can be requested
};

} // namespace bati
