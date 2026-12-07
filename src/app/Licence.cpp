#if defined (_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <appmodel.h>
 #include <winrt/Windows.Foundation.h>
 #include <winrt/Windows.Services.Store.h>
#endif

#include "app/Licence.h"

#include "app/Settings.h"
#include "audio/PlaybackGate.h"

#include <juce_core/juce_core.h>

#include <atomic>
#include <cmath>
#include <thread>

#ifndef FLUIDODJ_POLAR_ORG
 #define FLUIDODJ_POLAR_ORG ""
#endif
#ifndef FLUIDODJ_BUY_URL
 #define FLUIDODJ_BUY_URL "https://ideapixel.com.ar/#fluidodj"
#endif
#ifndef FLUIDODJ_STORE_ID
 #define FLUIDODJ_STORE_ID "9MWMQDD4XTHV"
#endif

namespace bati
{

namespace
{
    constexpr const char* polarApi = "https://api.polar.sh/v1/customer-portal/license-keys/";
    constexpr const char* registryKey = "HKEY_CURRENT_USER\\Software\\FluidoDJ\\Licence\\";

    juce::String polarOrganization() { return FLUIDODJ_POLAR_ORG; }

    /** What the Store says about this copy (Windows only). */
    struct StoreLicence
    {
        bool answered = false;   // false: not a Store install (or the query failed)
        bool active = false;
        bool trial = false;
    };

   #if defined (_WIN32)
    bool runsFromPackage()
    {
        UINT32 length = 0;
        return GetCurrentPackageFullName (&length, nullptr) != APPMODEL_ERROR_NO_PACKAGE;
    }

    /** Blocking: call it off the message thread. */
    StoreLicence queryStore()
    {
        StoreLicence result;

        try
        {
            winrt::init_apartment (winrt::apartment_type::multi_threaded);
            const auto context = winrt::Windows::Services::Store::StoreContext::GetDefault();
            const auto licence = context.GetAppLicenseAsync().get();

            // A hand-installed (sideloaded) package has no Store SKU: it uses the direct channel.
            if (licence.SkuStoreId().empty())
                return result;

            result.answered = true;
            result.active   = licence.IsActive();
            result.trial    = licence.IsTrial();
        }
        catch (...)
        {
            result = {};
        }

        return result;
    }
   #else
    bool runsFromPackage() { return false; }
    StoreLicence queryStore() { return {}; }
   #endif

    // The 7-day trial of earlier versions kept its start under "Since"; the hours trial
    // starts afresh under its own value.
    juce::int64 registryPlayed()
    {
       #if defined (_WIN32)
        return juce::WindowsRegistry::getValue (juce::String (registryKey) + "Played").getLargeIntValue();
       #else
        return 0;
       #endif
    }

    void setRegistryPlayed ([[maybe_unused]] juce::int64 ms)
    {
       #if defined (_WIN32)
        juce::WindowsRegistry::setValue (juce::String (registryKey) + "Played", juce::String (ms));
       #endif
    }

    /** POSTs JSON to Polar's public licence-key API. Blocking. */
    juce::var postToPolar (const juce::String& endpoint, const juce::var& body, int& status)
    {
        status = 0;
        const auto url = juce::URL (juce::String (polarApi) + endpoint).withPOSTData (juce::JSON::toString (body, true));
        const auto options = juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inPostData)
                                 .withExtraHeaders ("Content-Type: application/json\r\nAccept: application/json")
                                 .withConnectionTimeoutMs (15000)
                                 .withStatusCode (&status);

        if (auto stream = url.createInputStream (options))
            return juce::JSON::parse (stream->readEntireStreamAsString());

        return {};
    }

    juce::String deviceLabel()
    {
        return juce::SystemStats::getComputerName().substring (0, 60);
    }
}

//==============================================================================
struct Licence::Pending
{
    std::atomic<bool> alive { true };
    StoreLicence store;
};

Licence::Licence (Settings& s) : settings (s), pending (std::make_shared<Pending>())
{
    channel = runsFromPackage() ? Channel::store : Channel::direct;
}

Licence::~Licence()
{
    pending->alive = false;
    cancelPendingUpdate();
    stopTimer();
    savePlayed();
}

void Licence::setPlaybackProbe (std::function<bool()> p)
{
    probe = std::move (p);
}

