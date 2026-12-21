#include <juce_core/juce_core.h>

#include "autodj/AutoDjSession.h"
#include "autodj/Handoff.h"
#include "autodj/Music.h"
#include "autodj/Planner.h"
#include "autodj/Transitions.h"

#include <chrono>
#include <set>

/** AlbumWall's brain, tested with the cases of AlbumWall-DJ's TypeScript tests
    (packages/core/test and apps/web/test). The plan text of the old app ("10m@118") is
    written here as segments, the way the form builds them. */
namespace bati::autodj
{

namespace
{
    //==============================================================================
    /** A style of the synthetic catalogue. */
    struct SyntheticStyle
    {
        const char* name;
        int count;
        double bpmLo, bpmHi;
        int durLo, durHi;
        int artists;
        double halfReported = 0.0;    // share reported at half tempo (87 for 174)
        const char* alsoTagged = nullptr;
        double alsoShare = 0.0;
    };

    /** About 500 tracks, including a scarce style (vallenato) to exercise the relaxations. */
    const std::vector<SyntheticStyle>& defaultStyles()
    {
        static const std::vector<SyntheticStyle> list {
            { "techno", 100, 124, 140, 330, 480, 25 },
            { "house", 90, 116, 128, 300, 420, 22 },
            { "nu disco", 60, 110, 124, 270, 390, 15 },
            { "tech house", 50, 122, 130, 300, 420, 12, 0.0, "house", 0.3 },
            { "deep house", 40, 115, 124, 330, 450, 10 },
            { "drum and bass", 60, 168, 178, 240, 360, 15, 0.3 },
            { "reggaeton", 40, 88, 100, 170, 230, 10 },
            { "hip hop", 30, 80, 100, 180, 260, 10 },
            { "pop", 22, 95, 128, 180, 240, 8 },
            { "vallenato", 8, 138, 162, 200, 280, 3 },
        };
        return list;
    }

    /** The same deterministic catalogue as AlbumWall-DJ's generateSyntheticCatalog(). */
    TrackPool syntheticCatalog (juce::uint32 seed = 1, const std::vector<SyntheticStyle>& styleList = defaultStyles())
    {
        static const char* wordsA[] { "Midnight", "Electric", "Golden", "Hidden", "Velvet", "Neon", "Silent", "Solar", "Lunar", "Crystal",
                                      "Endless", "Broken", "Distant", "Wild", "Deep", "Frozen", "Burning", "Paper", "Silver", "Northern" };
        static const char* wordsB[] { "Signal", "Harbor", "Garden", "Motion", "Circuit", "River", "Echo", "Horizon", "Pulse", "Mirror",
                                      "Avenue", "Desert", "Current", "Window", "Engine", "Shadow", "Season", "Orbit", "Machine", "Island" };
        static const char* syllables[] { "ka", "lo", "mi", "ra", "ven", "do", "sa", "tin", "mar", "el", "no", "ri", "zo", "ba", "lu" };

        Rng rng (seed);
        const auto pick = [&rng] (const char* const* items, int n) { return juce::String (items[(int) std::floor (rng.next() * n)]); };
        const auto name = [&] (int parts)
        {
            juce::String out;
            for (int i = 0; i < parts; ++i)
                out += pick (syllables, 15);
            return out.substring (0, 1).toUpperCase() + out.substring (1);
        };

        TrackPool tracks;
        for (const auto& def : styleList)
        {
            juce::StringArray artists;
            for (int i = 0; i < def.artists; ++i)
            {
                const auto first = name (2);
                artists.add (first + " " + name (2));
            }

            const auto slug = juce::String (def.name).replaceCharacter (' ', '-');
            for (int i = 0; i < def.count; ++i)
            {
                const auto actual = roundHalfUp ((def.bpmLo + rng.next() * (def.bpmHi - def.bpmLo)) * 2.0) / 2.0;
                const auto reported = rng.next() < def.halfReported ? actual / 2.0 : actual;
                MusicalKey key;
                if (rng.next() < 0.8)
                {
                    const auto pitchClass = rng.nextInt (0, 11);
                    const auto minor = rng.next() < 0.6;
                    key = MusicalKey::fromPitchClass (pitchClass, ! minor);
                }

                juce::StringArray trackStyles { def.name };
                if (def.alsoTagged != nullptr && rng.next() < def.alsoShare)
                    trackStyles.add (def.alsoTagged);

                auto t = std::make_shared<CandidateTrack>();
                t->id = "syn:" + slug + ":" + juce::String (i + 1);
                t->provider = "synthetic";
                t->location = "synthetic:track:" + slug + ":" + juce::String (i + 1);
                const auto a = pick (wordsA, 20);
                t->title = a + " " + pick (wordsB, 20);
                t->artists = { artists[i % artists.size()] };
                t->durationSec = rng.nextInt (def.durLo, def.durHi);
                t->styles = trackStyles;
                BpmInfo info;
                info.bpm = reported;
                info.key = key;
                info.source = "synthetic";
                info.confidence = roundHalfUp ((0.6 + rng.next() * 0.4) * 100.0) / 100.0;
                info.resolvedAt = "2026-01-01T00:00:00.000Z";
                t->bpm = info;
                tracks.push_back (std::move (t));
            }
        }
        return tracks;
    }

    const TrackPool& catalog()
    {
        static const auto c = syntheticCatalog();
        return c;
    }

    //==============================================================================
    SegmentSpec seg (double minutes, BpmSpec bpm, juce::StringArray segmentStyles = {})
    {
        return { minutes * 60.0, bpm, segmentStyles };
    }

    SessionSpec makeSpec (juce::StringArray styleList, juce::uint32 seed = 42)
    {
        SessionSpec s;
        s.styles = styleList;
        s.seed = seed;
        return s;
    }

    SessionSpec withRange (SessionSpec s, double min, double max)                 { s.bpmRange = BpmBand { min, max }; return s; }
    SessionSpec withMinutes (SessionSpec s, double minutes)                       { s.durationSec = minutes * 60.0; return s; }
    SessionSpec withSegments (SessionSpec s, std::vector<SegmentSpec> segments)   { s.segments = std::move (segments); return s; }
    SessionSpec withCrossfade (SessionSpec s, double sec)                         { s.crossfadeSec = sec; return s; }
    SessionSpec withTrim (SessionSpec s, double sec)                              { s.maxTrimSec = sec; return s; }
    SessionSpec infinite (SessionSpec s)                                          { s.infinite = true; return s; }

    /** "house, nu disco" with 10m@118, 20m@122, 15m@124>128, 5m@120. */
    SessionSpec segmented (juce::uint32 seed = 42)
    {
        return withSegments (makeSpec ({ "house", "nu disco" }, seed),
                             { seg (10, BpmSpec::fixed (118)), seg (20, BpmSpec::fixed (122)),
                               seg (15, BpmSpec::ramp (124, 128)), seg (5, BpmSpec::fixed (120)) });
    }

    double endOf (const PlanEntry& e)     { return e.startSec + e.cueOutSec - e.cueInSec; }
    double sessionEnd (const MixPlan& p)  { return p.entries.empty() ? 0.0 : endOf (p.entries.back()); }

    juce::StringArray ids (const MixPlan& p)
    {
        juce::StringArray out;
        for (const auto& e : p.entries)
            out.add (e.track->id);
        return out;
    }

    bool hasWarning (const MixPlan& p, PlanWarning::Code code)
    {
        return std::any_of (p.warnings.begin(), p.warnings.end(), [code] (const PlanWarning& w) { return w.code == code; });
    }

    int countWarnings (const MixPlan& p, PlanWarning::Code code)
    {
        return (int) std::count_if (p.warnings.begin(), p.warnings.end(), [code] (const PlanWarning& w) { return w.code == code; });
    }

    TrackPtr track (const juce::String& id, double durationSec, juce::StringArray trackStyles, std::optional<double> bpm = {})
    {
        auto t = std::make_shared<CandidateTrack>();
        t->id = id;
        t->provider = "synthetic";
        t->location = "synthetic:" + id;
        t->title = id;
        t->artists = { "Solo" };
        t->durationSec = durationSec;
        t->styles = trackStyles;
        if (bpm.has_value())
        {
            BpmInfo info;
            info.bpm = *bpm;
            info.source = "synthetic";
            info.confidence = 1.0;
            info.resolvedAt = "2026-01-01T00:00:00Z";
            t->bpm = info;
        }
        return t;
    }

    const std::vector<juce::uint32> seeds { 1, 2, 3, 42, 1234 };
}

//==============================================================================
class AutoDjMusicTests final : public juce::UnitTest
{
public:
    AutoDjMusicTests() : juce::UnitTest ("AlbumWall basics", "FluidoDJ") {}

