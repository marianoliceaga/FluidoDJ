#include <juce_core/juce_core.h>

#include "autodj/AlbumWallForm.h"
#include "autodj/AlbumWallController.h"
#include "streaming/AudiusProvider.h"

namespace bati
{

using namespace autodj;

class AlbumWallFormTests : public juce::UnitTest
{
public:
    AlbumWallFormTests() : juce::UnitTest ("AlbumWall form", "FluidoDJ") {}

    void runTest() override
    {
        beginTest ("Segment tempos: one value, a ramp or a range");
        {
            expect (parseSegmentBpm ("124") == BpmSpec::fixed (124.0));
            expect (parseSegmentBpm ("124 > 128") == BpmSpec::ramp (124.0, 128.0));
            expect (parseSegmentBpm ("128>124") == BpmSpec::ramp (128.0, 124.0));
            expect (parseSegmentBpm ("124-120") == BpmSpec::range (120.0, 124.0));
            expect (parseSegmentBpm ("122,5") == BpmSpec::fixed (122.5));
            expect (! parseSegmentBpm ("").has_value());
            expect (! parseSegmentBpm ("fast").has_value());
            expect (! parseSegmentBpm ("124>").has_value());
        }

        beginTest ("The default form makes a one-hour rising session");
        {
            FormState form;
            form.seed = "42";
            const auto result = toSpec (form);
            expect (result.errors.isEmpty(), result.errors.joinIntoString ("; "));
            expect (result.spec.has_value());
            if (result.spec)
            {
                expect (result.spec->durationSec.has_value() && juce::exactlyEqual (*result.spec->durationSec, 3600.0));
                expect (result.spec->bpmRange == BpmBand { 125.0, 132.0 });
                expect (result.spec->shape == CurveShape::asc);
                expectEquals ((int) result.spec->seed, 42);
                expectEquals (result.spec->crossfadeSec, 8.0);
                expect (! result.spec->infinite);
            }
        }

        beginTest ("Segments, styles and endless sessions");
        {
            FormState form;
            form.styles = "House, Techno";
            form.bySegments = true;
            form.segments = { { "10", "120", {} }, { "15", "124>128", "techno" } };
            form.bpmMin = form.bpmMax = {};
            const auto result = toSpec (form);
            expect (result.errors.isEmpty(), result.errors.joinIntoString ("; "));
            if (result.spec)
            {
                expectEquals ((int) result.spec->segments.size(), 2);
                expectEquals (result.spec->segments[1].durationSec, 900.0);
                expect (result.spec->segments[1].bpm == BpmSpec::ramp (124.0, 128.0));
                expect (result.spec->segments[1].styles.contains ("techno"));
                expect (result.spec->styles.contains ("house"));
                expect (! result.spec->bpmRange.has_value());
            }

            FormState endless;
            endless.infinite = true;
            endless.minutes = "nonsense"; // ignored when endless
            const auto e = toSpec (endless);
            expect (e.spec.has_value() && e.spec->infinite);
        }

        beginTest ("Mistakes are explained, field by field");
        {
            FormState form;
            form.bpmMax = {};
            form.crossfade = "eight";
            form.seed = "abc";
            const auto result = toSpec (form);
            expect (! result.spec.has_value());
            expectEquals (result.errors.size(), 3);

            FormState segments;
            segments.bySegments = true;
            segments.segments = { { "0", "fast", {} } };
            expectEquals (toSpec (segments).errors.size(), 2);

            FormState empty;
            empty.seed = {};
            const auto a = toSpec (empty), b = toSpec (empty);
            expect (a.spec && b.spec); // an empty seed picks a random one each time
        }

        beginTest ("The form survives a round trip through the settings");
        {
            FormState form;
            form.styles = "minimal";
            form.bySegments = true;
            form.segments = { { "5", "120-124", "dark techno" } };
            form.shape = CurveShape::wave;
            form.sources = { false, true, true };
            form.seed = "7";
            expect (FormState::fromJson (form.toJson()) == form);
            expect (FormState::fromJson ("not json") == FormState());
            expect (FormState::fromJson ("{\"styles\": \"house\"}").bpmMin == "125");
        }

        beginTest ("Styles to Audius searches");
        {
            const auto house = AudiusProvider::queryForStyle ("House");
            expectEquals (house.genre, juce::String ("House"));
            expect (house.text.isEmpty());

            const auto minimal = AudiusProvider::queryForStyle ("minimal");
            expectEquals (minimal.genre, juce::String ("Techno"));
            expectEquals (minimal.text, juce::String ("minimal"));

            const auto unknown = AudiusProvider::queryForStyle ("Zamba");
            expect (unknown.genre.isEmpty());
            expectEquals (unknown.text, juce::String ("zamba"));
        }

        beginTest ("Internet tracks become AlbumWall's");
        {
            StreamingTrack t;
            t.provider = "audius";
            t.id = "abc";
            t.artist = "Artist";
            t.title = "Song";
            t.genre = "Techno";
            t.duration = 300.0;
            t.bpm = 64.0; // half tempo, as Audius sometimes reports
            t.key = MusicalKey::parse ("8A");

            const auto track = AlbumWallController::trackFrom (t, "minimal");
            expect (track != nullptr);
            if (track != nullptr)
            {
                expectEquals (track->id, juce::String ("audius:abc"));
                expectEquals (track->location, juce::String ("stream:audius:abc"));
                expect (track->styles.contains ("minimal") && track->styles.contains ("techno"));
                expect (track->bpm.has_value());
                if (track->bpm)
                {
                    expectEquals (track->bpm->bpm, 128.0);
                    expect (track->bpm->octaveAdjusted);
                    expect (track->bpm->key.isValid());
                }
            }

            t.duration = 3600.0; // a DJ mix
            expect (AlbumWallController::trackFrom (t, {}) == nullptr);
            t.duration = 300.0;
            t.playable = false;
            expect (AlbumWallController::trackFrom (t, {}) == nullptr);

            t.playable = true;
            t.bpm = 0.0; // the Archive gives none: analysed later
            const auto noBpm = AlbumWallController::trackFrom (t, {});
            expect (noBpm != nullptr && ! noBpm->bpm.has_value());
        }

        beginTest ("Playlist only: kept in the form, and a playlist must be chosen");
        {
            FormState form;
            form.sources.playlist = true;
            form.sources.library = false;
            form.sources.playlists = { 12, 7 };
            const auto back = FormState::fromJson (form.toJson());
            expect (back.sources == form.sources);

            expect (toSpec (form).errors.isEmpty(), toSpec (form).errors.joinIntoString ("; "));

            // Neither styles nor a BPM are needed: the playlist's tempos make the curve.
            form.styles = "techno";
            form.bpmMin = form.bpmMax = {};
            const auto r = toSpec (form);
            expect (r.errors.isEmpty(), r.errors.joinIntoString ("; "));
            expect (r.spec && r.spec->playlist && r.spec->styles == juce::StringArray { "techno" });

            form.sources.playlists.clear();
            expect (! toSpec (form).errors.isEmpty());

            // Older settings without the fields keep playlist off.
            expect (! FormState::fromJson ("{\"library\": true}").sources.playlist);
        }

        beginTest ("Playlist only: the styles stay to filter it, and the Collection stands in");
        {
            SessionSpec spec;
            spec.styles = { "techno" };
            spec.segments = { { 600.0, BpmSpec::fixed (124.0), { "house" } } };
            const auto p = AlbumWallController::forPlaylist (spec);
            expect (p.playlist && p.styles == juce::StringArray { "techno" } && p.segments[0].styles == juce::StringArray { "house" });

            std::vector<TrackInfo> tracks (3);
            for (size_t i = 0; i < tracks.size(); ++i)
            {
                tracks[i].file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("pl" + juce::String ((int) i) + ".mp3");
                tracks[i].bpm = 124.0;
                tracks[i].duration = 300.0;
            }

            const std::set<juce::String> ids { "local:" + tracks[1].file.getFullPathName() };
            const auto pool = AlbumWallController::playlistPool (tracks, ids);
            expectEquals ((int) pool.size(), 3);
            for (const auto& t : pool)
                expect (t->fallback == (ids.count (t->id) == 0));
        }

        beginTest ("Library tracks without BPM that could serve the session");
        {
            std::vector<TrackInfo> tracks (4);
            for (size_t i = 0; i < tracks.size(); ++i)
                tracks[i].file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("t" + juce::String ((int) i) + ".mp3");
            tracks[0].genre = "Techno";
            tracks[1].genre = "Cumbia";
            tracks[2].genre = "Techno";
            tracks[2].bpm = 128.0; // already known
            tracks[3].genre = {};

            SessionSpec techno;
            techno.styles = { "techno" };
            const auto files = AlbumWallController::missingBpmFor (tracks, techno, 10);
            expectEquals (files.size(), 2);
            expect (files.contains (tracks[0].file) && files.contains (tracks[3].file)); // no genre: not left out

            SessionSpec any;
            expectEquals (AlbumWallController::missingBpmFor (tracks, any, 10).size(), 3);
            expectEquals (AlbumWallController::missingBpmFor (tracks, any, 2).size(), 2);
        }
    }
};

static AlbumWallFormTests albumWallFormTests;

} // namespace bati
