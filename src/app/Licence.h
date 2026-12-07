#pragma once

#include <juce_events/juce_events.h>

#include <functional>

namespace bati
{

class Settings;

/** The trial (140 hours of playback) and the licence.

    The trial counts the time something sounds (any deck, cue preview, AlbumWall, sampler
    pads), once however many sources play together. Paused time does not count. The hours
    played are kept in the settings file and in the registry; the larger wins, so deleting
    one does not restart the trial.

    Two channels, chosen at start-up:
    - Microsoft Store: the app runs from a package with a Store licence. Windows knows
      whether it was bought; buying happens in the Store. The Store trial is set to never
      expire in Partner Center and FluidoDJ counts the hours itself.
    - Direct (installer, portable zip, hand-installed MSIX): after buying on
      ideapixel.com.ar (Polar) the user enters the licence key, which is activated once
      online and then works offline.

    When the trial is over and there is no licence the app still opens, but nothing new
    starts playing (see PlaybackGate); what already plays goes on to its end. Sends a
    change message whenever the state or the time left (in whole hours, or minutes in the
    last hour) changes. */
class Licence : public juce::ChangeBroadcaster,
                private juce::AsyncUpdater,
                private juce::Timer
{
public:
    static constexpr int trialHours = 140;
    static constexpr juce::int64 hourMs = 60LL * 60 * 1000;
    static constexpr juce::int64 trialMs = trialHours * hourMs;

    /** Hours left at which a notice is shown, once each. */
    static constexpr int noticeHours[] = { 10, 1 };

    enum class Channel { store, direct };
    enum class State { checking, trial, licensed, expired };

    explicit Licence (Settings&);
    ~Licence() override;

    /** Reads the state (the Store query runs in the background). */
    void refresh();

    Channel getChannel() const { return channel; }
    State getState() const     { return state; }
    bool canPlay() const       { return state != State::expired; }

    /** Trial time left, in ms (0 = over). */
    juce::int64 getTrialMsLeft() const { return Rules::msLeft (playedMs); }

    /** "37 h", or "25 min" in the last hour (translated). */
    juce::String getTrialLeftText() const;

    /** Tells whether something sounds right now (polled on the message thread). Set it
        once the audio engine exists; clear it before the engine goes away. */
    void setPlaybackProbe (std::function<bool()>);

    /** A notice that is due (10 or 1 hours left, shown once each), or 0. Taking it marks
        it as shown. */
    int takeDueNotice();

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
        /** Trial time left after playing playedMs (0 = over). */
        static juce::int64 msLeft (juce::int64 playedMs);

        /** The time played: the larger of the recorded values (bad values ignored). */
        static juce::int64 played (juce::int64 fromSettings, juce::int64 fromRegistry);

        /** Time to add for one tick of the clock: the time since the last tick, but not
            more than maxTickMs (a sleeping PC or a stalled app does not eat the trial). */
        static juce::int64 tickMs (double lastMs, double nowMs);
        static constexpr juce::int64 maxTickMs = 5000;

        /** The notice due with msLeft left, given the smallest one already shown (0 =
            none): 10, 1 or 0. Only the latest one is due when several were skipped. */
        static int noticeDue (juce::int64 msLeft, int shown);

        enum class Validation { granted, refused, unknown };

        /** Reads a Polar licence-key reply: granted, refused (not found, revoked, disabled,
            expired) or unknown (no network, server error: keep what we knew). */
        static Validation readValidation (int httpStatus, const juce::var& body, juce::int64 nowMs);
    };

private:
    void handleAsyncUpdate() override;
    void timerCallback() override;
    void refreshDirect();
    void startTrial();
    void setState (State);
    void savePlayed();
    void validateKeyInBackground();

    Settings& settings;
    Channel channel = Channel::direct;
    State state = State::checking;
    juce::int64 playedMs = 0, savedMs = 0;
    double lastTick = 0.0;
    juce::String shownLeft;
    std::function<bool()> probe;

    struct Pending;
    std::shared_ptr<Pending> pending;
};

} // namespace bati
