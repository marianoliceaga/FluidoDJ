#include <juce_audio_basics/juce_audio_basics.h>

#include "audio/Sampler.h"
#include "control/ControllerPresets.h"

#include <BinaryData.h>

#include <algorithm>
#include <set>

namespace bati
{

class ControllerTests : public juce::UnitTest
{
public:
    ControllerTests() : juce::UnitTest ("Controllers and sampler", "FluidoDJ") {}

    static juce::MidiMessage note (int channel, int number, bool on = true)
    {
        return on ? juce::MidiMessage::noteOn (channel, number, (juce::uint8) 127) : juce::MidiMessage::noteOff (channel, number);
    }

    static juce::MidiMessage cc (int channel, int number, int value)
    {
        return juce::MidiMessage::controllerEvent (channel, number, value);
    }

    /** Targets the built-in mapping gives a message (as "id@deck"), without user mappings. */
    static juce::StringArray targets (ControllerState& state, const juce::MidiMessage& m)
    {
        MidiMap none;
        juce::StringArray list;
        for (const auto* mapping : ControllerPresets::resolve (none, &state, "dev", m))
            list.add (mapping->target.toString());
        return list;
    }

    static bool hasTarget (const ControllerPreset& p, const MidiTarget& t)
    {
        return std::any_of (p.mappings.begin(), p.mappings.end(), [&] (const MidiMapping& m) { return m.target == t; });
    }