    void runTest() override
    {
        const auto key = [] (const char* text) { return MusicalKey::parse (text); };

        beginTest ("Camelot distance around the wheel");
        expectEquals (camelotDistance (key ("8A"), key ("8A")), 0);
        expectEquals (camelotDistance (key ("8A"), key ("9A")), 1);
        expectEquals (camelotDistance (key ("8A"), key ("8B")), 1);
        expectEquals (camelotDistance (key ("12A"), key ("1A")), 1);
        expectEquals (camelotDistance (key ("8A"), key ("9B")), 2);
        expectEquals (camelotDistance (key ("1B"), key ("7B")), 6);
        expectEquals (keyTransitionCost (key ("8A"), key ("8A")), 0.0);
        expectEquals (keyTransitionCost (key ("8A"), key ("9A")), 0.25);
        expectEquals (keyTransitionCost (key ("8A"), key ("10A")), 0.6);
        expectEquals (keyTransitionCost (key ("8A"), key ("11A")), 1.0);

        beginTest ("tempo: distance to the band, half and double time");
        {
            const TargetPoint band { 125, 120, 130 }, at128 { 128, 128, 128 };
            expectEquals (bandDeviationPct (125, band), 0.0);
            expectWithinAbsoluteError (bandDeviationPct (132.6, band), 2.0, 1e-9);
            expectWithinAbsoluteError (bandDeviationPct (117.6, band), 2.0, 1e-9);
            expect (pickEffectiveBpm (64, at128, true) == EffectiveBpm { 128, 2 });
            expect (pickEffectiveBpm (87, { 174, 174, 174 }, true) == EffectiveBpm { 174, 2 });
            expect (pickEffectiveBpm (174, { 87, 87, 87 }, true) == EffectiveBpm { 87, 0.5 });
            expect (pickEffectiveBpm (64, at128, false) == EffectiveBpm { 64, 1 });
            expect (pickEffectiveBpm (127, at128, true) == EffectiveBpm { 127, 1 });
        }

        beginTest ("random numbers are deterministic per seed");
        {
            Rng a (5), b (5), c (6);
            const std::vector<double> seqA { a.next(), a.next(), a.next() };
            expect (std::vector<double> { b.next(), b.next(), b.next() } == seqA);
            expect (std::vector<double> { c.next(), c.next(), c.next() } != seqA);
            for (auto x : seqA)
                expect (x >= 0.0 && x < 1.0);
        }

        beginTest ("curve: cumulative boundaries and the segment kinds");
        {
            const auto c = buildTargetCurve (withSegments (makeSpec ({}), { seg (10, BpmSpec::fixed (118)), seg (20, BpmSpec::fixed (122)),
                                                                            seg (15, BpmSpec::ramp (124, 128)), seg (5, BpmSpec::range (120, 124)) }));
            expect (c.boundariesSec == std::vector<double> { 600, 1800, 2700, 3000 });
            expectEquals (c.durationSec, 3000.0);
            expectEquals (c.segmentAt (0), 0);
            expectEquals (c.segmentAt (599.9), 0);
            expectEquals (c.segmentAt (600), 1);
            expectEquals (c.segmentAt (5000), 3);
            expect (c.at (300) == TargetPoint { 118, 118, 118 });
            expectEquals (c.at (1800).ideal, 124.0);
            expectEquals (c.at (2250).ideal, 126.0);
            expect (c.at (2800) == TargetPoint { 122, 120, 124 });
        }

        beginTest ("curve: shapes of a range-only session");
        {
            const auto asc = buildTargetCurve (withMinutes (withRange (makeSpec ({}), 120, 130), 100));
            expectEquals (asc.at (0).ideal, 120.0);
            expectWithinAbsoluteError (asc.at (2100).ideal, 125.0, 1e-6);
            expectEquals (asc.at (4200).ideal, 130.0);
            expectEquals (asc.at (5999).ideal, 130.0);

            auto descSpec = withMinutes (withRange (makeSpec ({}), 120, 130), 100);
            descSpec.shape = CurveShape::desc;
            const auto desc = buildTargetCurve (descSpec);
            expectEquals (desc.at (0).ideal, 130.0);
            expectEquals (desc.at (4200).ideal, 120.0);

            auto flatSpec = withRange (makeSpec ({}), 120, 130);
            flatSpec.shape = CurveShape::flat;
            expect (buildTargetCurve (flatSpec).at (100) == TargetPoint { 125, 120, 130 });

            auto waveSpec = withRange (makeSpec ({}), 120, 130);
            waveSpec.shape = CurveShape::wave;
            const auto wave = buildTargetCurve (waveSpec);
            expectWithinAbsoluteError (wave.at (0).ideal, 125.0, 1e-6);
            expectWithinAbsoluteError (wave.at (300).ideal, 130.0, 1e-6);
            expectWithinAbsoluteError (wave.at (900).ideal, 120.0, 1e-6);
        }

        beginTest ("curve: one hour by default, continuous sessions over a horizon");
        {
            expectEquals (buildTargetCurve (withRange (makeSpec ({}), 120, 130)).durationSec, 3600.0);
            const auto inf = buildTargetCurve (infinite (withRange (makeSpec ({}), 120, 130)));
            expectEquals (inf.durationSec, 3600.0);
            expect (inf.infinite);
            expect (inf.boundariesSec == std::vector<double> { 3600 });
        }

        beginTest ("curve: a styles-only session centres on the pool's quartiles");
        expect (buildTargetCurve (makeSpec ({ "house" }), { 118, 120, 122, 124, 126 }).at (0) == TargetPoint { 122, 120, 124 });

        beginTest ("BPM windows to look for tracks in");
        {
            const auto windows = bpmWindowsFor (segmented());
            expectEquals ((int) windows.size(), 1);
            expectWithinAbsoluteError (windows[0].min, 108.5, 1e-9);
            expectWithinAbsoluteError (windows[0].max, 138.3, 1e-9);
            expect (bpmWindowsFor (makeSpec ({ "house" })).empty());
            expectEquals (stylesOf (withSegments (makeSpec ({ "house" }), { seg (5, BpmSpec::fixed (120), { "techno", "house" }) })).joinIntoString ("|"),
                          juce::String ("house|techno"));
        }

        beginTest ("analysis fills in what a track lacks");
        {
            const auto local = [] (juce::StringArray st, std::optional<BpmInfo> bpm = {})
            {
                auto t = std::make_shared<CandidateTrack>();
                t->id = "local:Techno/a.mp3";
                t->provider = "local";
                t->durationSec = 300;
                t->styles = st;
                t->bpm = bpm;
                return TrackPtr (t);
            };
            AnalysisSummary analysis { 128, key ("8A"), 0.9, 0.5, "2026-09-30T12:00:00.000Z" };

            const auto filled = withAnalysis (local ({ "techno" }), analysis);
            expectEquals (filled->bpm->bpm, 128.0);
            expect (filled->bpm->key == key ("8A"));
            expectEquals (filled->bpm->source, juce::String ("analysis"));
            expectEquals (filled->bpm->confidence, 0.77);
            expect (! filled->bpm->octaveAdjusted);

            auto half = analysis;
            half.bpm = 87;
            const auto dnb = withAnalysis (local ({ "drum and bass" }), half);
            expectEquals (dnb->bpm->bpm, 174.0);
            expect (dnb->bpm->octaveAdjusted);
            expect (dnb->bpm->confidence < 0.7);

            BpmInfo tags { 126, {}, "tags", 0.85, false, "2026-09-30T12:00:00.000Z" };
            const auto tagged = withAnalysis (local ({ "techno" }, tags), analysis);
            expectEquals (tagged->bpm->bpm, 126.0);
            expect (tagged->bpm->key == key ("8A"));
            tags.key = key ("5A");
            const auto withKey = local ({ "techno" }, tags);
            expect (withAnalysis (withKey, analysis) == withKey);

            auto unsure = analysis;
            unsure.keyConfidence = 0.05;
            expect (! withAnalysis (local ({ "techno" }), unsure)->bpm->key.isValid());

            const auto noBeat = local ({ "techno" });
            expect (withAnalysis (noBeat, AnalysisSummary {}) == noBeat);
        }

        beginTest ("clock format");
        expectEquals (formatClock (0), juce::String ("0:00"));
        expectEquals (formatClock (65.9), juce::String ("1:05"));
        expectEquals (formatClock (3725), juce::String ("1:02:05"));
    }
};

static AutoDjMusicTests autoDjMusicTests;

//==============================================================================
class AutoDjPlannerTests final : public juce::UnitTest
{
public:
    AutoDjPlannerTests() : juce::UnitTest ("AlbumWall planner", "FluidoDJ") {}

    void expectContiguous (const MixPlan& plan, double crossfade = 0.0)
    {
        for (size_t i = 0; i < plan.entries.size(); ++i)
        {
            const auto expected = i == 0 ? 0.0 : entrySlotEnd (plan.entries[i - 1], crossfade);
            expectWithinAbsoluteError (plan.entries[i].startSec, expected, 1e-6);
        }
    }

