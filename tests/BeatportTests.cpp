#include <juce_core/juce_core.h>

#include "streaming/BeatportProvider.h"
#include "streaming/OAuth.h"
#include "streaming/OfflineLocker.h"
#include "streaming/SecretStore.h"

namespace bati
{

/** Sign-in pieces that need no network: PKCE, URLs, answers. */
class OAuthTests : public juce::UnitTest
{
public:
    OAuthTests() : juce::UnitTest ("OAuth sign-in", "FluidoDJ") {}

    void runTest() override
    {
        beginTest ("PKCE challenge (RFC 7636 appendix B)");
        expectEquals (oauth::makeChallenge ("dBjftJeZ4CVP-mB92K27uhbUJU1p1r_wW1gFWFOEjXk"),
                      juce::String ("E9Melhoa2OwvFrEMTJguCHaoeK1t8URWbuGJSstw-cM"));

        beginTest ("Verifier");
        {
            juce::Random random (42);
            const auto v = oauth::makeVerifier (random);
            expectEquals (v.length(), 64);
            expect (v.containsOnly ("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-._~"));
            expect (v != oauth::makeVerifier (random));
        }

        beginTest ("Authorise URL");
        {
            const auto url = oauth::authoriseUrl ("https://api.example.com/auth/o/authorize/", "abc", "http://127.0.0.1:47615/callback",
                                                  "", "st", "ch").toString (true);
            expect (url.startsWith ("https://api.example.com/auth/o/authorize/?"));
            for (const auto* part : { "response_type=code", "client_id=abc", "state=st", "code_challenge=ch", "code_challenge_method=S256",
                                      "redirect_uri=http%3A%2F%2F127.0.0.1%3A47615%2Fcallback" })
                expect (url.contains (part), part);
            expect (! url.contains ("scope="), "no empty scope");
        }

        beginTest ("Redirect request line");
        {
            auto c = oauth::parseCallback ("GET /callback?code=a%2Bb&state=xyz HTTP/1.1", "/callback");
            expect (c.error.isEmpty());
            expectEquals (c.code, juce::String ("a+b"));
            expectEquals (c.state, juce::String ("xyz"));

            c = oauth::parseCallback ("GET /callback?error=access_denied&state=xyz HTTP/1.1", "/callback");
            expectEquals (c.error, juce::String ("access_denied"));

            c = oauth::parseCallback ("GET /favicon.ico HTTP/1.1", "/callback");
            expectEquals (c.error, juce::String ("Not a sign-in answer"));
        }

        beginTest ("Token answer");
        {
            juce::String error;
            const auto t = oauth::parseTokenResponse (juce::JSON::parse (R"({"access_token":"A","refresh_token":"R","expires_in":600,"scope":"app"})"),
                                                      1000, error);
            expect (error.isEmpty());
            expectEquals (t.accessToken, juce::String ("A"));
            expectEquals (t.refreshToken, juce::String ("R"));
            expectEquals (t.expiresAt, (juce::int64) 601000);
            expect (! t.needsRefresh (1000));
            expect (t.needsRefresh (560000), "a minute before expiry");

            const auto back = oauth::Token::fromJson (t.toJson());
            expectEquals (back.refreshToken, juce::String ("R"));
            expectEquals (back.expiresAt, t.expiresAt);

            const auto bad = oauth::parseTokenResponse (juce::JSON::parse (R"({"error":"invalid_grant","error_description":"Bad code"})"), 0, error);
            expect (! bad.isValid());
            expectEquals (error, juce::String ("Bad code"));
        }

        beginTest ("Secret file round trip");
        {
            const auto file = juce::File::createTempFile ("secret");
            expect (secrets::save (file, "{\"refresh_token\":\"R\"}"));
            expectEquals (secrets::load (file), juce::String ("{\"refresh_token\":\"R\"}"));
            file.deleteFile();
            expect (secrets::load (file).isEmpty());
        }
    }
};

/** Beatport catalogue answers parsed from fixed samples (no network). */
class BeatportParsingTests : public juce::UnitTest
{
public:
    BeatportParsingTests() : juce::UnitTest ("Beatport parsing", "FluidoDJ") {}

    void runTest() override
    {
        beginTest ("Tracks");
        {
            const auto json = juce::JSON::parse (R"J({"results":[
              {"id":17592186,"name":"Acid Rain","mix_name":"Extended Mix","slug":"acid-rain",
               "artists":[{"id":1,"name":"Artist One"},{"id":2,"name":"Artist Two"}],
               "bpm":128,"key":{"name":"Eb Minor"},"genre":{"id":6,"name":"Techno (Peak Time / Driving)"},
               "length_ms":402000,"release":{"image":{"uri":"https://geo-media.beatport.com/image/1.jpg"}}},
              {"id":2,"name":"No mix","artists":[],"bpm":null,"key":null},
              {"name":"no id"}
            ]})J");

            const auto tracks = BeatportProvider::parseTracks (json);
            expectEquals ((int) tracks.size(), 2);