void Licence::refresh()
{
    if (channel == Channel::direct)
    {
        refreshDirect();
        return;
    }

    // Until the Store answers, playing is allowed (state "checking").
    setState (State::checking);

    std::thread ([p = pending, self = this]
    {
        auto result = queryStore();
        if (! p->alive)
            return;

        juce::MessageManager::callAsync ([p, self, result]
        {
            if (! p->alive)
                return;

            p->store = result;
            self->triggerAsyncUpdate();
        });
    }).detach();
}

void Licence::handleAsyncUpdate()
{
    const auto store = pending->store;

    if (! store.answered)
    {
        // Packaged but not from the Store (or the Store did not answer): the direct rules.
        channel = Channel::direct;
        refreshDirect();
        return;
    }

    if (! store.active)
        setState (State::expired);
    else if (store.trial)
        startTrial();
    else
        setState (State::licensed);
}

void Licence::refreshDirect()
{
    if (settings.getLicenceKey().isNotEmpty() && settings.getLicenceActivation().isNotEmpty())
    {
        setState (State::licensed);
        validateKeyInBackground();
        return;
    }

    startTrial();
}

void Licence::startTrial()
{
    playedMs = Rules::played (settings.getTrialPlayedMs(), registryPlayed());
    savedMs = -1;
    savePlayed(); // both places hold the larger value

    lastTick = juce::Time::getMillisecondCounterHiRes();
    setState (Rules::msLeft (playedMs) > 0 ? State::trial : State::expired);

    if (state == State::trial)
        startTimer (1000);
}