    void runTest() override
    {
        beginTest ("1. techno 125-132 for 60 minutes, every seed");
        for (auto seed : seeds)
        {
            const auto plan = planMix (withMinutes (withRange (makeSpec ({ "techno" }, seed), 125, 132), 60), catalog());
            expectContiguous (plan);
            expect (std::abs (sessionEnd (plan) - 3600) <= 90, "end " + juce::String (sessionEnd (plan)));
            expect (plan.relaxations.isEmpty());
            std::set<juce::String> unique;
            for (size_t i = 0; i < plan.entries.size(); ++i)
            {
                const auto& e = plan.entries[i];
                unique.insert (e.track->id);
                expect (e.effectiveBpm >= 125 && e.effectiveBpm <= 132);
                expect (e.track->styles.contains ("techno"));
                if (i > 0)
                {
                    const auto& prev = plan.entries[i - 1];
                    expect (std::abs (e.effectiveBpm - prev.effectiveBpm) / prev.effectiveBpm <= 0.03 + 1e-12);
                }
                for (auto k = (size_t) std::max (0, (int) i - 4); k < i; ++k)
                    expect (! plan.entries[k].track->artists.contains (e.track->artists[0]));
            }
            expectEquals ((int) unique.size(), (int) plan.entries.size());
        }

        beginTest ("2. segments land within 90 s and the ramp rises, every seed");
        for (auto seed : seeds)
        {
            const auto plan = planMix (segmented (seed), catalog());
            expectContiguous (plan);
            expectEquals ((int) plan.segments.size(), 4);
            const double requested[] { 600, 1800, 2700, 3000 };
            for (size_t i = 0; i < plan.segments.size(); ++i)
            {
                expectEquals (plan.segments[i].requestedEndSec, requested[i]);
                expect (std::abs (plan.segments[i].actualEndSec - requested[i]) <= 90);
            }

            std::vector<double> ramp;
            for (const auto& e : plan.entries)
                if (e.segmentIndex == 2)
                    ramp.push_back (e.effectiveBpm);

            expect (ramp.size() >= 2);
            for (size_t i = 1; i < ramp.size(); ++i)
                expect (ramp[i] >= ramp[i - 1] - 0.5);
            expect (ramp.back() - ramp.front() > 0);
            expect (! hasWarning (plan, PlanWarning::Code::boundaryOff));
        }

        beginTest ("3. trimming up to 45 s lands boundaries within 10 s, every seed");
        for (auto seed : seeds)
        {
            const auto plan = planMix (withTrim (segmented (seed), 45), catalog());
            expectContiguous (plan);
            for (const auto& s : plan.segments)
                expect (std::abs (s.actualEndSec - s.requestedEndSec) <= 10, "seed " + juce::String (seed));
            for (const auto& e : plan.entries)
            {
                expectEquals (e.cueInSec, 0.0);
                expect (e.track->durationSec - e.cueOutSec <= 45);
                expect (e.cueOutSec > 0);
            }
        }

        beginTest ("3b. keeps tracks that set up the next boundary when a segment style is scarce");
        {
            auto spec = withTrim (withSegments (makeSpec ({ "house", "nu disco" }),
                                                { seg (10, BpmSpec::fixed (118)), seg (15, BpmSpec::ramp (124, 128), { "deep house" }) }), 45);
            const auto plan = planMix (spec, catalog());
            for (const auto& s : plan.segments)
                expect (std::abs (s.actualEndSec - s.requestedEndSec) <= 10);
            expect (! hasWarning (plan, PlanWarning::Code::boundaryOff));
        }

        beginTest ("4. drum and bass hears half-tempo readings at double time");
        {
            int doubled = 0;
            for (auto seed : seeds)
            {
                const auto plan = planMix (withRange (makeSpec ({ "drum and bass" }, seed), 170, 176), catalog());
                for (const auto& e : plan.entries)
                {
                    expect (e.effectiveBpm >= 170 && e.effectiveBpm <= 176);
                    expectEquals (e.effectiveBpm, e.track->bpm->bpm * e.tempoFactor);
                    if (juce::exactlyEqual (e.tempoFactor, 2.0))
                    {
                        ++doubled;
                        expect (e.track->bpm->bpm < 90);
                    }
                }
            }
            expect (doubled > 0);
        }

        beginTest ("4b. a track read at 87 BPM plays as 174");
        {
            const auto plan = planMix (withMinutes (withRange (makeSpec ({ "drum and bass" }), 170, 176), 5),
                                       { track ("half", 300, { "drum and bass" }, 87.0) });
            expectEquals ((int) plan.entries.size(), 1);
            expectEquals (plan.entries[0].effectiveBpm, 174.0);
            expectEquals (plan.entries[0].tempoFactor, 2.0);
        }

        beginTest ("5. refuses an invalid spec");
        {
            auto threw = false;
            try
            {
                planMix (withSegments (withRange (makeSpec ({}), 120, 128), { seg (10, BpmSpec::fixed (140)) }), catalog());
            }
            catch (const std::invalid_argument& e)
            {
                threw = juce::String (e.what()).contains ("Segment 1");
            }
            expect (threw);
        }

        beginTest ("6. relaxes step by step when a style is scarce");
        {
            const auto plan = planMix (withSegments (makeSpec ({ "vallenato" }), { seg (20, BpmSpec::fixed (150)) }), catalog());
            expect (! plan.entries.empty());
            expect (! plan.relaxations.isEmpty());
            expectEquals (countWarnings (plan, PlanWarning::Code::relaxed), plan.relaxations.size());
            expectEquals (plan.relaxations[0], juce::String ("tolerance-5"));
        }

        beginTest ("6b. a partial plan when nothing fits, without failing");
        {
            const auto plan = planMix (withSegments (makeSpec ({ "salsa" }), { seg (20, BpmSpec::fixed (180)) }), catalog());
            expect (plan.entries.empty());
            expect (hasWarning (plan, PlanWarning::Code::incomplete));
        }

        beginTest ("7. same input and seed, same plan; another seed, another plan");
        {
            const auto spec = segmented (7);
            expect (planMix (spec, catalog()) == planMix (spec, catalog()));
            auto other = spec;
            other.seed = 8;
            expect (ids (planMix (other, catalog())) != ids (planMix (spec, catalog())));
        }

        beginTest ("8. replans from minute 20 with 400 tracks in under a second");
        {
            const auto pool = syntheticCatalog (3, { { "techno", 400, 124, 140, 300, 480, 80 } });
            const auto spec = withMinutes (withRange (makeSpec ({ "techno" }), 125, 135), 90);
            const auto original = planMix (spec, pool);
            LiveChanges changes;
            changes.excludeIds.add (original.entries.back().track->id);

            const auto started = std::chrono::steady_clock::now();
            const auto replanned = replanMix (spec, pool, original, 1200, changes);
            const auto ms = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - started).count();
            expect (ms < 1000, juce::String (ms) + " ms");

            size_t kept = 0;
            for (const auto& e : original.entries)
                if (e.startSec < 1200)
                    ++kept;

            for (size_t i = 0; i < kept; ++i)
                expect (replanned.entries[i] == original.entries[i]);
            expectContiguous (replanned);
            expect (std::abs (sessionEnd (replanned) - 5400) <= 90);
        }

        beginTest ("never uses excluded tracks");
        {
            const auto spec = withMinutes (withRange (makeSpec ({ "techno" }), 125, 132), 60);
            PlannerOptions options;
            options.excludeIds = ids (planMix (spec, catalog()));
            for (const auto& id : ids (planMix (spec, catalog(), options)))
                expect (! options.excludeIds.contains (id));
        }

        beginTest ("leaves out tracks without BPM and says so");
        {
            auto pool = catalog();
            auto noBpm = std::make_shared<CandidateTrack> (*pool[0]);
            noBpm->id = "nobpm";
            noBpm->bpm.reset();
            pool.push_back (noBpm);
            const auto plan = planMix (withMinutes (makeSpec ({ "techno" }), 30), pool);
            auto found = false;
            for (const auto& w : plan.warnings)
                found = found || (w.code == PlanWarning::Code::missingBpm && w.message == "1 track without a known BPM was left out.");
            expect (found);
        }

        beginTest ("honours the styles of each segment");
        {
            const auto plan = planMix (withSegments (makeSpec ({}), { seg (20, BpmSpec::fixed (120), { "deep house" }),
                                                                      seg (20, BpmSpec::fixed (128), { "techno" }) }), catalog());
            expect (! plan.entries.empty());
            for (const auto& e : plan.entries)
                expect (e.track->styles.contains (e.segmentIndex == 0 ? "deep house" : "techno"));
        }

        beginTest ("keeps the native tempo without half and double time");
        {
            auto spec = withRange (makeSpec ({ "drum and bass" }), 170, 176);
            spec.allowHalfDouble = false;
            for (const auto& e : planMix (spec, catalog()).entries)
                expectEquals (e.tempoFactor, 1.0);
        }

        beginTest ("plans continuous sessions over the horizon");
        {
            PlannerOptions options;
            options.horizonSec = 1800;
            const auto plan = planMix (infinite (makeSpec ({ "techno" })), catalog(), options);
            expect (plan.infinite);
            expectEquals (plan.durationSec, 1800.0);
            expect (hasWarning (plan, PlanWarning::Code::horizon));
            expect (std::abs (sessionEnd (plan) - 1800) <= 90);
        }

