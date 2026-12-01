#pragma once

#include <juce_audio_formats/juce_audio_formats.h>

#include <vector>

/** What the offline genre model listens to: a fixed list of numbers describing 30
    seconds of audio (timbre, brightness, low end, dynamics and rhythm).

    The same code computes them for training (tools/genre, on Creative Commons tracks)
    and in the app, so the model sees the same thing in both places. Change anything
    here and the model has to be trained again (bump `featureVersion`). */
namespace bati::genre
{

/** Changes whenever the features change; a model trained on another version is refused. */
inline constexpr int featureVersion = 1;

/** Length analysed: the 30 seconds in the middle of the track (the clips the training
    set has), or all of it when shorter. */
inline constexpr double clipSeconds = 30.0;

/** Names of the features, in order (the CSV header of the training tool). */
const juce::StringArray& featureNames();

int numFeatures();

/** Features of mono audio; empty when it is too short (under 8 seconds). Uses the
    central clip of a longer track. */
std::vector<float> extract (const float* mono, int numSamples, double sampleRate);

/** Decodes only the central clip of a file and extracts its features; empty when the
    file can't be read or is too short. */
std::vector<float> extractFromFile (const juce::File&, juce::AudioFormatManager&);

} // namespace bati::genre
