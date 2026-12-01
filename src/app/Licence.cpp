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
#include <chrono>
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
    constexpr juce::int64 dayMs = 24LL * 60 * 60 * 1000;
    constexpr const char* polarApi = "https://api.polar.sh/v1/customer-portal/license-keys/";
    constexpr const char* registryKey = "HKEY_CURRENT_USER\\Software\\FluidoDJ\\Licence\\";

    juce::String polarOrganization() { return FLUIDODJ_POLAR_ORG; }

    /** What the Store says about this copy (Windows only). */
    struct StoreLicence
    {
        bool answered = false;   // false: not a Store install (or the query failed)
        bool active = false;
        bool trial = false;
        int daysLeft = 0;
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

            if (result.trial)
            {
                const auto expires = winrt::clock::to_sys (licence.ExpirationDate());
                const auto left = std::chrono::duration_cast<std::chrono::milliseconds> (expires - std::chrono::system_clock::now()).count();
                result.daysLeft = left <= 0 ? 0 : (int) ((left + dayMs - 1) / dayMs);
            }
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

    juce::int64 registryTrialStart()
    {
       #if defined (_WIN32)
        return juce::WindowsRegistry::getValue (juce::String (registryKey) + "Since").getLargeIntValue();
       #else
        return 0;
       #endif
    }

    void setRegistryTrialStart ([[maybe_unused]] juce::int64 ms)
    {
       #if defined (_WIN32)
        juce::WindowsRegistry::setValue (juce::String (registryKey) + "Since", juce::String (ms));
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
}

void Licence::refresh()
{
    if (channel == Channel::direct)
    {
        refreshDirect();
        return;
    }

    // Until the Store answers, playing is allowed (state "checking").
    setState (State::checking, daysLeft);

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
        setState (State::expired, 0);
    else if (store.trial)
        setState (State::trial, store.daysLeft);
    else
        setState (State::licensed, 0);
}

void Licence::refreshDirect()
{
    const auto now = juce::Time::currentTimeMillis();

    if (settings.getLicenceKey().isNotEmpty() && settings.getLicenceActivation().isNotEmpty())
    {
        setState (State::licensed, 0);
        validateKeyInBackground();
        return;
    }

    auto start = Rules::trialStart (settings.getTrialStart(), registryTrialStart(), now);
    if (start == 0)
        start = now;

    // Both places keep the earliest start, so deleting one does not restart the trial.
    if (settings.getTrialStart() != start) settings.setTrialStart (start);
    if (registryTrialStart() != start)     setRegistryTrialStart (start);

    const auto days = Rules::daysLeft (start, now);
    setState (days > 0 ? State::trial : State::expired, days);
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

void Licence::setState (State newState, int days)
{
    if (newState == state && days == daysLeft)
        return;

    state = newState;
    daysLeft = days;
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
                self->setState (State::licensed, 0);
            }

            done (error.isEmpty(), error);
        });
    }).detach();
}

//==============================================================================
int Licence::Rules::daysLeft (juce::int64 startMs, juce::int64 nowMs, int days)
{
    const auto end = startMs + (juce::int64) days * dayMs;
    if (nowMs >= end)
        return 0;

    // A clock set back before the start does not add days.
    const auto left = std::min (end - nowMs, (juce::int64) days * dayMs);
    return (int) ((left + dayMs - 1) / dayMs);
}

juce::int64 Licence::Rules::trialStart (juce::int64 fromSettings, juce::int64 fromRegistry, juce::int64 nowMs)
{
    juce::int64 best = 0;
    for (auto v : { fromSettings, fromRegistry })
        if (v > 0 && v <= nowMs && (best == 0 || v < best))
            best = v;

    return best;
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