        beginTest ("follows a styles-only session around the pool's tempo");
        {
            const auto plan = planMix (withMinutes (makeSpec ({ "reggaeton" }), 30), catalog());
            expect (plan.entries.size() > 5);
            for (const auto& e : plan.entries)
            {
                expect (e.track->styles.contains ("reggaeton"));
                expect (e.effectiveBpm >= 85 && e.effectiveBpm <= 103);
            }
        }

        beginTest ("validation: the segment outside the overall range");
        {
            const auto v = validateSpec (withSegments (withRange (makeSpec ({}), 120, 128), { seg (10, BpmSpec::fixed (140)) }));
            expectEquals ((int) v.errors.size(), 1);
            expectEquals (v.errors[0].field, juce::String ("plan"));
            expectEquals (v.errors[0].message, juce::String ("Segment 1: 140 BPM is outside the overall range 120-128."));

            const auto both = validateSpec (withSegments (withRange (makeSpec ({}), 120, 128),
                                                          { seg (10, BpmSpec::fixed (122)), seg (5, BpmSpec::ramp (124, 130)), seg (5, BpmSpec::range (118, 126)) }));
            expectEquals ((int) both.errors.size(), 2);
            expect (both.errors[0].message.contains ("Segment 2: 130 BPM"));
            expect (both.errors[1].message.contains ("Segment 3: 118 BPM"));
        }

        beginTest ("validation: at least one input, length, short segments and limits");
        {
            expectEquals (validateSpec (makeSpec ({})).errors[0].field, juce::String ("spec"));
            expect (validateSpec (withSegments (makeSpec ({}), { seg (10, BpmSpec::fixed (120), { "house" }) })).errors.empty());
            expectEquals (validateSpec (withMinutes (withSegments (makeSpec ({}), { seg (10, BpmSpec::fixed (120)) }), 60)).errors[0].field,
                          juce::String ("duration"));

            const auto shortOne = validateSpec (withSegments (makeSpec ({}), { seg (10, BpmSpec::fixed (120)), seg (1.5, BpmSpec::fixed (124)) }));
            expect (shortOne.errors.empty());
            expectEquals ((int) shortOne.warnings.size(), 1);
            expect (shortOne.warnings[0].code == PlanWarning::Code::shortSegment);
            expectEquals (shortOne.warnings[0].segmentIndex, 1);

            expectEquals (validateSpec (withMinutes (makeSpec ({ "techno" }), 13 * 60)).errors[0].field, juce::String ("duration"));
            expectEquals (validateSpec (withTrim (makeSpec ({ "techno" }), 240)).errors[0].field, juce::String ("trim"));
            expectEquals (validateSpec (withCrossfade (makeSpec ({ "techno" }), 45)).errors[0].field, juce::String ("crossfade"));
        }

        beginTest ("relaxation steps in order");
        {
            auto spec = makeSpec ({ "techno" });
            spec.allowHalfDouble = false;
            juce::StringArray stepIds;
            for (const auto& step : relaxationSteps (spec))
                stepIds.add (step.id);
            expectEquals (stepIds.joinIntoString ("|"), juce::String ("tolerance-5|tolerance-8|halftime|neighbor-styles|artist-gap-2"));
        }
    }
};

static AutoDjPlannerTests autoDjPlannerTests;

//==============================================================================
class AutoDjLiveTests final : public juce::UnitTest
{
public:
    AutoDjLiveTests() : juce::UnitTest ("AlbumWall live changes", "FluidoDJ") {}

    void expectContiguous (const MixPlan& plan)
    {
        for (size_t i = 1; i < plan.entries.size(); ++i)
            expectWithinAbsoluteError (plan.entries[i].startSec, entrySlotEnd (plan.entries[i - 1], plan.crossfadeSec), 1e-6);
    }

    void runTest() override
    {
        const auto crossfaded = withCrossfade (segmented(), 8);

        beginTest ("replanning keeps what played and the pinned tracks, and drops removed ones");
        {
            const auto original = planMix (crossfaded, catalog());
            expect (original.entries.size() > 6);
            auto withPin = original;
            withPin.entries[6].pinned = true;
            const auto pinned = original.entries[6];
            const auto vetoed = original.entries[3].track->id;

            LiveChanges changes;
            changes.excludeIds.add (vetoed);
            const auto replanned = replanAfter (crossfaded, catalog(), withPin, 1, changes);
            const auto before = ids (original), after = ids (replanned);
            expectEquals (after[0], before[0]);
            expectEquals (after[1], before[1]);
            expect (! after.contains (vetoed));

            const auto kept = std::find_if (replanned.entries.begin(), replanned.entries.end(),
                                            [&] (const PlanEntry& e) { return e.track->id == pinned.track->id; });
            expect (kept != replanned.entries.end());
            if (kept != replanned.entries.end())
            {
                expect (kept->pinned);
                expect (std::abs (kept->startSec - pinned.startSec) < 240);
            }

            std::set<juce::String> unique (after.begin(), after.end());
            expectEquals ((int) unique.size(), after.size());
            expectContiguous (replanned);
            for (const auto& s : replanned.segments)
                expect (std::abs (s.actualEndSec - s.requestedEndSec) <= 90);
        }

        beginTest ("a changed spec applies to what has not played yet");
        {
            const auto original = planMix (crossfaded, catalog());
            const auto changed = withSegments (withCrossfade (makeSpec ({ "house", "nu disco" }), 8),
                                               { seg (10, BpmSpec::fixed (118)), seg (20, BpmSpec::fixed (126)), seg (20, BpmSpec::fixed (128)) });
            const auto replanned = replanAfter (changed, catalog(), original, 1);
            expectEquals (ids (replanned)[0], ids (original)[0]);
            expectEquals (ids (replanned)[1], ids (original)[1]);
            expectEquals (replanned.durationSec, 3000.0);
            int late = 0;
            for (const auto& e : replanned.entries)
                if (e.startSec > 1900)
                {
                    ++late;
                    expect (e.effectiveBpm > 123);
                }
            expect (late > 0);
        }

        beginTest ("with nothing played, everything but the pins is planned again");
        {
            const auto original = planMix (crossfaded, catalog());
            auto pinned = original;
            for (size_t i = 0; i < pinned.entries.size(); ++i)
                pinned.entries[i].pinned = i == 0;

            auto reseeded = crossfaded;
            reseeded.seed = 7;
            const auto replanned = replanAfter (reseeded, catalog(), pinned, -1);
            expectEquals (ids (replanned)[0], ids (original)[0]);
            auto restBefore = ids (original), restAfter = ids (replanned);
            restBefore.remove (0);
            restAfter.remove (0);
            expect (restBefore != restAfter);
        }

        beginTest ("Otra: a similar track in one slot, the rest stays");
        {
            const auto spec = withCrossfade (withMinutes (withRange (makeSpec ({ "techno" }), 125, 132), 45), 8);
            const auto original = planMix (spec, catalog());
            const auto target = original.entries[4];
            const auto swapped = swapEntry (spec, catalog(), original, 4, 1);
            const auto before = ids (original), after = ids (swapped);

            expect (! after.contains (target.track->id));
            juce::StringArray others (before);
            others.remove (4);
            juce::StringArray stillThere;
            for (const auto& id : after)
                if (others.contains (id))
                    stillThere.add (id);
            expect (stillThere == others);

            int replacements = 0;
            for (const auto& e : swapped.entries)
                if (! before.contains (e.track->id))
                {
                    ++replacements;
                    expect (std::abs (e.effectiveBpm - target.effectiveBpm) / target.effectiveBpm < 0.05);
                }
            expect (replacements >= 1);
            expectContiguous (swapped);
        }

        beginTest ("Otra refuses what has already played");
        {
            const auto spec = withMinutes (withRange (makeSpec ({ "techno" }), 125, 132), 30);
            const auto original = planMix (spec, catalog());
            expect (swapEntry (spec, catalog(), original, 1, 2) == original);
        }

        beginTest ("a continuous session plans further without touching what is planned");
        {
            const auto spec = withCrossfade (infinite (makeSpec ({ "techno" })), 8);
            PlannerOptions options;
            options.horizonSec = 1800;
            const auto first = planMix (spec, catalog(), options);
            const auto extended = extendPlan (spec, catalog(), first, 1800);
            expectEquals (extended.durationSec, 3600.0);
            auto head = ids (extended);
            head.removeRange ((int) first.entries.size(), head.size());
            expect (head == ids (first));
            expect (extended.entries.size() > first.entries.size());
            expect (std::abs (entrySlotEnd (extended.entries.back(), 8) - 3600) <= 90);
        }

        beginTest ("manual BPM and key win, and make tracks without BPM usable");
        {
            auto noBpm = std::make_shared<CandidateTrack> (*catalog()[0]);
            noBpm->id = "x";
            noBpm->bpm.reset();

            BpmOverrides overrides;
            overrides[catalog()[0]->id] = { 131, {} };
            overrides["x"] = { 128, MusicalKey::parse ("8A") };
            const auto out = applyOverrides ({ catalog()[0], noBpm, catalog()[1] }, overrides, "2026-10-01T00:00:00.000Z");

            expectEquals (out[0]->bpm->bpm, 131.0);
            expectEquals (out[0]->bpm->source, juce::String ("manual"));
            expectEquals (out[0]->bpm->confidence, 1.0);
            expect (out[0]->bpm->key == catalog()[0]->bpm->key);
            expect (*out[1]->bpm == BpmInfo { 128, MusicalKey::parse ("8A"), "manual", 1.0, false, "2026-10-01T00:00:00.000Z" });
            expect (out[2] == catalog()[1]);
        }

        beginTest ("the timeline overlaps consecutive tracks by the crossfade");
        {
            MixPlan plan;
            plan.crossfadeSec = 8;
            for (int i = 0; i < 3; ++i)
            {
                PlanEntry e;
                e.track = track ("t" + juce::String (i), 200, {}, 120.0);
                e.startSec = i * 192;
                e.cueOutSec = 200;
                plan.entries.push_back (e);
            }
            const auto items = playbackTimeline (plan);
            const double expected[3][4] { { 0, 200, 0, 8 }, { 192, 392, 8, 8 }, { 384, 584, 8, 8 } };
            for (int i = 0; i < 3; ++i)
            {
                expectEquals (items[(size_t) i].startSec, expected[i][0]);
                expectEquals (items[(size_t) i].endSec, expected[i][1]);
                expectEquals (items[(size_t) i].fadeInSec, expected[i][2]);
                expectEquals (items[(size_t) i].fadeOutSec, expected[i][3]);
            }
        }

        beginTest ("at most two tracks sound at once, never longer than the crossfade");
        {
            const auto simulate = [] (const MixPlan& p, int& together, double& longest)
            {
                const auto items = playbackTimeline (p);
                together = 0;
                longest = 0;
                double current = 0;
                for (double t = 0; ! items.empty() && t < items.back().endSec; t += 0.5)
                {
                    int sounding = 0;
                    for (const auto& i : items)
                        if (t >= i.startSec && t < i.endSec)
                            ++sounding;
                    together = std::max (together, sounding);
                    if (sounding > 1) { current += 0.5; longest = std::max (longest, current); }
                    else current = 0;
                }
            };

            int together = 0;
            double longest = 0;
            simulate (planMix (withCrossfade (withMinutes (withRange (makeSpec ({ "techno" }), 125, 132), 30), 12), catalog()), together, longest);
            expectEquals (together, 2);
            expect (longest <= 12);
            simulate (planMix (withMinutes (withRange (makeSpec ({ "techno" }), 125, 132), 30), catalog()), together, longest);
            expectEquals (together, 1);
        }

        beginTest ("segment ends stay right once tracks overlap");
        for (juce::uint32 seed : { 1u, 2u, 3u })
        {
            const auto p = planMix (withCrossfade (segmented (seed), 10), catalog());
            expectEquals (p.crossfadeSec, 10.0);
            for (size_t i = 0; i < p.entries.size(); ++i)
            {
                if (i > 0)
                    expectWithinAbsoluteError (p.entries[i].startSec, entrySlotEnd (p.entries[i - 1], 10), 1e-6);
                expectEquals (p.entries[i].cueOutSec, p.entries[i].track->durationSec);
            }
            for (const auto& s : p.segments)
                expect (std::abs (s.actualEndSec - s.requestedEndSec) <= 90);
            const auto items = playbackTimeline (p);
            for (size_t i = 0; i < items.size(); ++i)
                expectWithinAbsoluteError (items[i].startSec, p.entries[i].startSec, 1e-6);
        }

        beginTest ("equal-power crossfade");
        for (auto p : { 0.0, 0.25, 0.5, 1.0 })
        {
            const auto g = crossfadeGains (p);
            expectWithinAbsoluteError (g.out * g.out + g.in * g.in, 1.0, 1e-9);
        }
        expectEquals (crossfadeGains (-1).out, 1.0);
        expectWithinAbsoluteError (crossfadeGains (0.5).out, std::sqrt (0.5), 1e-9);
    }
};

