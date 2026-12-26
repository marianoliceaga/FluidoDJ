#include <juce_core/juce_core.h>

#include "autodj/MixPlayer.h"

#include <map>
#include <set>

/** AlbumWall's session player, tested with the cases of AlbumWall-DJ's
    apps/web/test/engine.test.ts. Time is driven by hand in 0.1 s steps. */
namespace bati::autodj
{

namespace
{
    //==============================================================================
    /** Records what it is asked and moves its position only when told to. */
    class FakeDeck final : public MixDeck
    {
    public:
        juce::String url;
        double pos = 0.0;
        bool playing = false;
        double gain = 1.0;
        std::optional<double> mediaDuration;
        bool isEnded = false;
        std::set<juce::String> fails;
        /** Like a real player, also report a failed load through onError. */
        bool errorEvents = false;
        double rateValue = 1.0;
        /** Seconds that pass after play() or a seek before the audio really moves. */
        double latencySec = 0.0;
        double waiting = 0.0;
        std::vector<double> rates;
        int seeks = 0;

        struct Fade  { juce::String url; bool in; double sec; };
        struct Ramp  { juce::String url; double to, sec, delay; GainCurve curve; };
        struct Cut   { juce::String url; bool on; double delay; };
        struct Pass  { juce::String url; double hz, sec, delay; };
        struct Level { juce::String url; double gain, ramp; };

        std::vector<Fade> fades;
        std::vector<Ramp> ramps;
        std::vector<Cut> lowCuts;
        bool lowCut = false;
        std::vector<Pass> highPasses;
        std::vector<Level> levels;

        void load (const CandidateTrack& track) override
        {
            url = track.location;
            pos = 0.0;
            isEnded = false;
        }

        bool play (double atSec) override
        {
            if (url.isNotEmpty() && fails.count (url) > 0)
            {
                if (errorEvents && onError)
                    onError();
                return false;
            }

            pos = atSec;
            playing = true;
            waiting = latencySec;
            return true;
        }

        void pause() override  { playing = false; }
        void resume() override { playing = true; }
        void stop() override   { playing = false; url = {}; }
        double position() const override { return pos; }
        std::optional<double> duration() const override { return mediaDuration; }
        bool ended() const override { return isEnded; }
        void setGain (double value) override { gain = value; }

        void fade (bool in, double sec) override
        {
            fades.push_back ({ url, in, sec });
            gain = in ? 1.0 : 0.0001;
        }

        void ramp (double to, double sec, double delay, GainCurve curve) override
        {
            ramps.push_back ({ url, to, sec, delay, curve });
            gain = to;
        }

        void setLowCut (bool on, double delay) override
        {
            lowCuts.push_back ({ url, on, delay });
            lowCut = on;
        }

        void sweepHighPass (double hz, double sec, double delay) override { highPasses.push_back ({ url, hz, sec, delay }); }
        void setLevel (double g, double rampSec) override { levels.push_back ({ url, g, rampSec }); }

        void setRate (double r) override
        {
            rateValue = r;
            rates.push_back (r);
        }

        double rate() const override { return rateValue; }

        void seek (double atSec) override
        {
            pos = atSec;
            ++seeks;
            waiting = latencySec;
        }

        void advance (double sec)
        {
            if (! playing)
                return;

            if (waiting > 0.0)
            {
                waiting -= sec;
                return;
            }

            pos += sec * rateValue;

            if (mediaDuration && pos >= *mediaDuration)
            {
                pos = *mediaDuration;
                isEnded = true;
                playing = false;
            }
        }
    };

    //==============================================================================
    PlanEntry entry (int i, bool playable = true)
    {
        auto track = std::make_shared<CandidateTrack>();
        track->id = "t" + juce::String (i);
        track->provider = "local";
        track->location = playable ? "audio/" + juce::String (i) : juce::String();
        track->title = "Tema " + juce::String (i);
        track->artists = { "A" };
        track->durationSec = 200;
        track->playable = playable;

        PlanEntry e;
        e.track = track;
        e.cueOutSec = 200;
        e.effectiveBpm = 120;
        e.targetBpm = 120;
        return e;
    }

    PlanEntry withCueOut (PlanEntry e, double sec) { e.cueOutSec = sec; return e; }

    PlanEntry styled (PlanEntry e, juce::StringArray styles)
    {
        auto track = std::make_shared<CandidateTrack> (*e.track);
        track->styles = std::move (styles);
        e.track = track;
        return e;
    }

    MixPlan planOf (std::vector<PlanEntry> entries, double crossfadeSec)
    {
        MixPlan plan;
        plan.durationSec = 600;
        plan.crossfadeSec = crossfadeSec;
        plan.entries = std::move (entries);
        return plan;
    }

    struct KnownGrid { double bpm, offsetSec; };
    using Grids = std::map<juce::String, KnownGrid>;
    using Points = std::map<juce::String, MixPoints>;

    /** Grids known in advance (each track's own tempo from its first beat), mix points,
        loudness and unplayable tracks, as the tests need them. */
    class FakeBeats final : public BeatSource
    {
    public:
        Grids grids;
        Points points;
        std::map<juce::String, TempoMap> maps; // tracks whose tempo varies
        std::map<juce::String, double> lufs;
        std::set<juce::String> late, broken;
        bool lateKnown = true;
        juce::StringArray prepared;

        std::optional<BeatGrid> grid (const MixItem& item, bool) const override
        {
            const auto it = grids.find (item.track().id);
            if (it == grids.end())
                return std::nullopt;

            BeatGrid g;
            g.bpm = it->second.bpm;
            g.beatSec = it->second.offsetSec;
            g.toSec = item.track().durationSec;
            if (const auto m = maps.find (item.track().id); m != maps.end())
                g.map = m->second;
            return g;
        }

