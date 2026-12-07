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
        const juce::int64 start = 1'800'000'000'000LL;

        constexpr juce::int64 hour = Licence::hourMs;

        beginTest ("The trial is 140 hours of playback");
        expectEquals (Rules::msLeft (0), 140 * hour);
        expectEquals (Rules::msLeft (100 * hour), 40 * hour);
        expectEquals (Rules::msLeft (140 * hour), (juce::int64) 0);
        expectEquals (Rules::msLeft (500 * hour), (juce::int64) 0);
        expectEquals (Rules::msLeft (-hour), 140 * hour, "a negative count does not add time");

        beginTest ("Time played: the larger record wins, bad values ignored");
        expectEquals (Rules::played (0, 0), (juce::int64) 0);
        expectEquals (Rules::played (5 * hour, 0), 5 * hour, "registry deleted");
        expectEquals (Rules::played (0, 7 * hour), 7 * hour, "settings deleted");
        expectEquals (Rules::played (5 * hour, 7 * hour), 7 * hour);
        expectEquals (Rules::played (-9 * hour, 2 * hour), 2 * hour);
        expectEquals (Rules::played (999 * hour, 0), 140 * hour);

        beginTest ("Each tick adds the time since the last one, capped");
        expectEquals (Rules::tickMs (1000.0, 2000.0), (juce::int64) 1000);
        expectEquals (Rules::tickMs (1000.0, 1000.0), (juce::int64) 0);
        expectEquals (Rules::tickMs (5000.0, 1000.0), (juce::int64) 0, "a counter going back adds nothing");
        expectEquals (Rules::tickMs (0.0, 3'600'000.0), Rules::maxTickMs, "a sleeping PC does not eat the trial");

        beginTest ("Notices at 10 h and 1 h left, once each");
        expectEquals (Rules::noticeDue (40 * hour, 0), 0);
        expectEquals (Rules::noticeDue (10 * hour + 1, 0), 0);
        expectEquals (Rules::noticeDue (10 * hour, 0), 10);
        expectEquals (Rules::noticeDue (5 * hour, 10), 0, "already shown");
        expectEquals (Rules::noticeDue (hour, 10), 1);
        expectEquals (Rules::noticeDue (hour / 2, 1), 0);
        expectEquals (Rules::noticeDue (hour / 2, 0), 1, "only the latest when both were skipped");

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