static AutoDjLiveTests autoDjLiveTests;

//==============================================================================
class AutoDjSessionTests final : public juce::UnitTest
{
public:
    AutoDjSessionTests() : juce::UnitTest ("AlbumWall session", "FluidoDJ") {}

    void runTest() override
    {
        const auto spec = withMinutes (withRange (makeSpec ({ "techno" }, 3), 124, 130), 40);

        /** The catalogue with audio, from "Audius" and "local" in turns. */
        TrackPool withAudio;
        for (size_t i = 0; i < catalog().size(); ++i)
        {
            auto t = std::make_shared<CandidateTrack> (*catalog()[i]);
            t->provider = i % 2 == 0 ? "audius" : "local";
            withAudio.push_back (t);
        }

        beginTest ("a track that fails is replaced by a similar playable one, and removed");
        {
            AutoDjSession session;
            session.start (spec, withAudio);
            const auto before = session.getPlan();
            const auto failed = before.entries[2];
            expect (session.replaceUnplayable (2));
            const auto& after = session.getPlan();
            expect (after.entries[2].track->id != failed.track->id);
            expect (after.entries[2].track->playable);
            expect (std::abs (after.entries[2].targetBpm - failed.targetBpm) < 1);
            expect (session.getRemoved() == juce::StringArray { failed.track->id });
            expect (after.entries[0] == before.entries[0] && after.entries[1] == before.entries[1]);
            expectEquals (after.entries[3].track->id, before.entries[3].track->id);
            expect (! ids (after).contains (failed.track->id));
        }

        beginTest ("only tracks with audio replace it");
        {
            TrackPool mixed;
            for (size_t i = 0; i < withAudio.size(); ++i)
            {
                auto t = std::make_shared<CandidateTrack> (*withAudio[i]);
                t->playable = i % 3 == 0;
                mixed.push_back (t);
            }
            AutoDjSession session;
            session.start (spec, mixed);
            expect (session.replaceUnplayable (1));
            expect (session.getPlan().entries[1].track->playable);
        }

        beginTest ("nothing when no track fits");
        {
            TrackPool silent;
            for (const auto& t : withAudio)
            {
                auto copy = std::make_shared<CandidateTrack> (*t);
                copy->playable = false;
                silent.push_back (copy);
            }
            AutoDjSession session;
            session.start (spec, silent);
            const auto before = session.getPlan();
            expect (! session.replaceUnplayable (1));
            expect (session.getPlan() == before);
            expect (! session.replaceUnplayable (999));
        }

        beginTest ("Quitar, Otra and Recuperar");
        {
            AutoDjSession session;
            session.start (spec, catalog());
            const auto removedId = session.getPlan().entries[3].track->id;
            session.remove (3, 1);
            expect (! ids (session.getPlan()).contains (removedId));
            expect (session.getRemoved().contains (removedId));

            const auto swappedId = session.getPlan().entries[4].track->id;
            session.swap (4, 1);
            expect (! ids (session.getPlan()).contains (swappedId));
            expectEquals (session.getRemoved().size(), 2);

            session.restoreRemoved (1);
            expect (session.getRemoved().isEmpty());
        }

        beginTest ("tracks removed from the collection leave the plan, the one playing stays");
        {
            AutoDjSession session;
            session.start (spec, catalog());
            const auto before = session.getPlan();
            const auto playingId = before.entries[1].track->id;
            const auto laterId = before.entries[4].track->id;
            session.dropTracks ({ playingId, laterId }, 1);
            const auto& after = session.getPlan();
            expectEquals (after.entries[1].track->id, playingId);
            expect (! ids (after).contains (laterId));
            for (const auto& t : session.getPool())
                expect (t->id != playingId && t->id != laterId);

            session.restoreRemoved (1); // "Recuperar" doesn't bring them back
            expect (! ids (session.getPlan()).contains (laterId));
        }

        beginTest ("Fijar keeps a track when the form changes");
        {
            AutoDjSession session;
            session.start (spec, catalog());
            session.togglePin (5);
            const auto pinnedId = session.getPlan().entries[5].track->id;
            auto changed = spec;
            changed.seed = 99;
            session.apply (changed, {}, 0);
            expect (ids (session.getPlan()).contains (pinnedId));
        }

        beginTest ("a BPM set by hand reaches the plan, and goes away again");
        {
            AutoDjSession session;
            session.start (spec, catalog());
            const auto id = session.getPlan().entries[0].track->id;
            const auto bpm = session.getPlan().entries[0].track->bpm->bpm;
            session.setOverride (id, { bpm + 0.5, {} }, 0);
            expectEquals (session.getPlan().entries[0].track->bpm->bpm, bpm + 0.5);
            expectEquals (session.getPlan().entries[0].track->bpm->source, juce::String ("manual"));
            session.clearOverride (id, 0);
            expectEquals (session.getPlan().entries[0].track->bpm->bpm, bpm);
        }

        beginTest ("analysed tracks join the plan");
        {
            TrackPool pool { track ("a", 300, { "techno" }), track ("b", 300, { "techno" }) };
            auto other = std::make_shared<CandidateTrack> (*pool[1]);
            other->artists = { "Other" };
            pool[1] = other;

            AutoDjSession session;
            session.start (withMinutes (makeSpec ({ "techno" }), 10), pool);
            expect (session.getPlan().entries.empty());
            session.addAnalyses ({ { "a", { 128, {}, 0.9, 0.0, "2026-12-01T00:00:00Z" } },
                                   { "b", { 128.5, {}, 0.9, 0.0, "2026-12-01T00:00:00Z" } } }, -1);
            expectEquals ((int) session.getPlan().entries.size(), 2);
        }

        beginTest ("a continuous session extends when its end gets near");
        {
            AutoDjSession session;
            session.start (infinite (makeSpec ({ "techno" })), catalog());
            const auto first = session.getPlan().durationSec;
            expect (! session.extendIfNeeded (0));
            expect (session.extendIfNeeded (first - 600));
            expectEquals (session.getPlan().durationSec, first + AutoDjSession::extendBySec);
        }
    }
};

