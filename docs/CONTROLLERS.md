# MIDI controllers

FluidoDJ has a built-in mapping for these controllers. It loads by itself when the
controller is connected (the MIDI input's name is recognised), so the controller works
without any setup. Everything can still be changed with **MIDI LEARN**: a control you
learn replaces the built-in mapping of that control only, and it is saved apart (in the
user's `mappings.batimidi`). Right-clicking a control in LEARN also silences the built-in
controls for it. **Preferences > Controllers** lists the connected controllers, turns a
built-in mapping off, and goes back to the built-in mapping (forgets what was learned).

**HID controllers** (Windows): some controllers are not MIDI devices but USB HID devices.
FluidoDJ opens those that have a built-in preset (found by their USB vendor and product
numbers) and turns what they send into MIDI messages from a device called
"HID: *model*", so MIDI LEARN, LEDs and Preferences > Controllers work the same for them.
The file format is described in `src/control/HidReport.h`.

| Controller | MIDI input name (matched) | Source of the MIDI messages | Tried on the hardware |
|---|---|---|---|
| Pioneer DDJ-RB | `DDJ-RB` | Pioneer DJ, *DDJ-RB List of MIDI messages* | Not yet (TekTek tests first) |
| Pioneer DDJ-400 | `DDJ-400` | Pioneer DJ, *DDJ-400 List of MIDI messages* v1.00 | No |
| Pioneer DDJ-FLX4 | `DDJ-FLX4` | AlphaTheta, *DDJ-FLX4 MIDI message List* E1 | No |
| Pioneer DDJ-200 | `DDJ-200` | Pioneer DJ, *DDJ-200 List of MIDI messages* E2 | No |
| AlphaTheta DDJ-FLX2 | `DDJ-FLX2` | AlphaTheta, *DDJ-FLX2 List of MIDI Messages* E1 | No |
| Hercules DJControl Inpulse 200 MK3 | contains `Inpulse 200` | Guillemot, *MIDI commands of Hercules DJControl Inpulse 200* V1.0. The MK3's own list is not published: its messages are assumed to follow the Inpulse 200/300 scheme | No, least certain |
| Hercules DJControl Starlight | contains `Starlight` | Hercules DJControl MIDI scheme, as used by the Mixxx Starlight mapping made with Hercules support (numbers only) | No |
| Numark Mixtrack Go | `Mixtrack Go` | Numark publishes none: community Mixxx mapping (numbers only) | No |
| Numark Party Mix II | `Party Mix II` / `MKII` / `2` | Numark publishes none: community Mixxx mapping (numbers only) | No |
| Pioneer DDJ-SB | `DDJ-SB` | Numbers from the Mixxx mapping (Pioneer's list could not be downloaded) | No |
| Pioneer DDJ-SB2 | `DDJ-SB2` | Numbers from the Mixxx mapping | No |
| Pioneer DDJ-SB3 | `DDJ-SB3` | Numbers from the Mixxx mapping | No |
| Pioneer DDJ-SX | `DDJ-SX` | Numbers from the Mixxx mapping | No |
| Denon MC4000 | contains `MC4000` | Numbers from the Mixxx mapping | No |
| Denon MC7000 | contains `MC7000` | Numbers from the Mixxx mapping | No |
| Denon MC6000MK2 | contains `MC6000` | Numbers from the Mixxx mapping; no LED feedback yet | No |
| Denon MC3000 | contains `MC3000` | Numbers from the Mixxx mapping; tempo fader assumed (pitch bend); no LED feedback yet | No |
| Denon DN-SC2000 | contains `SC2000` | Numbers from the Mixxx mapping; media player; tempo fader not mapped | No |
| Denon DN-HS5500 | contains `HS5500` | Numbers from the Mixxx mapping; media player | No |
| Hercules DJControl Inpulse 300 | contains `Inpulse 300` | Numbers from the Mixxx mapping | No |
| Hercules DJControl Inpulse 500 | contains `Inpulse 500` | Numbers from the Mixxx mapping; 14-bit faders | No |
| Hercules DJControl Jogvision | contains `Jogvision` | Numbers from the Mixxx mapping | No |
| Hercules DJControl Compact | contains `DJControl Compact` | Numbers from the Mixxx mapping; no channel faders or filter in the mapping | No |
| Hercules DJControl MIX | contains `DJControl MIX` | Numbers from the Mixxx mapping | No |
| Hercules DJ Control AIR | contains `DJ Control AIR` | Numbers from the Mixxx mapping | No |
| Hercules DJ Control Instinct | contains `DJ Control Instinct` | Numbers from the Mixxx mapping | No |
| Hercules DJ Control MP3 e2 / MP3 LE / Glow | contains `DJ Control MP3 e2`, `MP3 LE` or `Glow` | Numbers from the Mixxx mapping; which PITCH BEND and folder button is up is assumed | No |
| Hercules DJ Control MP3 (MIDI mode) | contains `DJ Control MP3` | Numbers from the Mixxx mapping; FX buttons hold hot cues 1-3; no sampler | No |
| Hercules DJ Console Mk4 | contains `DJ Console Mk4` | Numbers from the Mixxx mapping | No |
| Hercules DJ Console Mk2 (MIDI mode) | contains `DJ Console Mk2` | Numbers from the Mixxx mapping; FX buttons hold hot cues 1-3; no sampler | No |
| Hercules DJ Console Mac Edition | contains `DJ Console Mac` | Numbers from the Mixxx mapping; no hot cues or sampler; jog assumed endless | No |
| Hercules DJ Console RMX (MIDI mode) | contains `DJ Console RMX` | Numbers from the Mixxx mapping; no hot cues or sampler | No |
| Hercules DJ Console RMX Advanced | contains `DJ Console RMX Advanced` | Numbers from the Mixxx mapping; no sampler | No |
| Hercules DJ Console RMX 2 | contains `DJ Console RMX2` | Numbers from the Mixxx mapping; sampler pads 1-4 only | No |
| Hercules DJ Control Steel | contains `DJ Control Steel` | Numbers from the Mixxx mapping; no sampler | No |
| Hercules DJ Console 4-Mx | contains `DJ Console 4-Mx` | Numbers from the Mixxx mapping; decks C and D play on FluidoDJ's two decks | No |
| Numark Mixtrack Platinum FX | contains `Mixtrack Platinum FX` | Numbers from the Mixxx mapping; decks 3 and 4 play on decks A and B | No |
| Numark Mixtrack Platinum | contains `Mixtrack Platinum` | Numbers from the Mixxx mapping; tempo fine part on CC 0x77 | No |
| Numark Mixtrack Pro FX | contains `Mixtrack Pro FX` | Numbers from the Mixxx mapping | No |
| Numark Mixtrack (Pro) 3 | contains `Mixtrack 3` or `Mixtrack Pro 3` | Numbers from the Mixxx mapping; no gain knobs | No |
| Numark Mixtrack (Pro) II | contains `Mixtrack II`, `Mixtrack 2` or `Mixtrack Pro II` | Numbers from the Mixxx mapping; no filter or gain | No |
| Numark Mixtrack Pro | contains `Mixtrack Pro` | Numbers from the Mixxx mapping; hot cues 1-3, no filter or sampler | No |
| Numark Mixtrack | contains `Mixtrack` | Numbers from the Mixxx mapping; no hot cues, filter, gain or sampler | No |
| Numark Party Mix | contains `Party Mix` | Numbers from the Mixxx mapping; no filter | No |
| Numark DJ2Go | contains `DJ2Go` | Numbers from the Mixxx mapping; no EQ, filter, hot cues or sampler | No |
| Numark DJ2GO2 Touch | contains `DJ2GO2` | Numbers from the Mixxx mapping; no channel faders | No |
| Numark NS4FX | contains `NS4FX` | Numbers from the Mixxx mapping; no sampler pads in the mapping | No |
| Numark NS6II | contains `NS6II` | Numbers from the Mixxx mapping | No |
| Numark NS7 | contains `NS7` | Numbers from the Mixxx mapping; platters send their position: not read yet | No |
| Numark V7 | contains `Numark V7` | Numbers from the Mixxx mapping; player; platter sends its position: not read yet | No |
| Numark Mixstream Pro | contains `Mixstream Pro` | Numbers from the Mixxx mapping; jog wheels send their position: not read yet | No |
| Numark Scratch | contains `Numark Scratch` | Numbers from the Mixxx mapping; mixer with pads, no decks | No |
| Numark iDJ Live II | contains `iDJ Live II` | Numbers from the Mixxx mapping; no pitch, filter, hot cues or sampler | No |
| Numark Total Control | contains `Total Control` | Numbers from the Mixxx mapping; no filter, hot cues or sampler | No |
| Numark Omni Control | contains `Omni Control` | Numbers from the Mixxx mapping; no filter, hot cues or sampler | No |
| Reloop Terminal Mix 2/4 | contains `Terminal Mix` | Numbers from the Mixxx mapping; decks 3 and 4 play on decks A and B | No |
| Reloop Mixage | contains `Mixage` | Numbers from the Mixxx mapping; no sampler | No |
| Reloop Beatmix 2/4 MK2 | contains `Beatmix 2 MK2`, `Beatmix 4 MK2` or `Beatmix MK2` | Numbers from the Mixxx mapping; no filter | No |
| Reloop Jockey 3 ME | contains `Jockey 3` | Numbers from the Mixxx mapping; no sampler | No |
| Reloop Digital Jockey 2 Controller Edition | contains `Digital Jockey 2` | Numbers from the Mixxx mapping; no filter, hot cues or sampler | No |
| Reloop Beatpad | contains `Beatpad` | Numbers from the Mixxx mapping | No |
| Vestax Typhoon / Spin | contains `Typhoon` or `Vestax Spin` | Numbers from the Mixxx mapping; no hot cues, filter or sampler | No |
| Vestax VCI-100 (also 3DEX edition and Hile mod) | contains `VCI-100` | Numbers from the Mixxx mapping; no filter, hot cues or sampler | No |
| Vestax VCI-100MKII | contains `VCI-100MKII` or `VCI-102` | Numbers from the Mixxx mapping; no sampler | No |
| Vestax VCI-300 | contains `VCI-300` | Numbers from the Mixxx mapping; jog wheels send their position: not read yet | No |
| Vestax VCI-400 | contains `VCI-400` | Numbers from the Mixxx mapping | No |
| Behringer CMD Micro | contains `CMD Micro` | Numbers from the Mixxx mapping; no EQ, filter, hot cues or sampler | No |
| Behringer CMD STUDIO 4a | contains `CMD STUDIO 4a` | Numbers from the Mixxx mapping; no sampler | No |
| Behringer CMD STUDIO 2a | contains `CMD STUDIO 2a` | Numbers from the MIT community Mixxx mapping (smhg) and the VirtualDJ forum (pads); Mixxx ships no 2a mapping. MODE = one-shot SHIFT (SHIFT + LOAD = AlbumWall, SHIFT + HOTCUE deletes, SHIFT + PLAY = Key Lock, SHIFT + CUE = loop on/off, SHIFT + SYNC = master, SHIFT + VINYL = quantize). ASSIGN A / B turn PITCH and PITCH BEND into loop (in / out) or FX (on, next, amount). SAMPLES = sampler 1-4 left, 5-8 right. Least certain: SAMPLES pad numbers, LOAD vs headphone CUE (0x16 / 0x17). No filter | No |
| Behringer BCD2000 / BCD3000 | contains `BCD2000` or `BCD3000` | Numbers from the Mixxx mapping; no filter, hot cues or sampler | No |
| American Audio VMS2 | contains `VMS2` | Numbers from the Mixxx mapping; jog wheels send their position: not read yet; faders work inside the unit | No |
| American Audio VMS4 / VMS4.1 | contains `VMS4` | Numbers from the Mixxx mapping; jog wheels send their position: not read yet; faders work inside the unit | No |
| Gemini FirstMix | contains `FirstMix` | Numbers from the Mixxx mapping; no pitch faders, filters, hot cues or sampler | No |
| Stanton DJC.4 | contains `DJC.4` | Numbers from the Mixxx mapping; decks 3 and 4 play on decks A and B | No |
| Ion Discover DJ | contains `Discover DJ` | Numbers from the Mixxx mapping; tempo from the + / - buttons | No |
| Ion Discover DJ Pro | contains `Discover DJ Pro` | Numbers from the Mixxx mapping | No |
| DJ-Tech i-Mix Reload | contains `i-Mix Reload` | Numbers from the Mixxx mapping; jog wheels send notes: not read yet | No |
| Pioneer CDJ-850 / CDJ-2000 (MIDI mode) | `cdj850`, `cdj2000` | Numbers from the Mixxx mapping; player: one unit per deck, channel 1 = A, channel 2 = B | No |
| Pioneer CDJ-350 (MIDI mode) | `cdj350` | Numbers from the Mixxx mapping; player: one unit per deck, channel 1 = A, channel 2 = B; no hot cues | No |
| DJ-Tech CDJ-101 | `cdj101` | Numbers from the Mixxx mapping; player: one unit per deck, channel 1 = A, channel 2 = B; no hot cues | No |
| American Audio Radius 2000 | `radius2000` | Numbers from the Mixxx mapping; player: one unit per deck, channel 1 = A, channel 2 = B | No |
| Gemini CDMP-7000 | `cdmp7000` | Numbers from the Mixxx mapping; player: one unit per deck, channel 1 = A, channel 2 = B | No |
| DJ-Tech DJM-101 | `djm101` | Numbers from the Mixxx mapping; mixer only, no transport | No |
| DJ-Tech Mix-101 | `mix101` | Numbers from the Mixxx mapping; push-to-load not mapped | No |
| DJ-Tech Mixer One | `mixerone` | Numbers from the Mixxx mapping; four-channel mixer only; channels 3-4 drive decks A-B | No |
| Stanton SCS.1m | `scs1m` | Numbers from the Mixxx mapping | No |
| MixVibes U-Mix Control 2 | `umixcontrol2` | Numbers from the Mixxx mapping | No |
| MixVibes U-Mix Control Pro 2 | `umixcontrolpro2` | Numbers from the Mixxx mapping | No |
| Evolution X-Session | `xsession`, `evolutionxsession` | Numbers from the Mixxx mapping; no jog wheels or hot cues | No |
| M-Audio X-Session Pro | `xsessionpro` | Numbers from the Mixxx mapping; no jog wheels or hot cues | No |
| Korg KAOSS DJ | `kaossdj` | Numbers from the Mixxx mapping; touch pad left to the hardware | No |
| Kontrol DJ KDJ500 | `kdj500` | Numbers from the Mixxx mapping | No |
| Roland DJ-505 | `dj505` | Numbers from the Mixxx mapping; four decks; TR-S drum machine left to the hardware | No |
| Akai MPD24 | `mpd24` | Numbers from the Mixxx mapping; no jog or hot cues | No |
| Faderfox DJ2 | `faderfoxdj2` | Numbers from the Mixxx mapping; absolute jog encoders not mapped | No |
| Korg nanoKONTROL | `nanokontrol` | Numbers from the Mixxx mapping; scene 1 | No |
| MidiTech MidiControl | `miditech` | Numbers from the Mixxx mapping; keyboard | No |
| Novation Launchpad | `launchpad` | Numbers from the Mixxx mapping; pad grid with FluidoDJ's own layout | No |
| Novation Launchpad Mini | `launchpadmini` | Numbers from the Mixxx mapping; pad grid with FluidoDJ's own layout | No |
| Novation Launchpad MK2 | `launchpadmk2` | Numbers from the Mixxx mapping; pad grid with FluidoDJ's own layout | No |
| Novation Launchpad Mini MK3 | `lpminimk3` | Numbers from the Mixxx mapping; pad grid with FluidoDJ's own layout; switched to programmer mode | No |
| Tascam US-428 | `us428` | Numbers from the Mixxx mapping; wheel and crossfader not mapped | No |
| Mixman DM2 | `dm2`, `mixman` | Numbers from the Mixxx mapping; wheels not mapped | No |
| Korg nanoKONTROL2 | `nanokontrol2` | Numbers from the Mixxx mapping; FluidoDJ's own layout | No |
| DJ TechTools MIDI Fighter | `midifighter` | Numbers from the Mixxx mapping; FluidoDJ's own layout | No |
| DJ TechTools MIDI Fighter Spectra | `midifighterspectra` | Numbers from the Mixxx mapping; FluidoDJ's own layout | No |
| DJ TechTools MIDI Fighter Twister | `midifightertwister` | Numbers from the Mixxx mapping; FluidoDJ's own layout | No |
| Novation Dicer | `dicer` | Numbers from the Mixxx mapping; FluidoDJ's own layout | No |
| Wireless DJ App (iPad) | `wirelessdj` | Numbers from the Mixxx mapping; jog strip not mapped | No |
| Yaeltex MiniMixxx | `minimixxx` | Numbers from the Mixxx mapping; encoders left to MIDI Learn | No |
| Icon iControls | `icontrols` | Numbers from the Mixxx mapping; FluidoDJ's own layout | No |
| M-Vave SMC-Mixer | `smcmixer` | Numbers from the Mixxx mapping; FluidoDJ's own layout | No |
| Hercules P32 DJ | `p32dj` | Numbers from the Mixxx mapping; pad modes switched in the hardware; encoders left to MIDI Learn | No |
| Numark N4 | `numarkn4` | Numbers from the Mixxx mapping; four decks | No |
| Allen & Heath Xone:K1 / K2 / K3 | `xonek1`, `xonek2`, `xonek3` | Numbers from the Mixxx mapping; FluidoDJ's own layout; channel 15 | No |
| Native Instruments Traktor Kontrol X1 (MK1) | `kontrolx1`, `traktorx1` | Numbers from the Mixxx mapping; MIDI mode; the MK2 has its own HID preset | No |
| Behringer CMD MM-1 | `cmdmm1` | Numbers from the Mixxx mapping; FluidoDJ's own layout; channel 5 | No |
| Reloop Digital Jockey 2 Interface Edition | `digitaljockey2interface` | Numbers from the Mixxx mapping; no hot cues | No |
| Behringer DDM4000 | `ddm4000` | Numbers from the Mixxx mapping; faders, headphone buttons and crossfader only | No |
| Stanton SCS.3m | `scs3m` | Numbers from the Mixxx mapping; flat mode set at start | No |
| Akai LPD8 | `lpd8` | Numbers from the Mixxx mapping; factory program 1 numbers | No |
| Korg nanoPAD2 | `nanopad2` | Numbers from the Mixxx mapping; FluidoDJ's own layout | No |
| Soundless joyMIDI | `joymidi` | Numbers from the Mixxx mapping; joystick and motion sensor left to MIDI Learn | No |
| Icon P1-Nano | `p1nano` | Numbers from the Mixxx mapping; jog wheel not mapped | No |
| M-Vave SMK-25 II | `smk25` | Numbers from the Mixxx mapping; keyboard; knobs drive deck A | No |
| Arturia KeyLab Mk 1 | `keylab49` and the other sizes | Numbers from the Mixxx mapping; keyboard; knobs drive deck A | No |
| Electrix Tweaker | `tweaker` | Numbers from the Mixxx mapping; FluidoDJ's own layout | No |
| Intech TEK2 | `tek2` | Numbers from the Mixxx mapping; wheels, play and cue only | No |
| Hercules DJ Console (Mk1, HID) | USB 06f8:b000 | Numbers from the Mixxx mapping; HID; byte positions; hot cues 1-3 | No |
| Hercules DJ Console Mk2 (HID) | USB 06f8:b100 | Numbers from the Mixxx mapping; HID; byte positions; MIDI driver preset wins if both appear | No |
| Hercules DJ Console RMX (HID) | USB 06f8:b101 | Numbers from the Mixxx mapping; HID; byte positions; keypads = hot cues 1-6 | No |
| Hercules DJ Control MP3 (HID) | USB 06f8:d001 | Numbers from the Mixxx mapping; HID; byte positions; MIDI driver preset wins if both appear | No |
| Native Instruments Traktor Kontrol F1 | USB 17cc:1120 | Numbers from the Mixxx mapping; HID; byte positions; pads = hot cues A/B + sampler, CAPTURE = AlbumWall | No |
| Native Instruments Traktor Kontrol S2 Mk1 | USB 17cc:1101 | Numbers from the Mixxx mapping; HID; byte positions | No |
| Native Instruments Traktor Kontrol S2 MK2 | USB 17cc:1320 | Numbers from the Mixxx mapping; HID; byte positions; USB id from a VirtualDJ forum answer | No |
| Native Instruments Traktor Kontrol Z1 | USB 17cc:1210 | Numbers from the Mixxx mapping; HID; byte positions; mixer only | No |
| Native Instruments Traktor Kontrol X1 MK2 | USB 17cc:1220 | Numbers from a community Mixxx HID script; HID (its normal mode, not MIDI mode); byte positions; SHIFT handled by FluidoDJ; touch strip and displays not used | No |
| Native Instruments Traktor Kontrol S2 MK3 | USB 17cc:1710 | Numbers from the Mixxx mapping; HID; byte positions; pads 5-8 = sampler | No |
| Native Instruments Traktor Kontrol S3 | USB 17cc:1900 | Numbers from the Mixxx mapping; HID; byte positions; decks C/D and mixer channels 3/4 unused | No |
| Native Instruments Traktor Kontrol S4 MK2 | USB 17cc:1310 | Numbers from the Mixxx mapping; HID; byte positions; REMIX buttons = sampler; decks C/D unused | No |
| Native Instruments Traktor Kontrol S4 MK3 | USB 17cc:1720 | Numbers from the Mixxx mapping; HID; byte positions; motor wheels not driven; decks C/D unused | No |
| Native Instruments Traktor MX2 | USB 17cc:2420 | Numbers from the Mixxx mapping; HID; byte positions; pads 5-8 = sampler | No |
| Pioneer CDJ (HID mode) | USB 08e4:0157, 014b, 014a | Numbers from the Mixxx mapping; HID; byte positions; one player, deck A; no LEDs | No |
| EKS Otus | USB 1157:0300 | Numbers from the Mixxx mapping; HID; byte positions; no LEDs | No |
| Nintendo Wii Remote | Bluetooth 057e:0306, 0330 | Numbers from the Mixxx mapping; HID; byte positions; deck A buttons only | No |
| Sony SIXAXIS | USB 054c:0268 | Numbers from the Mixxx mapping; HID; byte positions; buttons only | No |

Only MIDI message numbers (facts about the hardware) were taken from the Mixxx mappings;
no code or text from them is in FluidoDJ. Since 2026-12-07 this is the rule for every new
model (the makers' lists can't be downloaded from where the presets are written). The
models still to do are in [CONTROLLER-PLAN.md](CONTROLLER-PLAN.md).

The mappings are XML files in [`resources/controllers`](../resources/controllers), embedded
in the app at build time. The format is described in `src/control/ControllerPresets.h`.
Fixing a control after trying it on the hardware is a one-line change there.

## What the controls do

The same layout on every controller, as far as its controls allow:

| Control | Action |
|---|---|
| PLAY, CUE, SYNC | Play/pause, cue, sync. SHIFT + SYNC: make master (where SHIFT + SYNC is free) |
| Tempo fader | Tempo, with soft takeover (moves only after passing the current value) |
| Jog wheel (top and ring) | Playing: nudge (speeds the deck up or slows it down while turning). Paused: search. Touching the top in **vinyl mode**: scratch (the audio follows the wheel) |
| VINYL (where there is one) | Vinyl mode on/off for that deck. On by default; on controllers with a touch-sensitive jog and no VINYL button it stays on |
| Channel fader, TRIM, EQ, FILTER / CFX | Same controls of the deck's mixer strip |
| Crossfader, MASTER, HEADPHONES level and mix, CUE | Same controls of the master section |
| Browser knob, push | Move in the track list, enlarge the library |
| LOAD | Load the selected track on that deck |
| **SHIFT + LOAD** | **AlbumWall: Take Over / Back** (takes over when AlbumWall plays, goes back when taken over) |
| LOOP IN / OUT, RELOOP/EXIT, 4 BEAT | Loop in, loop out, loop on/off. SHIFT + IN/OUT: halve/double (DDJ-400, FLX4) |
| CUE/LOOP CALL ◀ ▶ | Beatjump back/forward |
| FX buttons and knobs | The mixer's shared FX units (deck 1 / left side = FX 1, deck 2 / right side = FX 2): on/off, next effect, parameter (BEAT ◀ ▶), dry/wet (LEVEL/DEPTH) |

Pads, by pad mode:

| Pad mode | Pads |
|---|---|
| HOT CUE | Hotcues 1-8 (1-4 on four-pad controllers). SHIFT + pad deletes |
| BEAT LOOP / LOOP / ROLL (SLICER on the DDJ-RB) | 1 loop on/off, 2 halve, 3 double, 4 loop in, 5 loop out, 7 beatjump back, 8 forward. Four pads: 1 loop on/off, 2 halve, 3 double, 4 beatjump forward |
| BEAT JUMP | Beatjump back (1, 5) and forward (2, 6) |
| PAD FX / FX | 1 FX on/off, 2 next effect, 3/4 parameter down/up, 5/6 dry/wet down/up |
| SAMPLER | Sampler sounds 1-8. Four-pad controllers: deck A pads play 1-4, deck B pads 5-8 |

The **Sampler** is new with the controller mappings: eight one-shot sounds played over the
mix (after the decks and AlbumWall, before the master level). Each slot has a built-in
sound made by the app (air horn, siren, laser, riser, impact, clap, kick, snare roll) until
the user picks an audio file in **Preferences > Sampler** (up to 30 seconds). The Sampler
1-8 actions can also have keyboard keys.

### Controller notes

- **DDJ-RB**: pad modes HOT CUE, PAD FX1, SLICER (FluidoDJ has no slicer, so these pads hold
  the loop controls), SAMPLER; SHIFT + mode button: BEAT JUMP. FX1 and FX2 drive FX 1 and FX 2. SHIFT + LOOP IN: loop on/off; SHIFT + LOOP OUT: double.
- **DDJ-400**: BEAT FX drives FX 1; the CH SELECT switch assigns deck 1, deck 2 or both (MASTER) to it.
- **DDJ-FLX4**: as the DDJ-400; the FX CH SELECT switch assigns deck 1, deck 2 or both to FX 1.
- **DDJ-200**: no browser, LOAD, trim or master knob. As in Traktor's browser, SHIFT + the
  left jog wheel moves through the library tree and SHIFT + PLAY on the left deck opens or
  closes the selected folder; SHIFT + the right jog wheel moves through the tracks (one row
  every 24 wheel steps; a jog turned with SHIFT held never scratches). SHIFT + CUE loads the
  selected track on that deck. Pads are hotcues; SHIFT + pad plays the
  sampler. TRANSITION FX switches the FX on both decks. No free button for AlbumWall.
- **DDJ-FLX2**: no browser or LOAD. Pad modes 1-4 (SHIFT + BEAT SYNC, then a pad): hotcues,
  FX, loops, sampler. **SMART FADER** is AlbumWall Take Over / Back.
- **Inpulse 200 MK3**: **ASSIST./PREP.** is AlbumWall Take Over / Back. SHIFT + HIGH: gain.
- **Starlight**: no browser or LOAD; SHIFT + FILTER: FX dry/wet, SHIFT + BASS: FX parameter.
  No free button for AlbumWall. Its base lights stay in their automatic mode.
- **Mixtrack Go**: the pads send the same notes in every mode, so FluidoDJ keeps the mode:
  MODE cycles hotcue, loop, FX, sampler. FILTER/LOW is the filter.
- **DDJ-SB, DDJ-SB2, DDJ-SB3, DDJ-SX**: FX1 is deck A's FX and FX2 deck B's (1: on/off,
  2: next effect, 3: parameter up, SHIFT + 3: down; knob: dry/wet, SHIFT + knob: parameter).
  SB2, SB3 and SX are four-deck controllers: their decks 3 and 4 drive decks A and B. Roll and
  slicer pads hold loop and beat jump controls (FluidoDJ has no roll or slicer yet).
- **Denon MC4000, MC7000, MC6000MK2, MC3000**: FX1 is deck A's FX and FX2 deck B's. VINYL is
  kept by FluidoDJ. MC7000: pad mode buttons CUE (hotcues 1-8), ROLL / CUE LOOP (loops) and
  SAMPLER (sounds 1-8). MC6000MK2 and MC3000 send decks 1-4 on MIDI channels 1, 3, 2, 4 and
  tempo as pitch bend; their button LEDs use a scheme FluidoDJ does not drive yet. No free
  control for AlbumWall on the Denon controllers.
- **Media players (Denon DN-SC2000, DN-HS5500)**: one deck per unit, MIDI channel 1 = deck A,
  channel 2 = deck B. Transport, jog, hotcues and loops; no mixer.
- **Party Mix II**: CUE, LOOP, SAMPLER and EFFECT pick the pad mode (kept by FluidoDJ).
  No SHIFT, so no AlbumWall button. Its light show stays in its automatic mode.
- **Traktor Kontrol X1 MK2** (left half = deck A, right half = deck B): FX knobs = dry/wet,
  FX parameter, filter, volume; with SHIFT: gain, high, mid, low. FX buttons: FX on/off (SHIFT:
  next effect), headphone cue, loop halve and double (SHIFT: beat jump back and forward). FX
  assign 1 / 2: pads play hot cues / sampler slots (deck A 1-4, deck B 5-8); SHIFT + hot cue
  pad deletes it. Deck encoders nudge (playing) or move (stopped) the track, push = loop on/off.
  Browse knob scrolls, push = library mode (SHIFT: quantize). SHIFT + LOAD: AlbumWall Take
  Over / Back. FLUX = key lock; SHIFT + SYNC: make master. No tempo fader or crossfader (use
  SYNC and the volume knobs). Keep it in its normal mode, not MIDI mode.

## LEDs

Buttons with an on/off state (play, sync, loop, FX, headphone cue, hotcues, sampler pads, vinyl)
get LED feedback on the controller's MIDI output. By default it uses the same message as the
button (velocity 127 = on, 0 = off); a preset can send it to another note or channel and use
other values (colours on RGB pads, a dim "off"). Level meters on the controller follow the deck
and master levels (a dB scale from -48 dB to 0 dB). A preset can also send messages when the
controller is found (for example the SysEx that puts its LEDs in "computer" mode).

## Other controller messages

- **Pitch bend**: tempo faders that send the MIDI pitch bend (14 bits).
- **14-bit faders**: a fader that sends its value on two CCs (high and low 7 bits) moves in
  16384 steps.
- **Four-deck controllers**: until FluidoDJ has four decks, decks 3 and 4 of the controller
  drive decks A and B.