        std::optional<MixPoints> cues (const MixItem& item) const override
        {
            const auto it = points.find (item.track().id);
            return it == points.end() ? std::nullopt : std::optional<MixPoints> (it->second);
        }

        bool unplayable (const MixItem& item) const override { return broken.count (item.track().id) > 0; }

        std::optional<double> loudness (const MixItem& item) const override
        {
            const auto& id = item.track().id;
            if (late.count (id) > 0 && ! lateKnown)
                return std::nullopt;

            const auto it = lufs.find (id);
            return it == lufs.end() ? std::nullopt : std::optional<double> (it->second);
        }

        std::optional<double> firstDrop (const MixItem& item) const override
        {
            const auto it = drops.find (item.track().id);
            return it == drops.end() ? std::nullopt : std::optional<double> (it->second);
        }

        std::map<juce::String, double> drops;

        void prepare (const MixItem& item) override { prepared.add (item.track().id); }
    };

    /** Effects that only record what they were asked. */
    class FakeEffects final : public Effects
    {
    public:
        struct Call { juce::String what; double sec, delay; };
        std::vector<Call> calls;

        void riser (double sec, double delay) override { calls.push_back ({ "riser", sec, delay }); }
        void cancel() override { calls.push_back ({ "cancel", 0, 0 }); }
    };

    struct Rig
    {
        std::vector<FakeDeck*> decks;
        std::vector<PlayerState> states;
        std::unique_ptr<MixPlayer> player;

        Rig (const MixPlan& plan, BeatSource* beats = nullptr, double latencySec = 0.0, Effects* effects = nullptr)
        {
            player = std::make_unique<MixPlayer> (
                [this, latencySec]
                {
                    auto d = std::make_unique<FakeDeck>();
                    d->latencySec = latencySec;
                    decks.push_back (d.get());
                    return d;
                },
                [this] (const PlayerState& s) { states.push_back (s); },
                beats, effects);
            player->load (plan);
        }

        FakeDeck& a() { return *decks[0]; }
        FakeDeck& b() { return *decks[1]; }

        /** Advances time in 0.1 s steps, telling `onStep` which tracks sound at each one. */
        void run (double seconds, const std::function<void (const juce::StringArray&)>& onStep = {})
        {
            const auto steps = (int) std::floor (seconds * 10.0 + 0.5);
            for (int step = 0; step < steps; ++step)
            {
                for (auto* d : decks)
                    d->advance (0.1);

                player->tick();

                if (onStep)
                {
                    juce::StringArray sounding;
                    for (auto* d : decks)
                        if (d->playing && d->url.isNotEmpty())
                            sounding.add (d->url);
                    onStep (sounding);
                }
            }
        }

        bool anyState (const std::function<bool (const PlayerState&)>& f) const
        {
            return std::any_of (states.begin(), states.end(), f);
        }

        bool sawNotice (const juce::String& n) const
        {
            return anyState ([&n] (const PlayerState& s) { return s.notice == n; });
        }

        bool deckPlaying (const juce::String& url) const
        {
            return std::any_of (decks.begin(), decks.end(), [&url] (FakeDeck* d) { return d->url == url && d->playing; });
        }
    };

    /** Distance, in seconds, between the beats of two decks playing tracks with these grids. */
    double beatOffset (const FakeDeck& out, KnownGrid outGrid, const FakeDeck& inc, KnownGrid inGrid)
    {
        const auto outPhase = (out.pos - outGrid.offsetSec) / (60.0 / outGrid.bpm);
        const auto inPhase = (inc.pos - inGrid.offsetSec) / (60.0 / inGrid.bpm);
        const auto d = inPhase - outPhase;
        return std::abs (d - std::round (d)) * (60.0 / outGrid.bpm);
    }

    double db (double gain) { return 20.0 * std::log10 (gain); }
}

//==============================================================================
class MixPlayerTests final : public juce::UnitTest
{
public:
    MixPlayerTests() : juce::UnitTest ("AlbumWall player", "FluidoDJ") {}

    void expectNear (double actual, double expected, double tolerance, const juce::String& what)
    {
        expect (std::abs (actual - expected) <= tolerance,
                what + ": " + juce::String (actual, 4) + " vs " + juce::String (expected, 4));
    }