static AutoDjSessionTests autoDjSessionTests;

//==============================================================================
class AutoDjTransitionTests final : public juce::UnitTest
{
public:
    AutoDjTransitionTests() : juce::UnitTest ("AlbumWall transitions", "FluidoDJ") {}

    static BeatGrid grid (double bpm, double beatSec = 0.0, double toSec = 400.0)
    {
        BeatGrid g;
        g.bpm = bpm;
        g.beatSec = beatSec;
        g.fromSec = 0.0;
        g.toSec = toSec;
        return g;
    }

    /** Outgoing track at 100 s, audible until 300 s; incoming audible from 2 s, 300 s long. */
    static TransitionContext context (std::optional<BeatGrid> outGrid = {}, juce::StringArray outStyles = {},
                                      std::optional<BeatGrid> inGrid = {}, juce::StringArray inStyles = {},
                                      bool match = false)
    {
        TransitionContext ctx;
        ctx.out.position = 100;
        ctx.out.rate = 1;
        ctx.out.end = 300;
        ctx.out.grid = outGrid;
        ctx.out.styles = outStyles;
        ctx.in.start = 2;
        ctx.in.end = 300;
        ctx.in.grid = inGrid;
        ctx.in.styles = inStyles;
        ctx.fadeSec = 8;
        if (match && outGrid.has_value() && inGrid.has_value())
            ctx.match = matchBeats (*outGrid, ctx.out.rate, *inGrid);
        return ctx;
    }

    using K = TransitionKind;

