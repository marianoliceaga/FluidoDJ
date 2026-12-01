#include <juce_core/juce_core.h>

#include "app/Licence.h"
#include "audio/PlaybackGate.h"

namespace bati
{

class LicenceTests final : public juce::UnitTest
{
public:
    LicenceTests() : juce::UnitTest ("Licence", "FluidoDJ") {}

    void runTest() override
    {
        using Rules = Licence::Rules;
        constexpr juce::int64 day = 24LL * 60 * 60 * 1000;
        const juce::int64 start = 1'800'000'000'000LL;

        beginTest ("Trial days left round up and end after 7 days");
        expectEquals (Rules::daysLeft (start, start), 7);
        expectEquals (Rules::daysLeft (start, start + 1), 7);
        expectEquals (Rules::daysLeft (start, start + day), 6);
        expectEquals (Rules::daysLeft (start, start + 6 * day + 1), 1);
        expectEquals (Rules::daysLeft (start, start + 7 * day), 0);
        expectEquals (Rules::daysLeft (start, start + 30 * day), 0);

        beginTest ("A clock set back does not add days");
        expectEquals (Rules::daysLeft (start, start - 10 * day), 7);

        beginTest ("Trial start: earliest valid record, never in the future");
        expectEquals (Rules::trialStart (0, 0, start), (juce::int64) 0);
        expectEquals (Rules::trialStart (start - day, 0, start), start - day);
        expectEquals (Rules::trialStart (0, start - 2 * day, start), start - 2 * day);
        expectEquals (Rules::trialStart (start - day, start - 3 * day, start), start - 3 * day);
        expectEquals (Rules::trialStart (start + day, start - day, start), start - day, "a future date is ignored");
        expectEquals (Rules::trialStart (-5, start + day, start), (juce::int64) 0);

        beginTest ("Polar validation replies");
        const auto reply = [] (const char* json) { return juce::JSON::parse (json); };
        expect (Rules::readValidation (200, reply (R"({"status":"granted"})"), start) == Rules::Validation::granted);
        expect (Rules::readValidation (200, reply (R"({"status":"revoked"})"), start) == Rules::Validation::refused);
        expect (Rules::readValidation (200, reply (R"({"status":"disabled"})"), start) == Rules::Validation::refused);
        expect (Rules::readValidation (404, reply (R"({"error":"ResourceNotFound"})"), start) == Rules::Validation::refused);
        expect (Rules::readValidation (0, {}, start) == Rules::Validation::unknown, "no network keeps the licence");
        expect (Rules::readValidation (500, {}, start) == Rules::Validation::unknown);
        expect (Rules::readValidation (200, {}, start) == Rules::Validation::unknown);
        expect (Rules::readValidation (200, reply (R"({"status":"granted","expires_at":"2020-01-01T00:00:00Z"})"), start)
                == Rules::Validation::refused);
        expect (Rules::readValidation (200, reply (R"({"status":"granted","expires_at":"2099-01-01T00:00:00Z"})"), start)
                == Rules::Validation::granted);
        expect (Rules::readValidation (200, reply (R"({"status":"granted","expires_at":null})"), start)
                == Rules::Validation::granted);

        beginTest ("Playback gate");
        expect (PlaybackGate::isOpen());
        expect (PlaybackGate::request());
        PlaybackGate::setOpen (false);
        expect (! PlaybackGate::request());
        PlaybackGate::setOpen (true);
        expect (PlaybackGate::request());
    }
};

static LicenceTests licenceTests;

} // namespace bati