    void runTest() override
    {
        basics();
        beatMatching();
        mixPoints();
        transitions();
        replacements();
        failureReports();
        levelling();
        drops();
    }

private:
    void basics()
    {
        beginTest ("fades into each track (the default transition) and ends after the last one");
        {
            Rig rig (planOf ({ entry (0), entry (1), entry (2) }, 8));
            rig.player->play();
            int overlapSteps = 0;
            rig.run (600, [&] (const juce::StringArray& sounding) { if (sounding.size() == 2) ++overlapSteps; });

            juce::StringArray ramps;
            for (auto* d : rig.decks)
                for (const auto& r : d->ramps)
                    ramps.add (r.url + " " + juce::String (r.to) + " " + juce::String (r.sec)
                               + (r.curve == GainCurve::fadeOut ? " fade-out" : " linear"));
            ramps.sort (false);
            // Each outgoing track drops and fades over the 8 s crossfade; the next one comes in
            // at full volume three quarters of the way through, so they only overlap for 2 s.
            expectEquals (ramps.joinIntoString (" | "),
                          juce::String ("audio/0 0 8 fade-out | audio/1 0 8 fade-out | audio/1 1 0.02 linear | audio/2 1 0.02 linear"));
            expect (overlapSteps * 0.1 > 3.5 && overlapSteps * 0.1 < 4.5, juce::String (overlapSteps));
            expect (rig.anyState ([] (const PlayerState& s) { return s.nextTransition == TransitionKind::fade; }));
            expect (rig.anyState ([] (const PlayerState& s) { return s.transition == TransitionKind::fade; }));
            expect (rig.states.back().status == PlayerState::Status::ended);
            expect (! rig.states.back().transition.has_value());
        }

        beginTest ("skips entries without audio and says so when none has any");
        {
            Rig withGap (planOf ({ entry (0, false), entry (1) }, 0));
            withGap.player->play();
            expectEquals (withGap.a().url, juce::String ("audio/1"));
            expectEquals (withGap.player->snapshot().index, 1);

            Rig none (planOf ({ entry (0, false) }, 0));
            none.player->play();
            expect (none.states.back().status == PlayerState::Status::ended);
            expectEquals (none.states.back().notice, juce::String ("No track in the session has audio."));
        }

        beginTest ("skips on demand with a short fade");
        {
            Rig rig (planOf ({ entry (0), entry (1) }, 8));
            rig.player->play();
            rig.run (50);
            rig.player->skip();
            juce::StringArray fades;
            for (auto* d : rig.decks)
                for (const auto& f : d->fades)
                    fades.add (f.url + (f.in ? " in " : " out ") + juce::String (f.sec));
            expectEquals (fades.joinIntoString (" | "), juce::String ("audio/0 out 2 | audio/1 in 2"));
            expectEquals (rig.player->snapshot().index, 1);
        }

        beginTest ("pauses and resumes without moving on");
        {
            Rig rig (planOf ({ entry (0), entry (1) }, 0));
            rig.player->play();
            rig.run (10);
            rig.player->pause();
            rig.run (500);
            expectNear (rig.a().pos, 10, 1e-5, "paused position");
            expect (rig.player->snapshot().status == PlayerState::Status::paused);
            rig.player->play();
            rig.run (1);
            expect (rig.player->snapshot().status == PlayerState::Status::playing);
            expectNear (rig.a().pos, 11, 1e-5, "resumed position");
        }

        beginTest ("follows the real media length and honours trims");
        {
            Rig rig (planOf ({ entry (0), withCueOut (entry (1), 150), entry (2) }, 0));
            rig.player->play();
            rig.a().mediaDuration = 190;
            rig.run (190.5);
            expectEquals (rig.player->snapshot().index, 1);
            rig.run (150.5);
            expectEquals (rig.player->snapshot().index, 2);
        }

        beginTest ("moves on when a track fails to play");
        {
            Rig rig (planOf ({ entry (0), entry (1) }, 0));
            for (auto* d : rig.decks)
                d->fails.insert ("audio/0");
            rig.player->play();
            expect (rig.sawNotice ("Could not play 'Tema 0'; it is skipped."));
            expectEquals (rig.player->snapshot().index, 1);
            expect (rig.deckPlaying ("audio/1"));
        }

        beginTest ("follows a replanned session without interrupting the current track");
        {
            Rig rig (planOf ({ entry (0), entry (1), entry (2) }, 0));
            rig.player->play();
            rig.run (50);
            rig.player->update (planOf ({ entry (0), entry (5), entry (6) }, 0));
            expectEquals (rig.a().url, juce::String ("audio/0"));
            expectNear (rig.a().pos, 50, 1e-5, "position");
            rig.run (151);
            expectEquals (rig.player->snapshot().index, 1);
            expect (rig.deckPlaying ("audio/5"));
        }

        beginTest ("reloads when the replanned session changed the current track");
        {
            Rig rig (planOf ({ entry (0), entry (1) }, 0));
            rig.player->play();
            rig.run (10);
            rig.player->update (planOf ({ entry (7), entry (1) }, 0));
            expect (rig.states.back().status == PlayerState::Status::idle);
        }
    }