            const auto& t = tracks[0];
            expectEquals (t.getUid(), juce::String ("beatport:17592186"));
            expectEquals (t.title, juce::String ("Acid Rain (Extended Mix)"));
            expectEquals (t.artist, juce::String ("Artist One, Artist Two"));
            expectEquals (t.bpm, 128.0);
            expectEquals (t.key.toCamelot(), juce::String ("2A"), "Eb minor = 2A");
            expectEquals (t.genre, juce::String ("Techno (Peak Time / Driving)"));
            expectEquals (t.duration, 402.0);
            expectEquals (t.pageUrl, juce::String ("https://www.beatport.com/track/acid-rain/17592186"));
            expect (! t.playable, "no stream until the partner agreement");

            expectEquals (tracks[1].title, juce::String ("No mix"));
            expect (! tracks[1].key.isValid());

            expectEquals ((int) BeatportProvider::parseTracks (juce::JSON::parse (R"({"tracks":[{"id":5,"name":"X"}]})")).size(), 1);
        }

        beginTest ("Plans");
        {
            auto a = BeatportProvider::accountForPlan ("dj", "Beatport Streaming Essential");
            expect (a.signedIn && ! a.canStream);
            expectEquals (a.offlineLimit, 0);

            a = BeatportProvider::accountForPlan ("dj", "Advanced");
            expect (a.canStream);
            expectEquals (a.offlineLimit, 0);

            a = BeatportProvider::accountForPlan ("dj", "Professional+");
            expect (a.canStream);
            expectEquals (a.offlineLimit, 1000);
        }

        beginTest ("Genres");
        expectEquals (BeatportProvider::genreId ("Tech House"), 11);
        expectEquals (BeatportProvider::genreId (""), 0);
    }
};

/** The offline library on disk. */
class OfflineLockerTests : public juce::UnitTest
{
public:
    OfflineLockerTests() : juce::UnitTest ("Offline library", "FluidoDJ") {}

    static StreamingTrack track (const juce::String& id)
    {
        StreamingTrack t;
        t.provider = "beatport";
        t.id = id;
        t.artist = "A";
        t.title = "T" + id;
        t.bpm = 124.0;
        t.key = MusicalKey::parse ("8A");
        t.streamUrls = { "https://signed.example.org/x" };
        return t;
    }

    juce::File download (OfflineLocker& locker, const StreamingTrack& t)
    {
        const auto f = locker.makeTemporaryFile (t);
        f.replaceWithText ("audio " + t.id);
        return f;
    }

    void runTest() override
    {
        const auto folder = juce::File::createTempFile ("locker");
        juce::String error;

        beginTest ("Add, limit, reload");
        {
            OfflineLocker locker (folder);
            expect (locker.add (track ("1"), download (locker, track ("1")), 2, error), error);
            expect (locker.add (track ("2"), download (locker, track ("2")), 2, error), error);

            const auto extra = download (locker, track ("3"));
            expect (! locker.add (track ("3"), extra, 2, error), "full");
            expectEquals (error, juce::String ("The offline library is full"));
            expect (! extra.exists(), "refused download deleted");

            expect (locker.add (track ("2"), download (locker, track ("2")), 2, error), "replacing one is allowed when full");
            expectEquals (locker.count ("beatport"), 2);
            expectEquals (locker.getFile ("beatport:1").loadFileAsString(), juce::String ("audio 1"));
        }

        {
            OfflineLocker again (folder);
            expectEquals (again.count ("beatport"), 2);
            const auto tracks = again.getTracks ("beatport");
            expectEquals (tracks[0].bpm, 124.0);
            expectEquals (tracks[0].key.toCamelot(), juce::String ("8A"));
            expect (tracks[0].streamUrls.isEmpty(), "signed URLs not stored");
        }

        beginTest ("Subscription check");
        {
            OfflineLocker locker (folder);
            constexpr juce::int64 day = 24LL * 60 * 60 * 1000;
            const juce::int64 now = 100 * day;
            expect (! locker.isUsable ("beatport", now), "never checked");
            locker.setVerified ("beatport", now);
            expect (locker.isUsable ("beatport", now + 29 * day));
            expect (! locker.isUsable ("beatport", now + 30 * day), "older than recheckDays");
            expect (OfflineLocker (folder).isUsable ("beatport", now + day), "kept in the index");
        }

        beginTest ("Remove and clear");
        {
            OfflineLocker locker (folder);
            const auto file = locker.getFile ("beatport:1");
            expect (locker.remove ("beatport:1"));
            expect (! file.exists());
            locker.clear ("beatport");
            expectEquals (locker.count ("beatport"), 0);
            expectEquals (locker.getVerified ("beatport"), (juce::int64) 0);
            expectEquals (folder.getNumberOfChildFiles (juce::File::findFiles), 1, "only the index left");
        }

        folder.deleteRecursively();
    }
};

static OAuthTests oauthTests;
static BeatportParsingTests beatportParsingTests;
static OfflineLockerTests offlineLockerTests;

} // namespace bati
