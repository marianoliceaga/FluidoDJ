#pragma once

#include <juce_events/juce_events.h>

#include <functional>

namespace bati
{

class Settings;

/** The 7-day trial and the licence.

    Two channels, chosen at start-up:
    - Microsoft Store: the app runs from a package with a Store licence. Windows knows
      whether it is a trial, how long is left and whether it was bought; buying happens in
      the Store.
    - Direct (installer, portable zip, hand-installed MSIX): the trial counts from the first
      run on this PC; after buying on ideapixel.com.ar (Polar) the user enters the licence
      key, which is activated once online and then works offline.

    When the trial is over and there is no licence the app still opens, but nothing starts
    playing (see PlaybackGate). Sends a change message whenever the state changes. */
class Licence : public juce::ChangeBroadcaster,
                private juce::AsyncUpdater
{
public:
    static constexpr int trialDays = 7;

    enum class Channel { store, direct };
    enum class State { checking, trial, licensed, expired };

    explicit Licence (Settings&);
    ~Licence() override;

    /** Reads the state (the Store query runs in the background). */
    void refresh();

    Channel getChannel() const { return channel; }
    State getState() const     { return state; }
    int getDaysLeft() const    { return daysLeft; }
    bool canPlay() const       { return state != State::expired; }

    /** Store or website page to buy FluidoDJ. */
    juce::URL getBuyUrl() const;

    /** Direct channel: whether keys can be activated in this build. */
    static bool canActivateKeys();

    /** Direct channel: activates a key (in the background); calls back on the message
        thread with whether it worked and, if not, why (already translated). */
    void activate (const juce::String& key, std::function<void (bool ok, juce::String error)> done);

    /** The key in use (direct channel), for the licence window. */
    juce::String getKey() const;

    //==============================================================================
    /** Pure rules, tested without Windows or a network. */
    struct Rules
    {
        /** Whole days left of a trial started at startMs (rounded up; 0 = over). */
        static int daysLeft (juce::int64 startMs, juce::int64 nowMs, int days = trialDays);

        /** The earliest valid start of the recorded ones (0 if none), never in the future. */
        static juce::int64 trialStart (juce::int64 fromSettings, juce::int64 fromRegistry, juce::int64 nowMs);

        enum class Validation { granted, refused, unknown };

        /** Reads a Polar licence-key reply: granted, refused (not found, revoked, disabled,
            expired) or unknown (no network, server error: keep what we knew). */
        static Validation readValidation (int httpStatus, const juce::var& body, juce::int64 nowMs);
    };

private:
    void handleAsyncUpdate() override;
    void refreshDirect();
    void setState (State, int days);
    void validateKeyInBackground();

    Settings& settings;
    Channel channel = Channel::direct;
    State state = State::checking;
    int daysLeft = trialDays;

    struct Pending;
    std::shared_ptr<Pending> pending;
};

} // namespace bati