    //==============================================================================
    void beatMatching()
    {
        const KnownGrid t0 { 128, 0.21 }, t1 { 125, 0.37 };
        const Grids grids { { "t0", t0 }, { "t1", t1 } };

        beginTest ("prepares the current and the next entry");
        {
            FakeBeats beats;
            beats.grids = grids;
            Rig rig (planOf ({ entry (0), entry (1) }, 8), &beats);
            rig.player->play();
            expectEquals (beats.prepared.joinIntoString (","), juce::String ("t0,t1"));
        }

        beginTest ("starts the incoming track on the beat at the outgoing tempo, then eases back");
        {
            FakeBeats beats;
            beats.grids = grids;
            Rig rig (planOf ({ entry (0), entry (1) }, 8), &beats);
            rig.player->play();
            auto& a = rig.a();
            auto& b = rig.b();
            double worst = 0;
            int fadeSteps = 0;
            rig.run (215, [&] (const juce::StringArray&)
            {
                if (a.playing && b.playing)
                {
                    ++fadeSteps;
                    worst = std::max (worst, beatOffset (a, t0, b, t1));
                }
            });
            expectGreaterThan (fadeSteps, 60);
            expectLessThan (worst, 0.005);
            expectNear (b.rates.front(), 128.0 / 125.0, 1e-6, "incoming rate");
            expect (rig.anyState ([] (const PlayerState& s) { return s.beatMatched && juce::exactlyEqual (s.tempoPct, 2.4); }));
            // After the fade the new track slows back to its own tempo.
            expect (juce::exactlyEqual (b.rateValue, 1.0));
            expect (! rig.states.back().beatMatched);
            expect (juce::exactlyEqual (rig.states.back().tempoPct, 0.0));
        }

        for (const auto latency : { 0.23, 0.45 })
        {
            beginTest ("catches up with a slow start (" + juce::String (latency) + " s) by jumping while still quiet");
            FakeBeats beats;
            beats.grids = grids;
            Rig rig (planOf ({ entry (0), entry (1) }, 8), &beats, latency);
            rig.player->play();
            auto& a = rig.a();
            auto& b = rig.b();
            std::vector<double> offsets;
            int together = 0;
            rig.run (200, [&] (const juce::StringArray&)
            {
                if (! a.playing || ! b.playing)
                    return;
                // Judged once the new track is audible: after the quiet first part of the fade.
                if (++together > 20)
                    offsets.push_back (beatOffset (a, t0, b, t1));
            });
            expectGreaterThan ((int) offsets.size(), 40);
            expectGreaterThan (b.seeks, 0);
            expectLessOrEqual (b.seeks, 3);
            expectLessThan (*std::max_element (offsets.begin(), offsets.end()), 0.02);
        }

        beginTest ("plays half-time tracks against double-time ones");
        {
            FakeBeats beats;
            beats.grids = { { "t0", { 174, 0.1 } }, { "t1", { 86, 0.2 } } };
            Rig rig (planOf ({ entry (0), entry (1) }, 8), &beats);
            rig.player->play();
            auto& a = rig.a();
            auto& b = rig.b();
            double worst = 0;
            rig.run (196, [&] (const juce::StringArray&)
            {
                if (a.playing && b.playing)
                    worst = std::max (worst, beatOffset (a, { 174, 0.1 }, b, { 172, 0.2 }));
            });
            expectNear (b.rates.front(), 174.0 / 172.0, 1e-6, "incoming rate");
            expectLessThan (worst, 0.005);
        }

        beginTest ("leaves the tempo alone when the gap is too big, sync is off or grids are missing");
        {
            const auto allAtOne = [] (const Rig& rig)
            {
                for (auto* d : rig.decks)
                    for (auto r : d->rates)
                        if (! juce::exactlyEqual (r, 1.0))
                            return false;
                return true;
            };

            FakeBeats farBeats;
            farBeats.grids = { { "t0", { 128, 0 } }, { "t1", { 110, 0 } } };
            Rig far (planOf ({ entry (0), entry (1) }, 8), &farBeats);
            far.player->play();
            far.run (200);
            expect (allAtOne (far));

            FakeBeats offBeats;
            offBeats.grids = grids;
            Rig off (planOf ({ entry (0), entry (1) }, 8), &offBeats);
            off.player->setBeatSync (false);
            off.player->play();
            off.run (200);
            expect (allAtOne (off));

            FakeBeats missingBeats;
            missingBeats.grids = { { "t0", t0 } };
            Rig missing (planOf ({ entry (0), entry (1) }, 8), &missingBeats);
            missing.player->play();
            missing.run (200);
            expect (! missing.anyState ([] (const PlayerState& s) { return s.beatMatched; }));
        }
    }

    //==============================================================================
    void mixPoints()
    {
        beginTest ("ends the transition where the outgoing track stops being audible");
        {
            // Tracks of 200 s that sound from 5 s and fade out after 180 s.
            FakeBeats beats;
            beats.points = { { "t0", { 5, 180, 20, 195 } }, { "t1", { 5, 180, 20, 195 } } };
            Rig rig (planOf ({ entry (0), entry (1) }, 8), &beats);
            rig.player->play();
            auto& a = rig.a();
            auto& b = rig.b();
            // Starts past the leading silence.
            expectNear (a.pos, 5, 1e-9, "start");
            std::optional<double> fadeAt, beganAt, releasedAt, inAtEntry;
            rig.run (200, [&] (const juce::StringArray&)
            {
                if (! fadeAt && ! a.ramps.empty()) fadeAt = a.pos + a.ramps[0].delay;
                if (! beganAt && b.playing) beganAt = a.pos;
                if (! inAtEntry && juce::exactlyEqual (b.gain, 1.0) && b.playing) inAtEntry = b.pos;
                if (beganAt && ! releasedAt && ! a.playing) releasedAt = b.pos;
            });
            // The 8 s fade runs from 172 s to 180 s of the outgoing track, not into its fade-out.
            expectNear (fadeAt.value_or (0), 172, 0.05, "fade start");
            // The next track starts silently 1.5 s early, to sound from 5 s at 178 s.
            expectNear (beganAt.value_or (0), 176.5, 0.5, "incoming start");
            expectNear (inAtEntry.value_or (0), 5, 0.5, "incoming audible");
            expectNear (releasedAt.value_or (0), 7, 0.5, "outgoing released");
        }

        beginTest ("fades on the plan when nothing is known about the audio");
        {
            FakeBeats beats;
            Rig rig (planOf ({ entry (0), entry (1) }, 8), &beats);
            rig.player->play();
            auto& a = rig.a();
            auto& b = rig.b();
            expectNear (a.pos, 0, 1e-9, "start");
            std::optional<double> fadeAt, beganAt;
            rig.run (200, [&] (const juce::StringArray&)
            {
                if (! fadeAt && ! a.ramps.empty()) fadeAt = a.pos + a.ramps[0].delay;
                if (! beganAt && b.playing) beganAt = a.pos;
            });
            expectNear (fadeAt.value_or (0), 192, 0.05, "fade start");
            expectNear (beganAt.value_or (0), 198, 0.5, "incoming start");
        }
    }