    void runTest() override
    {
        beginTest ("Built-in presets load without errors");
        {
            int files = 0;
            for (int i = 0; i < BinaryData::namedResourceListSize; ++i)
            {
                const juce::String file (BinaryData::originalFilenames[i]);
                if (! file.endsWith (".controller.xml"))
                    continue;

                ++files;
                int size = 0;
                const auto* data = BinaryData::getNamedResource (BinaryData::namedResourceList[i], size);
                const auto xml = juce::XmlDocument::parse (juce::String::fromUTF8 (data, size));
                expect (xml != nullptr, file);
                if (xml == nullptr)
                    continue;

                juce::StringArray errors;
                const auto preset = ControllerPreset::fromXml (*xml, errors);
                expect (errors.isEmpty(), file + ": " + errors.joinIntoString ("; "));
                // A one-deck player, a mixer with no transport or a box with no wheels can be small.
                expect (preset.mappings.size() >= (preset.lacks.contains ("deck.play") || preset.player ? 8 : preset.lacks.contains ("deck.jog") ? 12 : 20), file);
            }

            expect (files >= 10, "presets: " + juce::String (files));
            expectEquals ((int) ControllerPresets::getBuiltIn().size(), files);
        }

        beginTest ("Every preset drives the essentials on both decks");
        {
            std::set<juce::String> ids;
            for (const auto& p : ControllerPresets::getBuiltIn())
            {
                expect (ids.insert (p.id).second, "duplicate id " + p.id);

                // Media players (one deck unit each, no mixer): transport and jog only.
                const juce::StringArray essentials = p.player
                    ? juce::StringArray { "deck.play", "deck.cue", "deck.jog", "deck.hotcue1" }
                    : juce::StringArray { "deck.play", "deck.cue", "deck.sync", "deck.tempo", "deck.jog",
                                          "mixer.volume", "mixer.filter", "deck.hotcue1" };

                for (int d = 0; d < 2; ++d)
                    for (const auto& id : essentials)
                        if (! p.lacks.contains (id))
                            expect (hasTarget (p, { id, d }), p.name + " has no " + id + "@" + juce::String (d));

                if (! p.player)
                    expect (p.lacks.contains ("master.crossfader") || hasTarget (p, { "master.crossfader", -1 }), p.name + " crossfader");

                if (! p.player && ! p.lacks.contains ("global.sampler"))
                {

                    int samplerSlots = 0;
                    for (int s = 1; s <= 8; ++s)
                        samplerSlots += hasTarget (p, { "global.sampler" + juce::String (s), -1 }) ? 1 : 0;
                    expectEquals (samplerSlots, 8, p.name + " sampler");
                }

                // The same control in the same mode does one thing (DDJ-200's TRANSITION FX
                // routes the effect to both decks, then switches it; a one-shot shift turns
                // itself off with the shifted action).
                for (size_t i = 0; i < p.mappings.size(); ++i)
                    for (size_t j = i + 1; j < p.mappings.size(); ++j)
                    {
                        const auto& a = p.mappings[i];
                        const auto& b = p.mappings[j];
                        const auto clearsShift = [] (const MidiMapping& m) { return m.target.id == "set.shift.off"; };
                        if (a.sameControl (b) && a.when == b.when && ! clearsShift (a) && ! clearsShift (b))
                            expect (a.target.id == MidiSpecial::fxRouteOnly && b.target.id == "deck.fx",
                                    p.name + ": " + a.describeControl() + " " + a.target.toString() + " / " + b.target.toString());
                    }
            }
        }

        beginTest ("A HID preset's MIDI twin exists");
        {
            for (const auto& p : ControllerPresets::getBuiltIn())
                if (p.twin.isNotEmpty())
                {
                    bool found = false;
                    for (const auto& other : ControllerPresets::getBuiltIn())
                        found = found || (other.id == p.twin && ! other.hid.isHid());
                    expect (p.hid.isHid() && found, p.name + " twin " + p.twin);
                }
        }

        beginTest ("AlbumWall's Take Over / Back where a free button fits");
        {
            for (const auto& p : ControllerPresets::getBuiltIn())
            {
                // lacks="albumwall": no free control fits (see docs/CONTROLLERS.md).
                const auto expected = ! p.lacks.contains ("albumwall") && ! p.player;
                expect (hasTarget (p, { "global.albumWallToggle", -1 }) == expected, p.name);
            }
        }

        beginTest ("Device names find their preset");
        {
            const auto idFor = [] (const juce::String& deviceName)
            {
                const auto* p = ControllerPresets::findFor (deviceName);
                return p != nullptr ? p->id : juce::String ("-");
            };

            expectEquals (idFor ("DDJ-RB"), juce::String ("pioneer-ddj-rb"));
            expectEquals (idFor ("2- DDJ-400"), juce::String ("pioneer-ddj-400"));
            expectEquals (idFor ("DDJ-FLX4"), juce::String ("pioneer-ddj-flx4"));
            expectEquals (idFor ("DDJ-FLX2"), juce::String ("pioneer-ddj-flx2"));
            expectEquals (idFor ("DDJ-200"), juce::String ("pioneer-ddj-200"));
            expectEquals (idFor ("DJControl Inpulse 200 MK3"), juce::String ("hercules-inpulse-200-mk3"));
            expectEquals (idFor ("DJControl Starlight"), juce::String ("hercules-starlight"));
            expectEquals (idFor ("MixTrack GO"), juce::String ("numark-mixtrack-go"));
            expectEquals (idFor ("Party Mix II"), juce::String ("numark-party-mix-2"));
            expectEquals (idFor ("PARTYMIX MKII MIDI"), juce::String ("numark-party-mix-2"));
            expectEquals (idFor ("Launchpad Mini"), juce::String ("novation-launchpad-mini"));
            expectEquals (idFor ("Launchpad MK2"), juce::String ("novation-launchpad-mk2"));
            expectEquals (idFor ("LPMiniMK3 MIDI"), juce::String ("novation-launchpad-mini-mk3"));
            expectEquals (idFor ("Keystation 49"), juce::String ("-"));
            expectEquals (idFor ("DDJ-SB3"), juce::String ("pioneer-ddj-sb3"));
            expectEquals (idFor ("CMD Studio 2a"), juce::String ("behringer-cmd-studio-2a"));
            expectEquals (idFor ("CMD STUDIO 4a"), juce::String ("behringer-cmd-studio-4a"));
            expectEquals (idFor ("Unknown Box 3000"), juce::String ("-"));
        }

        beginTest ("DDJ-RB messages");
        {
            ControllerState rb (ControllerPresets::findFor ("DDJ-RB"));
            expect (rb.preset != nullptr);
            if (rb.preset == nullptr)
                return;

            expectEquals (targets (rb, note (1, 0x0B)).joinIntoString (","), juce::String ("deck.play@0"));
            expectEquals (targets (rb, note (2, 0x0B)).joinIntoString (","), juce::String ("deck.play@1"));
            expectEquals (targets (rb, note (2, 0x0B, false)).joinIntoString (","), juce::String ("deck.play@1"));
            expectEquals (targets (rb, note (7, 0x46)).joinIntoString (","), juce::String ("library.load@0"));
            expectEquals (targets (rb, note (7, 0x59)).joinIntoString (","), juce::String ("global.albumWallToggle"));
            expectEquals (targets (rb, note (8, 0x02)).joinIntoString (","), juce::String ("deck.hotcue3@0"));
            expectEquals (targets (rb, note (9, 0x0A)).joinIntoString (","), juce::String ("deck.deleteHotcue3@1"));
            expectEquals (targets (rb, note (9, 0x37)).joinIntoString (","), juce::String ("global.sampler8"));
            expectEquals (targets (rb, cc (7, 0x1F, 64)).joinIntoString (","), juce::String ("master.crossfader"));
            expectEquals (targets (rb, cc (1, 0x1F, 65)).joinIntoString (","), juce::String ("deck.jog@0"));
            expect (targets (rb, note (3, 0x0B)).isEmpty());

            MidiMap none;
            const auto jog = ControllerPresets::resolve (none, &rb, "dev", cc (1, 0x21, 0x43));
            expect (jog.size() == 1 && jog[0]->stepsFor (0x43) == 3 && jog[0]->stepsFor (0x3E) == -2);

            const auto tempo = ControllerPresets::resolve (none, &rb, "dev", cc (2, 0x00, 0));
            expect (tempo.size() == 1 && tempo[0]->invert && tempo[0]->mode == MidiMapping::Mode::absolute);

            const auto browse = ControllerPresets::resolve (none, &rb, "dev", cc (7, 0x40, 0x7F));
            expect (browse.size() == 1 && browse[0]->stepsFor (0x7F) == -1 && browse[0]->target.id == MidiSpecial::scroll);

            // A control the user learned replaces the built-in one; the others stay.
            MidiMap user;
            MidiMapping learned;
            learned.device = "DDJ-RB";
            learned.channel = 1;
            learned.number = 0x0B;
            learned.target = { "global.record", -1 };
            user.set (learned);

            const auto replaced = ControllerPresets::resolve (user, &rb, "DDJ-RB", note (1, 0x0B));
            expect (replaced.size() == 1 && replaced[0]->target.id == "global.record");
            const auto kept = ControllerPresets::resolve (user, &rb, "DDJ-RB", note (1, 0x0C));
            expect (kept.size() == 1 && kept[0]->target.toString() == "deck.cue@0");

            // Silenced built-in controls ("none") don't remove each other.
            MidiMapping silence = learned;
            silence.number = 0x0C;
            silence.target = { MidiSpecial::none, -1 };
            user.set (silence);
            silence.number = 0x58;
            user.set (silence);
            expectEquals ((int) user.getMappings().size(), 3);
        }

        beginTest ("Shared FX section follows the channel switch");
        {
            const auto* ddj400 = ControllerPresets::findFor ("DDJ-400");
            expect (ddj400 != nullptr);
            ControllerState state (ddj400);
            MidiMap none;
            const auto wet = ControllerPresets::resolve (none, &state, "dev", cc (5, 0x02, 100));
            expect (wet.size() == 1 && wet[0]->target.id == "fx.wet" && wet[0]->target.deck == MidiTarget::fxDecks);
            expectEquals (targets (state, note (5, 0x11)).joinIntoString (","), juce::String ("fx.routeOnly@1"));
            expectEquals (targets (state, note (5, 0x14)).joinIntoString (","), juce::String ("fx.routeOnly"));
        }

        beginTest ("Pad modes kept by the app (Mixtrack Go, Party Mix II)");
        {
            ControllerState go (ControllerPresets::findFor ("Mixtrack Go"));
            expectEquals (targets (go, note (5, 0x14)).joinIntoString (","), juce::String ("deck.hotcue1@0"));
            expectEquals (targets (go, note (5, 0x00)).joinIntoString (","), juce::String ("cycle.padA"));

            expect (go.applyVariableTarget ("cycle.padA"));
            expectEquals (targets (go, note (5, 0x14)).joinIntoString (","), juce::String ("deck.loop@0"));
            expectEquals (targets (go, note (6, 0x14)).joinIntoString (","), juce::String ("deck.hotcue1@1"));

            go.applyVariableTarget ("cycle.padA");
            go.applyVariableTarget ("cycle.padA");
            expectEquals (targets (go, note (5, 0x17)).joinIntoString (","), juce::String ("global.sampler4"));
            go.applyVariableTarget ("cycle.padB");
            go.applyVariableTarget ("cycle.padB");
            go.applyVariableTarget ("cycle.padB");
            expectEquals (targets (go, note (6, 0x14)).joinIntoString (","), juce::String ("global.sampler5"));
            go.applyVariableTarget ("cycle.padA");
            expectEquals (targets (go, note (5, 0x14)).joinIntoString (","), juce::String ("deck.hotcue1@0"));

            ControllerState party (ControllerPresets::findFor ("Party Mix II"));
            expectEquals (targets (party, note (6, 0x0B)).joinIntoString (","), juce::String ("set.padB.sampler"));
            expect (party.applyVariableTarget ("set.padB.sampler"));
            expectEquals (targets (party, note (6, 0x15)).joinIntoString (","), juce::String ("global.sampler6"));
            expectEquals (targets (party, note (5, 0x15)).joinIntoString (","), juce::String ("deck.hotcue2@0"));
        }

        beginTest ("CMD STUDIO 2a: one-shot MODE shift and ASSIGN modes");
        {
            ControllerState cmd (ControllerPresets::findFor ("CMD Studio 2a"));
            expect (cmd.preset != nullptr);
            if (cmd.preset == nullptr)
                return;

            const auto press = [&] (const juce::MidiMessage& m)
            {
                const auto list = targets (cmd, m);
                for (const auto& t : list)
                    cmd.applyVariableTarget (t.upToFirstOccurrenceOf ("@", false, false));
                return list.joinIntoString (",");
            };

            expectEquals (press (note (1, 0x02)), juce::String ("deck.play@0"));
            expectEquals (press (note (1, 0x32)), juce::String ("deck.play@1"));
            expectEquals (press (note (1, 0x16)), juce::String ("library.load@0"));
            expectEquals (press (note (1, 0x3C)), juce::String ("deck.hotcue3@1"));
            expectEquals (press (note (1, 0x42)), juce::String ("global.sampler8"));
            expectEquals (press (note (1, 0x0E)), juce::String ("global.sampler1"));
            expectEquals (press (cc (1, 0x33, 65)), juce::String ("deck.jog@1"));

            // MODE, then LOAD: AlbumWall, and the shift is gone again.
            expectEquals (press (note (1, 0x23)), juce::String ("cycle.shift"));
            expect (press (note (1, 0x46)).startsWith ("global.albumWallToggle"));
            expectEquals (press (note (1, 0x46)), juce::String ("library.load@1"));

            // MODE, then a hot cue deletes it; MODE twice cancels.
            press (note (1, 0x23));
            expect (press (note (1, 0x0A)).startsWith ("deck.deleteHotcue1@0"));
            press (note (1, 0x23));
            press (note (1, 0x23));
            expectEquals (press (note (1, 0x0A)), juce::String ("deck.hotcue1@0"));

            // ASSIGN A: loop mode on the left deck only; pressed again, back to tempo.
            expectEquals (press (note (1, 0x06)), juce::String ("deck.nudgeDown@0"));
            press (note (1, 0x08));
            expectEquals (press (note (1, 0x06)), juce::String ("deck.loopIn@0"));
            expectEquals (press (note (1, 0x36)), juce::String ("deck.nudgeDown@1"));
            expectEquals (targets (cmd, cc (1, 0x05, 65)).size(), 0);
            press (note (1, 0x09));
            expectEquals (press (cc (1, 0x05, 65)), juce::String ("fx.amount@0"));
            press (note (1, 0x09));
            expectEquals (press (cc (1, 0x05, 65)), juce::String ("deck.tempo@0"));
        }

        beginTest ("A SHIFT button the app holds (Traktor Kontrol X1 MK2)");
        {
            const auto* x1 = ControllerPresets::findForHid (0x17cc, 0x1220);
            expect (x1 != nullptr && x1->id == "native-instruments-traktor-kontrol-x1-mk2");
            ControllerState state (x1);

            expectEquals (targets (state, note (1, 0x1F)).joinIntoString (","), juce::String ("deck.play@0"));
            expectEquals (targets (state, note (2, 0x16)).joinIntoString (","), juce::String ("library.load@1"));
            expectEquals (targets (state, cc (1, 0x02, 64)).joinIntoString (","), juce::String ("fx.amount@0"));
            expectEquals (targets (state, note (1, 0x18)).joinIntoString (","), juce::String ("deck.hotcue1@0"));
            expectEquals (targets (state, note (3, 0x10)).joinIntoString (","), juce::String ("hold.shift.on"));

            expect (state.applyVariableTarget ("hold.shift.on", true));
            expectEquals (targets (state, note (2, 0x16)).joinIntoString (","), juce::String ("global.albumWallToggle"));
            expectEquals (targets (state, cc (1, 0x02, 64)).joinIntoString (","), juce::String ("mixer.high@0"));
            expectEquals (targets (state, note (1, 0x18)).joinIntoString (","), juce::String ("deck.deleteHotcue1@0"));
            expectEquals (targets (state, note (1, 0x1F)).joinIntoString (","), juce::String ("deck.play@0"));

            expect (state.applyVariableTarget ("hold.shift.on", false));
            expectEquals (targets (state, note (2, 0x16)).joinIntoString (","), juce::String ("library.load@1"));

            // set. acts on the press only; pads in sampler mode ignore SHIFT.
            expect (state.applyVariableTarget ("set.padB.sampler", false));
            expectEquals (targets (state, note (2, 0x19)).joinIntoString (","), juce::String ("deck.hotcue2@1"));
            state.applyVariableTarget ("set.padB.sampler");
            expectEquals (targets (state, note (2, 0x19)).joinIntoString (","), juce::String ("global.sampler6"));
            state.applyVariableTarget ("hold.shift.on");
            expectEquals (targets (state, note (2, 0x19)).joinIntoString (","), juce::String ("global.sampler6"));

            // The real report: SHIFT is byte 19 bit 0x04, deck A's PLAY byte 21 bit 0x01.
            juce::MemoryBlock before (23, true), after (23, true);
            static_cast<juce::uint8*> (after.getData())[19] = 0x04;
            static_cast<juce::uint8*> (after.getData())[21] = 0x01;
            const auto messages = x1->hid.decode (before, after, 1);
            bool shift = false, play = false;
            for (const auto& m : messages)
            {
                shift = shift || (m.isNoteOn() && m.getChannel() == 3 && m.getNoteNumber() == 0x10);
                play = play || (m.isNoteOn() && m.getChannel() == 1 && m.getNoteNumber() == 0x1F);
            }
            expect (shift && play);
        }

        beginTest ("DDJ-200: SHIFT + left jog moves the tree, SHIFT + right jog the tracks, SHIFT + CUE loads");
        {
            ControllerState ddj (ControllerPresets::findFor ("DDJ-200"));
            expect (ddj.preset != nullptr && ddj.preset->id == "pioneer-ddj-200");

            const auto list = [&] (const juce::MidiMessage& m) { return targets (ddj, m).joinIntoString (","); };

            expectEquals (list (note (1, 0x0C)), juce::String ("deck.cue@0"));
            expectEquals (list (cc (2, 0x21, 65)), juce::String ("deck.jog@1"));
            expectEquals (list (note (1, 0x36)), juce::String ("deck.jogTouch@0"));
            expectEquals (list (cc (1, 0x29, 65)), juce::String ("library.treeScroll"));
            expectEquals (list (cc (2, 0x29, 65)), juce::String ("library.scroll"));
            expectEquals (list (note (1, 0x47)), juce::String ("library.treeToggle"));
            expectEquals (list (note (1, 0x48)), juce::String ("library.load@0"));
            expectEquals (list (note (2, 0x48)), juce::String ("library.load@1"));
            expectEquals (list (note (2, 0x3F)), juce::String ("hold.shift.on"));

            expect (ddj.applyVariableTarget ("hold.shift.on", true));
            expectEquals (list (cc (1, 0x22, 63)), juce::String ("library.treeScroll"));
            expectEquals (list (cc (2, 0x21, 65)), juce::String ("library.scroll"));
            expectEquals (list (note (2, 0x0C)), juce::String ("library.load@1"));
            expect (list (note (1, 0x36)).isEmpty());          // no scratch while browsing
            expectEquals (list (note (1, 0x36, false)), juce::String ("deck.jogTouch@0")); // letting go always counts

            expect (ddj.applyVariableTarget ("hold.shift.on", false));
            expectEquals (list (cc (1, 0x22, 63)), juce::String ("deck.jog@0"));

            for (const auto& m : ddj.preset->mappings)
                if (m.target.id == "library.scroll" || m.target.id == "library.treeScroll")
                    expectEquals (m.ticksPerTurn, 24);
        }

        beginTest ("Mapping options are saved");
        {
            MidiMapping m;
            m.device = "DDJ-RB";
            m.channel = 2;
            m.isNote = false;
            m.number = 0x21;
            m.mode = MidiMapping::Mode::relativeOffset;
            m.invert = true;
            m.when = "padA=loop";
            m.target = { MidiSpecial::jog, 1 };

            const auto back = MidiMapping::fromXml (*m.toXml());
            expect (back.has_value());
            if (back.has_value())
            {
                expect (back->mode == MidiMapping::Mode::relativeOffset && back->invert && back->when == m.when);
                expect (back->target == m.target && back->sameControl (m));
            }
        }

        beginTest ("Jog touch, pitch bend, 14-bit faders, LEDs and start-up messages");
        {
            const auto xml = juce::XmlDocument::parse (R"(
                <CONTROLLER id="test" name="Test" match="testdev">
                  <INIT bytes="F0 00 20 7F 03 01 F7"/>
                  <INIT bytes="B0 7F 7F"/>
                  <DECKS ch="1 2">
                    <MAP note="0x36" target="deck.jogTouch"/>
                    <MAP cc="0x21" mode="relative64" ticks="2048" target="deck.jog"/>
                    <MAP pitch="yes" target="deck.tempo"/>
                    <MAP cc="0x13" lsb="0x33" target="mixer.volume"/>
                    <MAP note="0x0B" target="deck.play" led="0x4B" ledch="3 4" on="0x15" off="0x01"/>
                    <MAP note="0x40" target="deck.vinyl"/>
                    <LED cc="0x02" target="deck.vu" off="0" max="0x7F"/>
                  </DECKS>
                  <GLOBAL ch="7">
                    <LED note="0x50" target="deck.sync@1"/>
                  </GLOBAL>
                </CONTROLLER>)");
            expect (xml != nullptr);
            juce::StringArray errors;
            const auto p = ControllerPreset::fromXml (*xml, errors);
            expect (errors.isEmpty(), errors.joinIntoString ("\n"));

            expectEquals ((int) p.init.size(), 2);
            if (p.init.size() == 2)
            {
                expect (p.init[0].isSysEx());
                expect (p.init[1].isController() && p.init[1].getControllerNumber() == 0x7F);
            }

            ControllerState state (&p);
            expectEquals (targets (state, note (2, 0x36)).joinIntoString (","), juce::String ("deck.jogTouch@1"));
            expectEquals (targets (state, juce::MidiMessage::pitchWheel (1, 9000)).joinIntoString (","), juce::String ("deck.tempo@0"));
            expectEquals (targets (state, cc (2, 0x33, 5)).joinIntoString (","), juce::String ("mixer.volume@1"));
            expect (targets (state, note (7, 0x50)).isEmpty()); // LED elements are never read
            expect (targets (state, cc (1, 0x02, 64)).isEmpty());

            for (const auto& m : p.mappings)
            {
                if (m.target == MidiTarget { "deck.play", 1 })
                    expect (m.ledNumber == 0x4B && m.ledChannel == 4 && m.ledOn == 0x15 && m.ledOff == 1);
                if (m.target == MidiTarget { MidiSpecial::jog, 0 })
                    expectEquals (m.ticksPerTurn, 2048);
                if (m.target.id == MidiSpecial::vu)
                    expect (m.outputOnly && m.ledMax == 0x7F);
            }

            // Meters must be LED elements, and bad LED values are reported.
            juce::StringArray more;
            ControllerPreset::fromXml (*juce::XmlDocument::parse (R"(
                <CONTROLLER id="bad" name="Bad" match="bad">
                  <GLOBAL ch="1"><MAP cc="1" target="master.vu"/><MAP note="2" target="deck.play@0" on="300"/></GLOBAL>
                </CONTROLLER>)"), more);
            expectEquals (more.size(), 2);

            MidiMapping knob;
            knob.mode = MidiMapping::Mode::incDec;
            expect (knob.stepsFor (0) == 1 && knob.stepsFor (127) == -1);
            knob.mode = MidiMapping::Mode::relativeOffset;
            expect (knob.stepsFor (0) == 0 && knob.stepsFor (65) == 1 && knob.stepsFor (60) == -4);
            knob.mode = MidiMapping::Mode::incDec;
            knob.invert = true;   // 127 = one step forward, 1 = one step back
            expect (knob.stepsFor (127) == 1 && knob.stepsFor (1) == -1);

            MidiMapping bend;
            bend.isPitchBend = true;
            bend.channel = 3;
            bend.target = { MidiParams::tempo, 0 };
            bend.mode = MidiMapping::Mode::absolute;
            const auto back = MidiMapping::fromXml (*bend.toXml());
            expect (back.has_value() && back->isPitchBend && back->matches ({}, juce::MidiMessage::pitchWheel (3, 100)));
            expect (back.has_value() && ! back->matches ({}, cc (3, 0, 1)));
        }

        beginTest ("HID reports become MIDI messages");
        {
            juce::StringArray errors;
            const auto preset = ControllerPreset::fromXml (*juce::XmlDocument::parse (R"(
                <CONTROLLER id="hid-test" name="HID Test" hid="06f8:b105" hidout="0 4">
                  <HID byte="0" mask="0x01" note="0x10"/>
                  <HID byte="0" mask="0x02" note="0x11" invert="yes"/>
                  <HID byte="1" cc="0x20"/>
                  <HID byte="2" size="16" max="4095" cc="0x21" lsb="0x41"/>
                  <HID byte="4" kind="delta" cc="0x30"/>
                  <HID byte="5" kind="counter" cc="0x31"/>
                  <HIDOUT byte="1" mask="0x04" note="0x10"/>
                  <HIDOUT byte="3" cc="0x20"/>
                  <GLOBAL ch="1"><MAP note="0x10" target="deck.play@0"/></GLOBAL>
                </CONTROLLER>)"), errors);
            expect (errors.isEmpty(), errors.joinIntoString ("; "));
            expect (preset.hid.isHid() && preset.hid.vendor == 0x06f8 && preset.hid.product == 0xb105);
            expectEquals ((int) preset.hid.inputs.size(), 6);

            {
                juce::StringArray e2;
                const auto multi = ControllerPreset::fromXml (*juce::parseXML (R"(
                    <CONTROLLER id="m" name="M" hid="057e:0306 0x57e:0x330" hidusage="0xff01 0x1" hidif="3">
                      <HID byte="0" mask="0x01" note="0x10"/>
                    </CONTROLLER>)"), e2);
                expect (e2.isEmpty(), e2.joinIntoString ("; "));
                expect (multi.hid.answers (0x57e, 0x306) && multi.hid.answers (0x57e, 0x330, 0xff01, 1, 3));
                expect (! multi.hid.answers (0x57e, 0x331));
                expect (! multi.hid.answers (0x57e, 0x306, 0x0001, 6, 3), "another collection");
                expect (! multi.hid.answers (0x57e, 0x306, 0xff01, 1, 0), "another interface");
            }

            const auto report = [] (std::initializer_list<int> bytes)
            {
                juce::MemoryBlock b;
                for (auto v : bytes) { const auto c = (juce::uint8) v; b.append (&c, 1); }
                return b;
            };

            // First report: a pressed button and the knobs' positions; the inverted button
            // reads 1 = released.
            const auto first = report ({ 0x03, 64, 0xFF, 0x0F, 0, 250 });
            auto messages = preset.hid.decode ({}, first);
            expectEquals ((int) messages.size(), 4); // note 0x10 on, CC 0x20, CC 0x21 + LSB
            expect (messages[0].isNoteOn() && messages[0].getNoteNumber() == 0x10);
            expect (messages[1].isController() && messages[1].getControllerNumber() == 0x20 && messages[1].getControllerValue() == 32); // 64 of 255
            expect (messages[2].getControllerValue() == 127 && messages[3].getControllerNumber() == 0x41);

            // Button released, inverted button pressed, two steps back, the counter wraps
            // from 250 to 2 = 8 steps forward.
            const auto second = report ({ 0x00, 64, 0xFF, 0x0F, 0xFE, 2 });
            messages = preset.hid.decode (first, second);
            expectEquals ((int) messages.size(), 4);
            expect (messages[0].isNoteOff() && messages[0].getNoteNumber() == 0x10);
            expect (messages[1].isNoteOn() && messages[1].getNoteNumber() == 0x11);
            expect (messages[2].getControllerNumber() == 0x30 && messages[2].getControllerValue() == 126);
            expect (messages[3].getControllerNumber() == 0x31 && messages[3].getControllerValue() == 8);

            // Nothing changed: nothing sent (a delta field repeats only while it is not 0).
            const auto third = report ({ 0x00, 64, 0xFF, 0x0F, 0x00, 2 });
            expect (preset.hid.decode (third, third).empty());

            // LEDs: a bit and a whole byte.
            juce::MemoryBlock leds (4, true);
            expect (preset.hid.setLed (leds, 0, 1, true, 0x10, 127));
            expect (preset.hid.setLed (leds, 0, 1, false, 0x20, 99));
            expect (! preset.hid.setLed (leds, 0, 1, true, 0x55, 127));
            expectEquals ((int) static_cast<const juce::uint8*> (leds.getData())[1], 0x04);
            expectEquals ((int) static_cast<const juce::uint8*> (leds.getData())[3], 99);
            preset.hid.setLed (leds, 0, 1, true, 0x10, 0);
            expectEquals ((int) static_cast<const juce::uint8*> (leds.getData())[1], 0);

            // A signed 16-bit slider from -1000 to 1000 (0 in the middle).
            {
                juce::StringArray e4;
                const auto sl = ControllerPreset::fromXml (*juce::parseXML (R"(
                    <CONTROLLER id="s" name="S" hid="08e4:0157">
                      <HID byte="0" size="16" signed="yes" min="-1000" max="1000" cc="0x05"/>
                    </CONTROLLER>)"), e4);
                expect (e4.isEmpty(), e4.joinIntoString ("; "));
                const auto at = [&sl, &report] (int v)
                {
                    const auto u = v & 0xFFFF;
                    const auto m = sl.hid.decode ({}, report ({ u & 0xFF, u >> 8 }));
                    return m.size() == 1 ? m[0].getControllerValue() : -1;
                };
                expectEquals (at (-1000), 0);
                expectEquals (at (0), 64);
                expectEquals (at (1000), 127);
            }

            // Two LED reports: each HIDOUT writes only into its own.
            {
                juce::StringArray e3;
                const auto two = ControllerPreset::fromXml (*juce::parseXML (R"(
                    <CONTROLLER id="two" name="Two" hid="17cc:1320" hidout="0x80 4 0x81 2">
                      <HID byte="0" mask="0x01" note="0x10"/>
                      <HIDOUT byte="3" note="0x10"/>
                      <HIDOUT report="0x81" byte="1" note="0x11"/>
                    </CONTROLLER>)"), e3);
                expect (e3.isEmpty(), e3.joinIntoString ("; "));
                juce::MemoryBlock top (4, true), bottom (2, true);
                expect (two.hid.setLed (top, 0x80, 1, true, 0x10, 100) && ! two.hid.setLed (top, 0x80, 1, true, 0x11, 100));
                expect (two.hid.setLed (bottom, 0x81, 1, true, 0x11, 50) && ! two.hid.setLed (bottom, 0x81, 1, true, 0x10, 50));
                expectEquals ((int) static_cast<const juce::uint8*> (bottom.getData())[1], 50);
            }

            // HID presets answer only their own device name, never a MIDI input's name.
            expect (ControllerPresets::findFor ("HID: Nothing Like This") == nullptr);
            for (const auto& p : ControllerPresets::getBuiltIn())
                if (p.hid.isHid())
                {
                    expect (ControllerPresets::findFor (ControllerPresets::hidDeviceName (p)) == &p);
                    expect (ControllerPresets::findForHid (p.hid.vendor, p.hid.product) == &p);
                }

            // A bad element is reported.
            juce::StringArray bad;
            ControllerPreset::fromXml (*juce::XmlDocument::parse (R"(
                <CONTROLLER id="bad" name="Bad" hid="1:2"><HID byte="0" size="12" cc="1"/></CONTROLLER>)"), bad);
            expect (! bad.isEmpty());
        }

        beginTest ("Sampler");
        {
            for (int s = 0; s < Sampler::numSlots; ++s)
            {
                const auto sound = Sampler::makeBuiltIn (s);
                expect (sound != nullptr && sound->audio.getNumSamples() > 4000, Sampler::getBuiltInName (s));
                if (sound != nullptr)
                {
                    const auto peak = sound->audio.getMagnitude (0, sound->audio.getNumSamples());
                    expect (peak > 0.5f && peak < 0.75f, Sampler::getBuiltInName (s));
                    expect (sound->getReferenceCount() > 0 && sound->audio.getNumSamples() < 44100 * 3);
                }
            }

            Sampler sampler;
            sampler.prepare (48000.0);
            juce::AudioBuffer<float> out (2, 512);

            const auto renderPeak = [&]
            {
                out.clear();
                sampler.render (out.getWritePointer (0), out.getWritePointer (1), 512);
                return out.getMagnitude (0, 512);
            };

            expectEquals (renderPeak(), 0.0f);
            sampler.trigger (6); // kick
            expect (renderPeak() > 0.01f);
            expect (sampler.isPlaying (6));
            sampler.stop (6);
            expectEquals (renderPeak(), 0.0f);
            expect (! sampler.isPlaying (6));

            // A short sound ends by itself.
            Sampler::Sound::Ptr blip (new Sampler::Sound());
            blip->audio.setSize (2, 100);
            blip->audio.clear();
            blip->audio.setSample (0, 10, 1.0f);
            blip->audio.setSample (1, 10, 1.0f);
            sampler.setSound (0, blip);
            sampler.trigger (0);
            expect (renderPeak() > 0.0f);
            expect (! sampler.isPlaying (0));
            expectEquals (renderPeak(), 0.0f);

            sampler.volume = 0.0f;
            sampler.trigger (6);
            expectEquals (renderPeak(), 0.0f);
        }
    }
};

static ControllerTests controllerTests;

} // namespace bati