    void runTest() override
    {
        beginTest ("beat math: phases wrap to half a beat either way");
        expectWithinAbsoluteError (wrapBeats (0.25), 0.25, 1e-9);
        expectWithinAbsoluteError (wrapBeats (0.75), -0.25, 1e-9);
        expectWithinAbsoluteError (wrapBeats (-1.1), -0.1, 1e-9);
        expectWithinAbsoluteError (wrapBeats (0.5), -0.5, 1e-9);

        beginTest ("beat math: a grid holds a little beyond where it was measured");
        {
            auto g = grid (120, 0);
            g.fromSec = 100;
            g.toSec = 130;
            expect (gridCovers (g, 95));
            expect (gridCovers (g, 139));
            expect (! gridCovers (g, 80));
        }

        beginTest ("beat math: tempo match within 8 %, half and double time allowed");
        {
            expectWithinAbsoluteError (matchBeats (grid (128), 1, grid (125))->rate, 1.024, 1e-9);
            expectWithinAbsoluteError (matchBeats (grid (128), 1.02, grid (128))->rate, 1.02, 1e-9);
            const auto half = matchBeats (grid (174), 1, grid (87, 0.3));
            expectWithinAbsoluteError (half->rate, 1.0, 1e-9);
            expectWithinAbsoluteError (half->periodSec, 60.0 / 174, 1e-9);
            expectWithinAbsoluteError (matchBeats (grid (85), 1, grid (172))->periodSec, 60.0 / 86, 1e-9);
            expect (! matchBeats (grid (128), 1, grid (110)).has_value());
        }

        beginTest ("beat math: the incoming grid moves half a beat when it sat on off-beats");
        {
            const auto pattern = [] (bool offbeat)
            {
                std::vector<double> p (48, 0.0);
                const auto set = [&p] (int b, int step) { p[(size_t) (b * 16 + step)] = 1.0; };
                if (offbeat) { set (0, 8); set (1, 8); set (2, 0); }
                else         { set (0, 0); set (1, 0); set (2, 8); }
                return p;
            };
            auto out = grid (128, 0, 60);
            out.pattern = pattern (false);
            auto same = grid (128, 1, 60);
            same.pattern = pattern (false);
            auto flipped = grid (128, 1, 60);
            flipped.pattern = pattern (true);
            expectWithinAbsoluteError (matchBeats (out, 1, same)->anchorSec, 1.0, 1e-9);
            expectWithinAbsoluteError (matchBeats (out, 1, flipped)->anchorSec, 1.0 + 60.0 / 128 / 2, 1e-9);
        }

        beginTest ("beat math: phase error in wall-clock seconds, and the first in-phase start");
        {
            const auto out = grid (120, 0.1, 60);
            const auto match = *matchBeats (out, 1, grid (120, 0.2, 60));
            expectWithinAbsoluteError (phaseErrorSec (out, 1, 10.1, match, 5.2), 0.0, 1e-9);
            expectWithinAbsoluteError (phaseErrorSec (out, 1, 10.1, match, 5.25), 0.05, 1e-9);
            expectWithinAbsoluteError (phaseErrorSec (out, 1, 10.1, match, 5.15), -0.05, 1e-9);
            expectWithinAbsoluteError (phaseErrorSec (out, 2, 10.1, match, 5.25), 0.025, 1e-9);

            const auto out2 = grid (128, 0.21, 60);
            const auto match2 = *matchBeats (out2, 1, grid (125, 0.37, 60));
            const auto start = alignedStart (out2, 187.3, match2, 12);
            expect (start >= 12);
            expect (start - 12 < match2.periodSec);
            expectWithinAbsoluteError (phaseErrorSec (out2, 1, 187.3, match2, start), 0.0, 1e-6);
        }

        beginTest ("preferred: fades when nothing is known");
        expect (preferredTransitions (context()) == std::vector<K> { K::fade });

        beginTest ("preferred: bass swap between four-on-the-floor tracks whose tempos match");
        expect (preferredTransitions (context (grid (124), { "tech house" }, grid (126), { "Techno" }, true))
                == std::vector<K> { K::bassSwap, K::phrase, K::fade });

        beginTest ("preferred: other matching tempos get a phrase mix");
        {
            auto songs = context (grid (96), { "reggaeton" }, grid (95), { "trap latino" }, true);
            expect (preferredTransitions (songs) == std::vector<K> { K::phrase, K::fade });
            songs.in.loud = 2.5;
            expect (preferredTransitions (songs) == std::vector<K> { K::phrase, K::cut, K::fade });
        }

        beginTest ("preferred: songs that do not match are cut when the next one starts strong");
        {
            auto base = context (grid (128), { "pop" }, grid (96), { "cumbia villera" });
            base.in.loud = 3;
            expect (preferredTransitions (base) == std::vector<K> { K::cut, K::fade });
            auto longIntro = base;
            longIntro.in.loud = 30;
            expect (preferredTransitions (longIntro) == std::vector<K> { K::fade });
            auto unknown = base;
            unknown.in.styles.clear();
            expect (preferredTransitions (unknown) == std::vector<K> { K::fade });
            auto dance = base;
            dance.out.styles = { "techno" };
            expect (preferredTransitions (dance) == std::vector<K> { K::fade });
        }

        beginTest ("preferred: the catalogue's families count too");
        {
            expect (preferredTransitions (context (grid (124), { "Organic House" }, grid (125), { "Hardgroove" }, true))[0] == K::bassSwap);
            auto songs = context (grid (128), { "RKT" }, grid (96), { "Afrobeats" });
            songs.in.loud = 2;
            expect (preferredTransitions (songs) == std::vector<K> { K::cut, K::fade });
        }

        beginTest ("fade: drops the outgoing track over the crossfade, the next one comes in at full volume");
        {
            const auto s = buildScript (K::fade, context());
            expect (s->kind == K::fade);
            expectEquals (s->endAt, 300.0);
            expectEquals (s->audibleAt, 298.0);
            expectEquals (s->beginAt, 296.5);
            expectEquals (s->inStart, 0.5);
            expectEquals (s->inRate, 1.0);
            expect (! s->matched);
            expectEquals ((int) s->steps.size(), 2);
            expectEquals (s->steps[0].at, 292.0);
            expect (s->steps[0].deck == DeckRole::out && juce::exactlyEqual (s->steps[0].gain->to, 0.0) && juce::exactlyEqual (s->steps[0].gain->sec, 8.0)
                    && s->steps[0].gain->curve == GainCurve::fadeOut);
            expectEquals (s->steps[1].at, 298.0);
            expect (s->steps[1].deck == DeckRole::in && juce::exactlyEqual (s->steps[1].gain->to, 1.0));
            expectWithinAbsoluteError (s->steps[1].gain->sec, 0.02, 1e-12);
        }

        beginTest ("fade: on a beat of the outgoing track and the first beat of the next one");
        {
            const auto s = buildScript (K::fade, context (grid (120, 0.1), {}, grid (90, 0.3)));
            expectWithinAbsoluteError (s->endAt, 299.6, 1e-6);
            expectWithinAbsoluteError (s->audibleAt, 297.6, 1e-6);
            expectWithinAbsoluteError (s->inStart, 2.3 - 1.5, 1e-6);
        }

        beginTest ("cut: an instant switch on the last loud beat, in where the next track gets loud");
        {
            auto ctx = context (grid (120, 0), {}, grid (100, 0.2));
            ctx.in.loud = 6.1;
            const auto s = buildScript (K::cut, ctx);
            expectWithinAbsoluteError (s->endAt, 300.0, 1e-6);
            expectWithinAbsoluteError (s->audibleAt, 300.0, 1e-6);
            expectWithinAbsoluteError (s->inStart + 1.5, 6.2, 1e-6);
            expect (s->steps[0].deck == DeckRole::out && juce::exactlyEqual (s->steps[0].gain->to, 0.0) && juce::exactlyEqual (s->steps[0].at, s->endAt));
            expect (s->steps[1].deck == DeckRole::in && juce::exactlyEqual (s->steps[1].gain->to, 1.0) && juce::exactlyEqual (s->steps[1].at, s->endAt));
        }

        beginTest ("bass swap: 4 silent bars, 8 without the incoming bass, swap, 8 to fade out");
        {
            const auto s = buildScript (K::bassSwap, context (grid (125, 0), {}, grid (124, 0.1), {}, true));
            const auto beat = 60.0 / 125;
            const auto x = 300.0 - std::fmod (300.0, beat);
            expect (s->kind == K::bassSwap && s->inLowCut && s->matched);
            expectWithinAbsoluteError (s->inRate, 125.0 / 124, 1e-9);
            expectWithinAbsoluteError (s->beginAt, x - 80 * beat, 1e-6);
            expectWithinAbsoluteError (s->audibleAt, x - 64 * beat, 1e-6);
            expectWithinAbsoluteError (s->endAt, x, 1e-6);

            std::vector<const Step*> swaps;
            for (const auto& step : s->steps)
                if (step.lowCut.has_value())
                    swaps.push_back (&step);
            expectEquals ((int) swaps.size(), 2);
            expect (swaps[0]->deck == DeckRole::out && *swaps[0]->lowCut);
            expect (swaps[1]->deck == DeckRole::in && ! *swaps[1]->lowCut);
            expectWithinAbsoluteError (swaps[0]->at, x - 32 * beat, 1e-6);

            const auto fadeOut = std::find_if (s->steps.begin(), s->steps.end(),
                                               [] (const Step& st) { return st.deck == DeckRole::out && st.gain.has_value() && juce::exactlyEqual (st.gain->to, 0.0); });
            expectWithinAbsoluteError (fadeOut->at, x - 16 * beat, 1e-6);
            expectWithinAbsoluteError (fadeOut->gain->sec, 16 * beat, 1e-6);
        }

        beginTest ("phrase: 4 silent bars, 8 together, one bar to mix out");
        {
            const auto s = buildScript (K::phrase, context (grid (100, 0), {}, grid (100, 0), {}, true));
            expectWithinAbsoluteError (s->beginAt, 300 - 52 * 0.6, 1e-6);
            expectWithinAbsoluteError (s->audibleAt, 300 - 36 * 0.6, 1e-6);
            expect (! s->inLowCut);
        }

        beginTest ("no beatmix that would take more than half of a short incoming track");
        {
            auto ctx = context (grid (125, 0), {}, grid (125, 0), {}, true);
            ctx.in.end = 60;
            expect (! buildScript (K::bassSwap, ctx).has_value());
            expect (buildScript (K::phrase, ctx).has_value());
        }

        beginTest ("the best transition that still fits");
        {
            const auto dance = context (grid (125, 0), { "house" }, grid (125, 0), { "house" }, true);
            expect (planTransition (dance).kind == K::bassSwap);
            auto late = dance;
            late.out.position = 300 - 60 * 0.48;
            expect (planTransition (late).kind == K::phrase);
            expect (firstAt (planTransition (late)) >= late.out.position);
        }

        beginTest ("the fade shortens when even it no longer fits");
        {
            auto ctx = context();
            ctx.out.position = 297;
            const auto s = planTransition (ctx);
            expect (s.kind == K::fade);
            expectEquals (s.steps[0].at, 297.0);
            expectEquals (s.steps[0].gain->sec, 3.0);
        }

        beginTest ("fade-out: bold at first, then slow");
        {
            expectEquals (fadeOutCurve (0), 1.0);
            expectWithinAbsoluteError (fadeOutCurve (0.1), 0.5, 1e-9);
            expect (fadeOutCurve (0.75) < 0.05);
            expectEquals (fadeOutCurve (1), 0.0);
            for (double p = 0; p < 1; p += 0.01)
                expect (fadeOutCurve (p + 0.01) <= fadeOutCurve (p) + 1e-12);
        }

        beginTest ("drop: from the next beat, 8 bars, a beat of silence before");
        {
            const auto g = grid (120, 0.1); // a beat every 0.5 s from 0.1 s
            const auto t = dropTiming ({ 50, 1, g, 0 }, 200);
            expectWithinAbsoluteError (t->startAt, 50.6, 1e-9);
            expectEquals (t->bars, 8);
            expectWithinAbsoluteError (t->dropAt, 50.6 + 32 * 0.5, 1e-9);
            expectWithinAbsoluteError (t->silenceAt, 50.6 + 31 * 0.5, 1e-9);

            expectEquals (dropTiming ({ 50, 1, g, 0 }, 57)->bars, 3);
            expect (! dropTiming ({ 50, 1, g, 0 }, 52).has_value());
        }

        beginTest ("drop: follows the catalogue tempo without a beat grid");
        {
            const auto t = dropTiming ({ 50, 1, {}, 100 }, 200);
            expectWithinAbsoluteError (t->startAt, 50.3, 1e-9);
            expectWithinAbsoluteError (t->dropAt - t->startAt, 32 * 0.6, 1e-9);
            expect (! dropTiming ({ 50, 1, {}, 0 }, 200).has_value());
        }

        beginTest ("drop in the same track: sweep and riser, silence, then it is back in full");
        {
            const auto t = *dropTiming ({ 50, 1, grid (120, 0.1), 0 }, 200);
            const auto steps = inTrackDropSteps (t, 1);
            expectEquals ((int) steps.size(), 3);
            expect (juce::exactlyEqual (steps[0].at, t.startAt) && juce::exactlyEqual (steps[1].at, t.silenceAt) && juce::exactlyEqual (steps[2].at, t.dropAt));
            expectEquals (steps[0].highPass->hz, 1200.0);
            expectWithinAbsoluteError (steps[0].highPass->sec, 15.5, 1e-9);
            expectWithinAbsoluteError (*steps[0].riserSec, 15.5, 1e-9);
            expectEquals (steps[1].gain->to, 0.0);
            expectEquals (steps[2].gain->to, 1.0);
            expectEquals (steps[2].highPass->hz, 10.0);
            expectEquals (steps[2].highPass->sec, 0.0);
        }

        beginTest ("drop into the next track: it lands at full volume on the drop");
        {
            auto ctx = context (grid (120, 0.1), {}, grid (100, 0.2));
            ctx.in.loud = 4.0;
            const auto t = *dropTiming ({ 50, 1, ctx.out.grid, 0 }, 200);
            const auto s = dropScript (ctx, t);
            expect (s.kind == K::drop);
            expectEquals (s.endAt, t.dropAt);
            expectEquals (s.audibleAt, t.dropAt);
            expect (s.steps.back().deck == DeckRole::in && juce::exactlyEqual (s.steps.back().gain->to, 1.0) && juce::exactlyEqual (s.steps.back().at, t.dropAt));
            expect (! buildScript (K::drop, ctx).has_value());
            // Without a first drop it comes in where it gets loud, on its beat (4.0 -> 3.8).
            expectWithinAbsoluteError (s.inStart + 1.5, 3.8, 1e-9);
        }

        beginTest ("drop into the next track: it lands on its first drop when it has one");
        {
            auto ctx = context (grid (120, 0.1), {}, grid (100, 0.2));
            ctx.in.loud = 4.0;
            ctx.in.drop = 61.37;
            const auto t = *dropTiming ({ 50, 1, ctx.out.grid, 0 }, 200);
            const auto s = dropScript (ctx, t);
            // Its position at the landing is the drop itself, after a silent lead.
            expectWithinAbsoluteError (s.inStart + (s.audibleAt - s.beginAt), 61.37, 1e-9);

            // A drop too close to the end, or before the start, is not used.
            ctx.in.drop = ctx.in.end - 30;
            expectWithinAbsoluteError (dropScript (ctx, t).inStart + 1.5, 3.8, 1e-9);
            ctx.in.drop = 1.0;
            expectWithinAbsoluteError (dropScript (ctx, t).inStart + 1.5, 3.8, 1e-9);
        }
    }
};