    //==============================================================================
    void transitions()
    {
        const KnownGrid t0 { 128, 0.21 }, t1 { 125, 0.37 };
        const Grids house { { "t0", t0 }, { "t1", t1 } };

        beginTest ("swaps basslines between house tracks, on the beat");
        {
            FakeBeats beats;
            beats.grids = house;
            Rig rig (planOf ({ styled (entry (0), { "house" }), styled (entry (1), { "deep house" }) }, 8), &beats);
            rig.player->play();
            auto& a = rig.a();
            auto& b = rig.b();
            double worst = 0;
            int together = 0;
            std::optional<double> swappedAt;
            rig.run (215, [&] (const juce::StringArray&)
            {
                if (a.playing && b.playing)
                {
                    ++together;
                    worst = std::max (worst, beatOffset (a, t0, b, t1));
                }
                if (! swappedAt && a.lowCut) swappedAt = a.pos;
            });
            const auto beat = 60.0 / 128.0;
            const auto x = 0.21 + std::floor ((200 - 0.21) / beat) * beat;
            // 80 beats from start to end, the incoming bass cut until the swap 32 beats before the end.
            expectNear (together * 0.1, 80 * beat, 0.5, "beatmix length");
            expectLessThan (worst, 0.005);
            expectEquals ((int) b.lowCuts.size(), 2);
            expect (b.lowCuts[0].on && ! b.lowCuts[1].on);
            double cutDelay = 0;
            for (const auto& c : a.lowCuts)
                if (c.on) { cutDelay = c.delay; break; }
            expectNear (swappedAt.value_or (0) + cutDelay, x - 32 * beat, 0.05, "swap point");
            expect (rig.anyState ([] (const PlayerState& s) { return s.nextTransition == TransitionKind::bassSwap; }));
            expect (rig.anyState ([] (const PlayerState& s) { return s.transition == TransitionKind::bassSwap && s.beatMatched; }));
            expect (! b.lowCut);
            expect (juce::exactlyEqual (b.rateValue, 1.0));
        }

        beginTest ("beatmixes other genres for one phrase");
        {
            FakeBeats beats;
            beats.grids = house;
            Rig rig (planOf ({ styled (entry (0), { "pop" }), styled (entry (1), { "pop" }) }, 8), &beats);
            rig.player->play();
            rig.run (215);
            expect (rig.anyState ([] (const PlayerState& s) { return s.transition == TransitionKind::phrase && s.beatMatched; }));
        }

        for (const auto latency : { 0.0, 0.2 })
        {
            beginTest ("cuts on the beat between songs whose tempos differ (start latency " + juce::String (latency) + " s)");
            FakeBeats beats;
            beats.grids = { { "t0", { 128, 0.21 } }, { "t1", { 100, 0.1 } } };
            beats.points = { { "t0", { 0, 190, 0, 199 } }, { "t1", { 0, 190, 0.5, 199 } } };
            Rig rig (planOf ({ styled (entry (0), { "reggaeton" }), styled (entry (1), { "cumbia" }) }, 8), &beats, latency);
            rig.player->play();
            auto& a = rig.a();
            auto& b = rig.b();
            const auto beat = 60.0 / 128.0;
            const auto x = 0.21 + std::floor ((190 - 0.21) / beat) * beat;
            std::vector<double> aAt;
            std::optional<double> inAtX;
            rig.run (200, [&] (const juce::StringArray&)
            {
                while (aAt.size() < a.ramps.size())
                    aAt.push_back (a.pos + a.ramps[aAt.size()].delay);
                // Where the incoming track is when the outgoing one reaches x.
                if (! inAtX && a.pos >= x) inAtX = b.pos - (a.pos - x);
            });
            std::optional<double> silentAt;
            for (size_t i = 0; i < a.ramps.size(); ++i)
                if (juce::exactlyEqual (a.ramps[i].to, 0.0)) { silentAt = aAt[i]; break; }
            // The outgoing track goes, and the next one comes in, on the outgoing beat at x...
            expectNear (silentAt.value_or (0), x, 0.005, "cut point");
            expect (std::any_of (b.ramps.begin(), b.ramps.end(), [] (const FakeDeck::Ramp& r) { return juce::exactlyEqual (r.to, 1.0); }));
            // ...on its own beat nearest to where it gets loud (0.7 s), whatever its latency.
            expectNear (inAtX.value_or (0), 0.7, 0.05, "incoming position at the cut");
            expect (rig.anyState ([] (const PlayerState& s) { return s.transition == TransitionKind::cut; }));
            expect (std::all_of (b.rates.begin(), b.rates.end(), [] (double r) { return juce::exactlyEqual (r, 1.0); }));
        }

        beginTest ("fades out of a clean ending into a track that starts with a bang");
        {
            FakeBeats beats;
            beats.grids = { { "t0", { 120, 0 } }, { "t1", { 90, 0 } } };
            beats.points = { { "t0", { 0, 195.2, 0, 196.1 } }, { "t1", { 1, 190, 4, 199 } } };
            Rig rig (planOf ({ entry (0), entry (1) }, 8), &beats);
            rig.player->play();
            rig.run (200);
            std::set<int> kinds;
            for (const auto& s : rig.states)
                if (s.transition)
                    kinds.insert ((int) *s.transition);
            expect (kinds == std::set<int> { (int) TransitionKind::fade });
        }

        beginTest ("announces no transition when the session has no crossfade");
        {
            Rig rig (planOf ({ entry (0), entry (1) }, 0));
            rig.player->play();
            rig.run (10);
            expect (! rig.anyState ([] (const PlayerState& s) { return s.nextTransition.has_value(); }));
        }

        beginTest ("brings the next track in at once when skipping while it is still silent");
        {
            FakeBeats beats;
            beats.grids = house;
            Rig rig (planOf ({ styled (entry (0), { "techno" }), styled (entry (1), { "techno" }) }, 8), &beats);
            rig.player->play();
            auto& a = rig.a();
            auto& b = rig.b();
            rig.run (165);
            expect (b.playing && juce::exactlyEqual (b.gain, 0.0));
            rig.player->skip();
            expectEquals (rig.player->snapshot().index, 1);
            expectEquals ((int) b.fades.size(), 1);
            expect (b.fades.size() == 1 && b.fades[0].in && juce::exactlyEqual (b.fades[0].sec, 2.0));
            expectEquals ((int) a.fades.size(), 1);
            expect (a.fades.size() == 1 && ! a.fades[0].in && juce::exactlyEqual (a.fades[0].sec, 2.0));
            expect (! b.lowCut);
        }
    }

