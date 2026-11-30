#pragma once

#include <juce_core/juce_core.h>

namespace bati::streaming
{

/** GETs a URL and parses the JSON body (an object); returns a void var and sets the
    error on any failure. Blocks: only for background threads. */
inline juce::var fetchJson (const juce::URL& url, juce::String& error, int timeoutMs = 10000)
{
    int status = 0;
    auto stream = url.createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                                             .withConnectionTimeoutMs (timeoutMs)
                                             .withStatusCode (&status)
                                             .withExtraHeaders ("Accept: application/json\r\nUser-Agent: FluidoDJ"));
    if (stream == nullptr)
    {
        error = "No connection";
        return {};
    }

    if (status != 200)
    {
        error = "HTTP " + juce::String (status);
        return {};
    }

    juce::var json;
    if (juce::JSON::parse (stream->readEntireStreamAsString(), json).failed() || ! json.isObject())
    {
        error = "Invalid response";
        return {};
    }

    error.clear();
    return json;
}

/** A number that may arrive as a number or as text; 0 when missing. */
inline double toDouble (const juce::var& v)
{
    if (v.isDouble() || v.isInt() || v.isInt64())
        return (double) v;
    if (v.isString())
        return v.toString().getDoubleValue();
    return 0.0;
}

} // namespace bati::streaming