static AutoDjTransitionTests autoDjTransitionTests;

//==============================================================================
class AutoDjPlaylistTests : public juce::UnitTest
{
public:
    AutoDjPlaylistTests() : juce::UnitTest ("AutoDJ playlist only", "FluidoDJ") {}

    static TrackPtr make (const juce::String& id, double bpm, bool fallback, double durationSec = 360.0)
    {
        auto t = std::make_shared<CandidateTrack>();
        t->id = id;
        t->provider = "library";
        t->location = "synthetic:" + id;
        t->title = id;
        t->artists = { "Artist " + id };
        t->durationSec = durationSec;
        BpmInfo info;
        info.bpm = bpm;
        info.source = "synthetic";
        info.confidence = 1.0;
        t->bpm = info;
        t->fallback = fallback;
        return t;
    }

    static int countFallback (const MixPlan& plan)
    {
        return (int) std::count_if (plan.entries.begin(), plan.entries.end(), [] (const PlanEntry& e) { return e.track->fallback; });
    }

    void runTest() override
    {
        beginTest ("Every playlist track is planned before the Collection fills in");
        {
            TrackPool pool;
            for (int i = 0; i < 6; ++i)
                pool.push_back (make ("p" + juce::String (i), 126.0 + i * 0.5, false));
            for (int i = 0; i < 30; ++i)
                pool.push_back (make ("c" + juce::String (i), 126.0 + (i % 6) * 0.5, true));

            SessionSpec spec;
            spec.playlist = true;
            spec.durationSec = 3600.0;
            spec.shape = CurveShape::flat;
            spec.crossfadeSec = 8.0;

            for (auto seed : { 1u, 2u, 42u })
            {
                spec.seed = seed;
                const auto plan = planMix (spec, pool);
                int playlistTracks = 0;
                for (const auto& e : plan.entries)
                    playlistTracks += e.track->fallback ? 0 : 1;

                expectEquals (playlistTracks, 6);
                expect (countFallback (plan) > 0, "the hour is longer than the playlist: the Collection follows");
            }
        }

        beginTest ("A playlist that fills the session needs no stand-ins");
        {
            TrackPool pool;
            for (int i = 0; i < 20; ++i)
                pool.push_back (make ("p" + juce::String (i), 124.0 + (i % 4), false));
            for (int i = 0; i < 20; ++i)
                pool.push_back (make ("c" + juce::String (i), 124.0 + (i % 4), true));

            SessionSpec spec;
            spec.playlist = true;
            spec.durationSec = 1800.0;
            spec.shape = CurveShape::flat;
            spec.seed = 7;
            const auto plan = planMix (spec, pool);
            expect (! plan.entries.empty());
            expectEquals (countFallback (plan), 0);
        }

        beginTest ("Without a BPM the curve follows the playlist, not the Collection");
        {
            TrackPool pool;
            for (int i = 0; i < 8; ++i)
                pool.push_back (make ("p" + juce::String (i), 95.0 + (i % 3), false));
            for (int i = 0; i < 40; ++i)
                pool.push_back (make ("c" + juce::String (i), 128.0 + (i % 3), true));

            SessionSpec spec;
            spec.playlist = true;
            spec.durationSec = 2400.0;
            spec.shape = CurveShape::flat;
            spec.seed = 3;

            const auto curve = sessionCurve (spec, pool);
            expect (curve.at (600.0).ideal < 105.0);

            const auto plan = planMix (spec, pool);
            expect (! plan.entries.empty() && ! plan.entries.front().track->fallback);
        }

        beginTest ("Playlist tracks are not held to the BPM range; the Collection is");
        {
            TrackPool pool;
            for (int i = 0; i < 6; ++i)
                pool.push_back (make ("p" + juce::String (i), 133.5, false));
            for (int i = 0; i < 10; ++i)
                pool.push_back (make ("c" + juce::String (i), 133.5, true));

            SessionSpec spec;
            spec.playlist = true;
            spec.bpmRange = BpmBand { 125.0, 132.0 };
            spec.durationSec = 1800.0;
            spec.shape = CurveShape::flat;
            spec.bpmTolerancePct = 3.0;
            spec.seed = 5;

            const auto plan = planMix (spec, pool);
            expect (! plan.entries.empty());
            expectEquals (countFallback (plan), 0);
        }

        beginTest ("Styles filter the playlist: genre-less tracks stay, neighbours before the Collection");
        {
            const auto styled = [] (const TrackPtr& t, juce::StringArray st)
            {
                auto copy = std::make_shared<CandidateTrack> (*t);
                copy->styles = st;
                return TrackPtr (copy);
            };

            TrackPool pool;
            for (int i = 0; i < 3; ++i)
                pool.push_back (styled (make ("ph" + juce::String (i), 126.0, false), { "house" }));
            for (int i = 0; i < 3; ++i)
                pool.push_back (styled (make ("pt" + juce::String (i), 126.0, false), { "tech house" }));
            for (int i = 0; i < 2; ++i)
                pool.push_back (styled (make ("pn" + juce::String (i), 126.0, false), {}));
            for (int i = 0; i < 6; ++i)
                pool.push_back (styled (make ("pc" + juce::String (i), 126.0, false), { "cumbia" }));
            for (int i = 0; i < 30; ++i)
                pool.push_back (styled (make ("ch" + juce::String (i), 126.0, true), { "house" }));
            for (int i = 0; i < 30; ++i)
                pool.push_back (styled (make ("cc" + juce::String (i), 126.0, true), { "cumbia" }));

            SessionSpec spec;
            spec.playlist = true;
            spec.styles = { "house" };
            spec.durationSec = 3600.0;
            spec.shape = CurveShape::flat;

            for (auto seed : { 1u, 2u, 42u })
            {
                spec.seed = seed;
                const auto plan = planMix (spec, pool);
                std::set<juce::String> ids;
                for (const auto& e : plan.entries)
                    ids.insert (e.track->id);

                for (const auto& id : { "ph0", "ph1", "ph2", "pt0", "pt1", "pt2", "pn0", "pn1" })
                    expect (ids.count (id) == 1, juce::String ("planned: ") + id);
                for (const auto& e : plan.entries)
                {
                    expect (! e.track->id.startsWith ("pc") && ! e.track->id.startsWith ("cc"), "cumbia left out: " + e.track->id);
                    if (e.track->fallback)
                        expect (e.track->id.startsWith ("ch"));
                }
                expect (countFallback (plan) > 0, "the hour is longer than the filtered playlist");

                // Every playlist track comes before the first stand-in.
                auto seenFallback = false;
                for (const auto& e : plan.entries)
                {
                    expect (! (seenFallback && ! e.track->fallback), "playlist track after a stand-in");
                    seenFallback = seenFallback || e.track->fallback;
                }
            }
        }

        beginTest ("Tracks without a genre are not left out by the styles");
        {
            TrackPool pool;
            for (int i = 0; i < 12; ++i)
            {
                auto t = std::make_shared<CandidateTrack> (*make ("n" + juce::String (i), 128.0, false));
                t->styles = i < 6 ? juce::StringArray { "techno" } : juce::StringArray {};
                pool.push_back (t);
            }

            SessionSpec spec;
            spec.styles = { "techno" };
            spec.durationSec = 3600.0;
            spec.shape = CurveShape::flat;
            spec.seed = 9;
            const auto plan = planMix (spec, pool);
            int genreLess = 0;
            for (const auto& e : plan.entries)
                genreLess += e.track->styles.isEmpty() ? 1 : 0;
            expect (genreLess > 0);
        }

        beginTest ("Back to AlbumWall follows with a playlist track while there is one");
        {
            TrackPool pool { make ("close", 128.0, true), make ("listed", 124.0, false) };
            Heard heard;
            heard.bpm = 128.0;
            TargetPoint target { 128.0, 125.0, 131.0 };

            auto follower = chooseFollower (pool, heard, target, {}, true);
            expect (follower != nullptr && follower->id == "listed");

            follower = chooseFollower (pool, heard, target, { "listed" }, true);
            expect (follower != nullptr && follower->id == "close");
        }

        beginTest ("Tracks become stand-ins, or stop being one, when the playlists change");
        {
            TrackPool pool { make ("a", 126.0, false), make ("b", 126.0, false), make ("c", 126.0, false) };
            SessionSpec spec;
            spec.bpmRange = BpmBand { 124.0, 128.0 };
            spec.durationSec = 900.0;
            spec.shape = CurveShape::flat;
            spec.seed = 1;

            AutoDjSession session;
            session.start (spec, pool);

            const std::set<juce::String> ids { "a" };
            session.markFallback (&ids);
            for (const auto& t : session.getPool())
                expect (t->fallback == (t->id != "a"), t->id);

            session.markFallback (nullptr);
            for (const auto& t : session.getPool())
                expect (! t->fallback, t->id);
        }
    }
};

static AutoDjPlaylistTests autoDjPlaylistTests;

} // namespace bati::autodj