    //==============================================================================
    /** Replaces the entry at the asked index with the next of `ids`, keeping the others. */
    struct Replacements
    {
        Replacements (std::vector<PlanEntry> b, std::vector<int> i, double xf = 8)
            : base (std::move (b)), ids (std::move (i)), crossfadeSec (xf) {}

        std::vector<PlanEntry> base;
        std::vector<int> ids;
        double crossfadeSec = 8;
        std::vector<int> calls;
        size_t n = 0;

        Replacer replacer()
        {
            return [this] (int index) -> std::optional<MixPlan>
            {
                calls.push_back (index);
                if (n >= ids.size())
                    return std::nullopt;
                base[(size_t) index] = entry (ids[n++]);
                return planOf (base, crossfadeSec);
            };
        }
    };

    void replacements()
    {
        beginTest ("plays a replacement in the slot of a track that fails, fading in during the transition");
        {
            Replacements r ( { entry (0), entry (1), entry (2) }, { 7 } );
            Rig rig (planOf (r.base, 8));
            for (auto* d : rig.decks)
                d->fails.insert ("audio/1");
            rig.player->setReplacer (r.replacer());
            rig.player->play();
            int together = 0;
            rig.run (200, [&] (const juce::StringArray& sounding)
            {
                if (sounding.contains ("audio/0") && sounding.contains ("audio/7")) ++together;
            });
            expect (r.calls == std::vector<int> { 1 });
            expectEquals (rig.player->snapshot().index, 1);
            expect (rig.sawNotice ("Could not play 'Tema 1'; 'Tema 7' plays instead."));
            // The replacement fades in over what was left of the transition while the first
            // track fades out.
            expectGreaterThan (together, 15);
            bool in7 = false, out0 = false;
            for (auto* d : rig.decks)
                for (const auto& f : d->fades)
                {
                    in7 = in7 || (f.url == "audio/7" && f.in);
                    out0 = out0 || (f.url == "audio/0" && ! f.in);
                }
            expect (in7 && out0);
        }

        beginTest ("replaces the first track too");
        {
            Replacements r ( { entry (0), entry (1) }, { 5 } );
            Rig rig (planOf (r.base, 8));
            for (auto* d : rig.decks)
                d->fails.insert ("audio/0");
            rig.player->setReplacer (r.replacer());
            rig.player->play();
            expectEquals (rig.player->snapshot().index, 0);
            expect (std::any_of (rig.decks.begin(), rig.decks.end(), [] (FakeDeck* d)
            {
                return d->url == "audio/5" && d->playing && juce::exactlyEqual (d->gain, 1.0);
            }));
        }

        beginTest ("skips the slot when there is no replacement or replacements keep failing");
        {
            Rig none (planOf ({ entry (0), entry (1) }, 0));
            for (auto* d : none.decks)
                d->fails.insert ("audio/0");
            none.player->setReplacer ([] (int) { return std::optional<MixPlan>(); });
            none.player->play();
            expect (none.sawNotice ("Could not play 'Tema 0'; it is skipped."));
            expectEquals (none.player->snapshot().index, 1);

            Replacements r ( { entry (0), entry (1) }, { 5, 6, 7, 8 }, 0 );
            Rig failing (planOf (r.base, 0));
            for (auto* d : failing.decks)
                for (auto u : { "audio/0", "audio/5", "audio/6", "audio/7" })
                    d->fails.insert (u);
            failing.player->setReplacer (r.replacer());
            failing.player->play();
            expect (r.calls == std::vector<int> { 0, 0, 0 });
            expectEquals (failing.player->snapshot().index, 1);
            expect (failing.deckPlaying ("audio/1"));
        }

        beginTest ("replaces the next track ahead of time when its audio could not be fetched");
        {
            FakeBeats beats;
            beats.broken = { "t1" };
            Replacements r ( { entry (0), entry (1), entry (2) }, { 9 } );
            Rig rig (planOf (r.base, 8), &beats);
            rig.player->setReplacer (r.replacer());
            rig.player->play();
            rig.run (1);
            expect (r.calls == std::vector<int> { 1 });
            expect (rig.sawNotice ("'Tema 1' cannot be played; it is replaced by 'Tema 9'."));
            // The first track keeps playing and the transition goes into the replacement.
            expectEquals (rig.a().url, juce::String ("audio/0"));
            rig.run (200);
            bool in9 = false;
            for (auto* d : rig.decks)
                for (const auto& ramp : d->ramps)
                    in9 = in9 || (ramp.url == "audio/9" && juce::exactlyEqual (ramp.to, 1.0));
            expect (in9);
        }
    }

    //==============================================================================
    void failureReports()
    {
        beginTest ("counts a failure reported twice (error event and failed play) once");
        {
            const std::vector<PlanEntry> entries { entry (0), entry (1), entry (2) };
            Rig rig (planOf (entries, 0));
            for (auto* d : rig.decks)
            {
                d->errorEvents = true;
                d->fails.insert ("audio/0");
            }
            std::vector<int> asked;
            rig.player->setReplacer ([&] (int index) -> std::optional<MixPlan>
            {
                asked.push_back (index);
                auto copy = entries;
                copy[(size_t) index] = entry (5);
                return planOf (copy, 0);
            });
            rig.player->play();
            expect (asked == std::vector<int> { 0 });
            expectEquals (rig.player->snapshot().index, 0);
            expect (rig.deckPlaying ("audio/5"));
            juce::StringArray notices;
            for (const auto& s : rig.states)
                if (s.notice.isNotEmpty())
                    notices.add (s.notice);
            expectEquals (notices.joinIntoString (" | "), juce::String ("Could not play 'Tema 0'; 'Tema 5' plays instead."));
        }

        beginTest ("skips one track, not two, when a doubly reported failure has no replacement");
        {
            Rig rig (planOf ({ entry (0), entry (1), entry (2) }, 0));
            for (auto* d : rig.decks)
            {
                d->errorEvents = true;
                d->fails.insert ("audio/0");
            }
            rig.player->play();
            expectEquals (rig.player->snapshot().index, 1);
            expect (rig.deckPlaying ("audio/1"));
        }
    }