void Licence::timerCallback()
{
    const auto now = juce::Time::getMillisecondCounterHiRes();
    const auto step = Rules::tickMs (lastTick, now);
    lastTick = now;

    if (state != State::trial)
    {
        stopTimer();
        savePlayed();
        return;
    }

    if (probe == nullptr || ! probe())
        return;

    playedMs = std::min (playedMs + step, trialMs);

    // Saved once a minute: a crash loses at most a minute of counting.
    if (playedMs - savedMs >= 60'000 || playedMs >= trialMs)
        savePlayed();

    if (Rules::msLeft (playedMs) <= 0)
        setState (State::expired); // the gate closes; what plays goes on to its end
    else if (getTrialLeftText() != shownLeft)
    {
        shownLeft = getTrialLeftText();
        sendChangeMessage();
    }
}

void Licence::savePlayed()
{
    if (playedMs == savedMs)
        return;

    if (settings.getTrialPlayedMs() < playedMs) settings.setTrialPlayedMs (playedMs);
    if (registryPlayed() < playedMs)            setRegistryPlayed (playedMs);
    savedMs = playedMs;
}

juce::String Licence::getTrialLeftText() const
{
    const auto left = getTrialMsLeft();
    constexpr juce::int64 minuteMs = 60'000;

    if (left >= hourMs)
        return TRANS ("HOURS h").replace ("HOURS", juce::String ((left + hourMs - 1) / hourMs));

    return TRANS ("MINUTES min").replace ("MINUTES", juce::String (juce::jmax ((juce::int64) 1, (left + minuteMs - 1) / minuteMs)));
}

int Licence::takeDueNotice()
{
    if (state != State::trial)
        return 0;

    const auto due = Rules::noticeDue (getTrialMsLeft(), settings.getTrialNotice());
    if (due != 0)
        settings.setTrialNotice (due);

    return due;
}

void Licence::validateKeyInBackground()
{
    if (polarOrganization().isEmpty())
        return;

    const auto key = settings.getLicenceKey();
    const auto activation = settings.getLicenceActivation();

    std::thread ([p = pending, self = this, key, activation]
    {
        auto body = std::make_unique<juce::DynamicObject>();
        body->setProperty ("key", key);
        body->setProperty ("organization_id", polarOrganization());
        body->setProperty ("activation_id", activation);

        int status = 0;
        const auto reply = postToPolar ("validate", juce::var (body.release()), status);
        const auto verdict = Rules::readValidation (status, reply, juce::Time::currentTimeMillis());

        if (verdict != Rules::Validation::refused || ! p->alive)
            return;

        juce::MessageManager::callAsync ([p, self]
        {
            if (! p->alive)
                return;

            // Revoked (refund) or deleted: back to the trial rules.
            self->settings.setLicence ({}, {});
            self->refreshDirect();
        });
    }).detach();
}

void Licence::setState (State newState)
{
    if (newState == state)
        return;

    state = newState;
    shownLeft = getTrialLeftText();
    PlaybackGate::setOpen (canPlay());
    sendChangeMessage();
}

juce::URL Licence::getBuyUrl() const
{
    if (channel == Channel::store)
        return juce::URL ("ms-windows-store://pdp/?productid=" + juce::String (FLUIDODJ_STORE_ID));

    return juce::URL (FLUIDODJ_BUY_URL);
}

bool Licence::canActivateKeys()
{
    return polarOrganization().isNotEmpty();
}

juce::String Licence::getKey() const
{
    return settings.getLicenceKey();
}

void Licence::activate (const juce::String& rawKey, std::function<void (bool, juce::String)> done)
{
    const auto key = rawKey.trim();

    if (key.isEmpty() || ! canActivateKeys())
    {
        done (false, TRANS ("Enter the licence key from your purchase email."));
        return;
    }

    std::thread ([p = pending, self = this, key, done]
    {
        auto body = std::make_unique<juce::DynamicObject>();
        body->setProperty ("key", key);
        body->setProperty ("organization_id", polarOrganization());
        body->setProperty ("label", deviceLabel());

        int status = 0;
        const auto reply = postToPolar ("activate", juce::var (body.release()), status);
        const auto activationId = reply.getProperty ("id", {}).toString();

        juce::String error;
        if (status == 0)
            error = TRANS ("Could not connect. Check the internet connection and try again.");
        else if (status == 404 || status == 422)
            error = TRANS ("That licence key does not exist. Copy it again from your purchase email.");
        else if (status == 403)
            error = TRANS ("This key is already activated on the maximum number of computers. Write to support to move it.");
        else if (status < 200 || status >= 300 || activationId.isEmpty())
            error = TRANS ("The licence server did not accept the key. Try again later.");

        juce::MessageManager::callAsync ([p, self, key, activationId, error, done]
        {
            if (! p->alive)
                return;

            if (error.isEmpty())
            {
                self->settings.setLicence (key, activationId);
                self->stopTimer();
            self->savePlayed();
            self->setState (State::licensed);
            }

            done (error.isEmpty(), error);
        });
    }).detach();
}

//==============================================================================
juce::int64 Licence::Rules::msLeft (juce::int64 played)
{
    return juce::jlimit ((juce::int64) 0, trialMs, trialMs - played);
}

juce::int64 Licence::Rules::played (juce::int64 fromSettings, juce::int64 fromRegistry)
{
    // A negative value (edited by hand) counts as nothing; anything over the trial as all of it.
    const auto clean = [] (juce::int64 v) { return juce::jlimit ((juce::int64) 0, trialMs, v); };
    return std::max (clean (fromSettings), clean (fromRegistry));
}

juce::int64 Licence::Rules::tickMs (double lastMs, double nowMs)
{
    const auto step = (juce::int64) std::llround (nowMs - lastMs);
    return juce::jlimit ((juce::int64) 0, maxTickMs, step);
}

int Licence::Rules::noticeDue (juce::int64 left, int shown)
{
    int due = 0;
    for (auto hours : noticeHours)
        if (left <= hours * hourMs && (shown == 0 || hours < shown))
            due = hours;

    return due;
}

Licence::Rules::Validation Licence::Rules::readValidation (int httpStatus, const juce::var& body, juce::int64 nowMs)
{
    if (httpStatus == 404)
        return Validation::refused;

    if (httpStatus < 200 || httpStatus >= 300 || ! body.isObject())
        return Validation::unknown;

    if (body.getProperty ("status", {}).toString() != "granted")
        return Validation::refused;

    // An expiring key (not used for FluidoDJ, but possible in Polar) counts once expired.
    const auto expires = body.getProperty ("expires_at", {}).toString();
    if (expires.isNotEmpty())
    {
        const auto when = juce::Time::fromISO8601 (expires);
        if (when.toMilliseconds() > 0 && when.toMilliseconds() < nowMs)
            return Validation::refused;
    }

    return Validation::granted;
}

} // namespace bati