    //==============================================================================
    void levelling()
    {
        beginTest ("levels each track to -14 LUFS, turning quiet ones up by 6 dB at most");
        expectNear (db (levelGain (-8)), -6, 1e-9, "loud track");
        expectNear (db (levelGain (-17)), 3, 1e-9, "quiet track");
        expectNear (db (levelGain (-30)), 6, 1e-9, "very quiet track");

        beginTest ("starts every track at its level, and leaves unknown ones as they are");
        {
            FakeBeats beats;
            beats.lufs = { { "t0", -8 }, { "t1", -20 } };
            Rig rig (planOf ({ entry (0), entry (1), entry (2) }, 8), &beats);
            rig.player->play();
            rig.run (600);
            std::map<juce::String, double> starts;
            for (auto* d : rig.decks)
                for (const auto& l : d->levels)
                    if (juce::exactlyEqual (l.ramp, 0.0))
                        starts[l.url] = std::round (db (l.gain) * 10) / 10;
            expectNear (starts["audio/0"], -6, 1e-9, "t0");
            expectNear (starts["audio/1"], 6, 1e-9, "t1");
            expectNear (starts["audio/2"], 0, 1e-9, "t2");
        }

        beginTest ("eases to a level that arrives late, and back to unity when switched off");
        {
            FakeBeats beats;
            beats.lufs = { { "t0", -11 } };
            beats.lateKnown = false;
            beats.late = { "t0" };
            Rig rig (planOf ({ entry (0), entry (1) }, 8), &beats);
            rig.player->play();
            rig.run (1);
            auto& deck = rig.a();
            expectEquals ((int) deck.levels.size(), 1);
            expect (deck.levels[0].url == "audio/0" && juce::exactlyEqual (deck.levels[0].gain, 1.0)
                    && juce::exactlyEqual (deck.levels[0].ramp, 0.0));
            beats.lateKnown = true;
            rig.run (0.2);
            expectNear (deck.levels.back().ramp, 2, 1e-9, "ramp");
            expectNear (db (deck.levels.back().gain), -3, 1e-9, "level");
            rig.player->setNormalize (false);
            expect (deck.levels.back().url == "audio/0" && juce::exactlyEqual (deck.levels.back().gain, 1.0)
                    && juce::exactlyEqual (deck.levels.back().ramp, 2.0));
            rig.run (1);
            expectEquals ((int) deck.levels.size(), 3);
        }
    }

    //==============================================================================
    /** Records the deck position at which each scheduled change lands. */
    struct Landings
    {
        FakeDeck& deck;
        std::vector<std::pair<double, double>> ramps, filters;

        void step()
        {
            while (ramps.size() < deck.ramps.size())
            {
                const auto& r = deck.ramps[ramps.size()];
                ramps.push_back ({ deck.pos + r.delay * deck.rateValue, r.to });
            }
            while (filters.size() < deck.highPasses.size())
            {
                const auto& h = deck.highPasses[filters.size()];
                filters.push_back ({ deck.pos + h.delay * deck.rateValue, h.hz });
            }
        }
    };

    static FakeBeats dropBeats()
    {
        FakeBeats beats;
        beats.grids = { { "t0", { 128, 0.21 } }, { "t1", { 100, 0.1 } } };
        beats.points = { { "t0", { 0, 195, 0, 199 } }, { "t1", { 0, 195, 4.1, 199 } } };
        return beats;
    }

    void drops()
    {
        const auto beat = 60.0 / 128.0;

        beginTest ("builds up for 8 bars from the next beat, then drops the next track in where it gets loud");
        {
            FakeEffects effects;
            auto beats = dropBeats();
            Rig rig (planOf ({ entry (0), entry (1) }, 8), &beats, 0, &effects);
            rig.player->play();
            rig.run (60);
            expect (rig.player->snapshot().canDrop == PlayerState::CanDrop { true, true });
            auto& a = rig.a();
            auto& b = rig.b();
            const auto pressedAt = a.pos;
            Landings seen { a, {}, {} };
            std::optional<double> inAtDrop;
            expect (rig.player->drop (DropMode::next));
            rig.run (1, [&] (const juce::StringArray&) { seen.step(); });
            const auto start = seen.filters.empty() ? 0.0 : seen.filters[0].first;
            // The next beat of the playing track (0.21 + n x 60/128 s) after the press.
            expectGreaterThan (start, pressedAt);
            expectLessThan (start - pressedAt, beat + 0.31);
            expectLessThan (std::abs (std::fmod ((start - 0.21) / beat, 1.0)), 1e-6);
            const auto dropAt = start + 32 * beat;
            rig.run (19, [&] (const juce::StringArray&)
            {
                seen.step();
                if (! inAtDrop && a.pos >= dropAt - 1e-9) inAtDrop = b.pos - (a.pos - dropAt);
            });
            // Filter sweep and riser over 31 beats, then silence one beat before the drop.
            expectNear (a.highPasses.at (0).hz, 1200, 1e-9, "sweep top");
            expectNear (a.highPasses.at (0).sec, 31 * beat, 1e-6, "sweep length");
            const auto riser = std::find_if (effects.calls.begin(), effects.calls.end(),
                                             [] (const FakeEffects::Call& c) { return c.what == "riser"; });
            expect (riser != effects.calls.end());
            if (riser != effects.calls.end())
                expectNear (riser->sec, 31 * beat, 1e-6, "riser length");
            std::optional<double> silentAt;
            for (const auto& [at, to] : seen.ramps)
                if (juce::exactlyEqual (to, 0.0)) { silentAt = at; break; }
            expectNear (silentAt.value_or (0), dropAt - beat, 0.005, "silence");
            // The next track lands on the drop, at its own tempo, on its beat nearest to where
            // it gets loud (4.1 s -> 4.3 s on a 100 BPM grid from 0.1 s).
            expectNear (inAtDrop.value_or (0), 4.3, 0.05, "landing");
            expect (std::all_of (b.rates.begin(), b.rates.end(), [] (double r) { return juce::exactlyEqual (r, 1.0); }));
            expectEquals (rig.player->snapshot().index, 1);
            expect (! a.playing);
            expect (rig.anyState ([] (const PlayerState& s) { return s.drop == DropMode::next && s.transition == TransitionKind::drop; }));
            expect (! rig.player->snapshot().drop.has_value());
        }

        beginTest ("drops the next track in on its first drop, past its intro and first build-up");
        {
            FakeEffects effects;
            auto beats = dropBeats();
            beats.drops["t1"] = 61.37;
            Rig rig (planOf ({ entry (0), entry (1) }, 8), &beats, 0, &effects);
            rig.player->play();
            rig.run (60);
            auto& a = rig.a();
            auto& b = rig.b();
            Landings seen { a, {}, {} };
            expect (rig.player->drop (DropMode::next));
            rig.run (1, [&] (const juce::StringArray&) { seen.step(); });
            const auto dropAt = (seen.filters.empty() ? 0.0 : seen.filters[0].first) + 32 * beat;
            std::optional<double> inAtDrop;
            rig.run (19, [&] (const juce::StringArray&)
            {
                seen.step();
                if (! inAtDrop && a.pos >= dropAt - 1e-9) inAtDrop = b.pos - (a.pos - dropAt);
            });
            expectNear (inAtDrop.value_or (0), 61.37, 0.05, "landing");
            expectEquals (rig.player->snapshot().index, 1);
        }

        beginTest ("drops back into the same track, with its filter open and its volume back");
        {
            FakeEffects effects;
            auto beats = dropBeats();
            Rig rig (planOf ({ entry (0), entry (1) }, 8), &beats, 0, &effects);
            rig.player->play();
            rig.run (30);
            auto& a = rig.a();
            Landings seen { a, {}, {} };
            expect (rig.player->drop (DropMode::here));
            expect (rig.player->snapshot().canDrop == PlayerState::CanDrop {});
            rig.run (20, [&] (const juce::StringArray&) { seen.step(); });
            const auto start = seen.filters.empty() ? 0.0 : seen.filters[0].first;
            const auto dropAt = start + 32 * beat;
            expectNear (seen.filters.back().first, dropAt, 0.005, "filter opens");
            expectNear (seen.filters.back().second, 10, 1e-9, "filter open");
            expectNear (seen.ramps.back().first, dropAt, 0.005, "volume back");
            expectNear (seen.ramps.back().second, 1, 1e-9, "full volume");
            expectEquals (rig.player->snapshot().index, 0);
            expect (! rig.player->snapshot().drop.has_value());
            expect (rig.player->snapshot().canDrop.here);
        }

        beginTest ("shortens the build-up to the whole bars left, and offers nothing under one bar");
        {
            // Without a crossfade there is no planned transition to wait for: only the end limits it.
            auto beats = dropBeats();
            Rig rig (planOf ({ entry (0), entry (1) }, 0), &beats);
            rig.player->play();
            // 195 s audible: about 3.5 bars left from 188.4 s.
            rig.run (188.4);
            expect (rig.player->drop (DropMode::next));
            rig.run (1);
            expectNear (rig.a().highPasses.at (0).sec, (3 * 4 - 1) * beat, 1e-6, "sweep length");

            auto lateBeats = dropBeats();
            Rig late (planOf ({ entry (0), entry (1) }, 0), &lateBeats);
            late.player->play();
            late.run (193.5);
            expect (! late.player->snapshot().canDrop.next);
            expect (! late.player->drop (DropMode::next));
        }

        beginTest ("keeps an in-track drop clear of the planned transition");
        {
            auto beats = dropBeats();
            Rig rig (planOf ({ entry (0), entry (1) }, 8), &beats);
            rig.player->play();
            // The fade into the next track starts at 187 s: a bar of build-up no longer fits.
            rig.run (185.5);
            expect (rig.player->snapshot().canDrop == PlayerState::CanDrop { true, false });
        }

        for (const auto pause : { false, true })
        {
            beginTest (juce::String ("calls the drop off when ") + (pause ? "pausing" : "skipping"));
            FakeEffects effects;
            auto beats = dropBeats();
            Rig rig (planOf ({ entry (0), entry (1) }, 8), &beats, 0, &effects);
            rig.player->play();
            rig.run (30);
            auto& a = rig.a();
            rig.player->drop (DropMode::here);
            rig.run (5);
            effects.calls.clear();
            if (pause) rig.player->pause();
            else       rig.player->skip();
            expect (std::any_of (effects.calls.begin(), effects.calls.end(), [] (const FakeEffects::Call& c) { return c.what == "cancel"; }));
            expectNear (a.highPasses.back().hz, 10, 1e-9, "filter open");
            expect (! rig.player->snapshot().drop.has_value());
        }
    }
};

static MixPlayerTests mixPlayerTests;

} // namespace bati::autodj
