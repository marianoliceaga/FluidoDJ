# Controller coverage plan

TekTek asked (2026-12-07) for every controller that Mixxx supports. Mixxx's code and mappings
are GPL, so none of them is copied: each FluidoDJ preset is written from the maker's published
MIDI/HID table. Where the maker publishes none, only the message numbers (facts about the
hardware) are taken from the Mixxx mapping, and everything else is FluidoDJ's own.

This list is the models in Mixxx's `res/controllers` (names only). Status: **done** (a FluidoDJ
preset exists), **pending**, **not needed (Windows only)**, **not a device** (a generic Mixxx setup, not tied to hardware), **not mapped** (listed at the end), **later (script-only)** (the Mixxx mapping does almost everything in
JavaScript, so its message numbers alone say little; these need more reading). None is tried on hardware. HID models use the HID layer (Windows, hidapi); their byte and bit positions come from the Mixxx HID scripts.

| Controller | Protocol | Status |
|---|---|---|
| Akai LPD8 | MIDI | done |
| Akai MPD24 | MIDI | done |
| Allen&Heath Xone K1/K2/K3 | MIDI | done |
| American Audio Radius 2000 CH1 | MIDI | done |
| American Audio Radius 2000 CH2 | MIDI | done |
| American Audio VMS2 | MIDI | done |
| American Audio VMS4/4.1 | MIDI | done |
| Arturia KeyLab Mk 1 | MIDI | done |
| Behringer BCD2000 | MIDI | done |
| Behringer BCD3000 | MIDI | done |
| Behringer BCD3000 Advanced | MIDI | done |
| Behringer BCR2000 | MIDI | not mapped (see below) |
| Behringer CMD Micro | MIDI | done |
| Behringer CMD MM-1 | MIDI | done |
| Behringer CMD STUDIO 4a | MIDI | done |
| Behringer DDM4000 | MIDI | done |
| Denon DN SC2000 | MIDI | done |
| Denon HS5500 | MIDI | done |
| Denon MC3000 v0.995 | MIDI | done |
| Denon MC4000 | MIDI | done |
| Denon MC6000MK2 | MIDI | done |
| Denon MC7000 | MIDI | done |
| DJ TechTools MIDI Fighter | MIDI | done |
| DJ TechTools MIDI Fighter Spectra | MIDI | done |
| DJ TechTools MIDI Fighter Twister | MIDI | done |
| DJ-Tech CDJ-101 | MIDI | done |
| DJ-Tech DJM-101 | MIDI | done |
| DJ-Tech i-Mix Reload | MIDI | done |
| DJ-Tech Kontrol One | MIDI | not mapped (see below) |
| DJ-Tech MIX-101 | MIDI | done |
| DJ-Tech Mixer One | MIDI | done |
| EKS Otus HID | HID | done |
| Electrix Tweaker | MIDI | done |
| Evolution X-Session | MIDI | done |
| FaderFox DJ2 | MIDI | done |
| Gemini CDMP-7000 L | MIDI | done |
| Gemini CDMP-7000 R | MIDI | done |
| Gemini FirstMix | MIDI | done |
| Hercules DJ Console 4-Mx | MIDI | done |
| Hercules DJ Console Mac Edition | MIDI | done |
| Hercules DJ Console MK1 | HID | done |
| Hercules DJ Console Mk2 | MIDI | done |
| Hercules DJ Console MK2 HID | HID | done |
| Hercules DJ Console MK4 | MIDI | done |
| Hercules DJ Console RMX | MIDI | done |
| Hercules DJ Console RMX Advanced | MIDI | done |
| Hercules DJ Console RMX HID | HID | done |
| Hercules DJ Console RMX2 | MIDI | done |
| Hercules DJ Control AIR | MIDI | done |
| Hercules DJ Control Instinct | MIDI | done |
| Hercules DJ Control MP3 | MIDI | done |
| Hercules DJ Control MP3 e2 / MP3 LE / Glow | MIDI | done |
| Hercules DJ Control MP3 HID | HID | done |
| Hercules DJ Control Steel | MIDI | done |
| Hercules DJControl Compact | MIDI | done |
| Hercules DJControl Inpulse 200 | MIDI | done |
| Hercules DJControl Inpulse 300 | MIDI | done |
| Hercules DJControl Inpulse 500 | MIDI | done |
| Hercules DJControl Jogvision | MIDI | done |
| Hercules DJControl MIX | MIDI | done |
| Hercules DJControl Starlight | MIDI | done |
| Hercules P32 DJ | MIDI | done |
| Icon iControls | MIDI | done |
| Icon P1-Nano MIDI 1 | MIDI | done |
| Intech TEK2 | MIDI | done |
| Ion Discover DJ | MIDI | done |
| Ion Discover DJ Pro | MIDI | done |
| Keith McMillen Instruments QuNeo | MIDI | not mapped (see below) |
| Kontrol DJ KDJ500 | MIDI | done |
| Korg KAOSS DJ | MIDI | done |
| Korg nanoKONTROL | MIDI | done |
| Korg nanoKONTROL2 | MIDI | done |
| Korg nanoPAD2 | MIDI | done |
| M-Audio X-Session Pro | MIDI | done |
| M-Vave SMC-Mixer | MIDI | done |
| M-Vave SMK-25 II | MIDI | done |
| MIDI for light | MIDI | not a device (use MIDI Learn) |
| MIDI Keyboard | MIDI | not a device (use MIDI Learn) |
| MidiTech MidiControl | MIDI | done |
| Mixman DM2 (Linux) | MIDI | not needed (Windows only) |
| Mixman DM2 (OS X) | MIDI | not needed (Windows only) |
| Mixman DM2 (Windows) | MIDI | done |
| MixVibes U-Mix Control 2 | MIDI | done |
| MixVibes U-Mix Control Pro 2 | MIDI | done |
| Native Instruments Traktor Kontrol F1 | HID | done |
| Native Instruments Traktor Kontrol S2 Mk1 | HID | done |
| Native Instruments Traktor Kontrol S2 MK2 | HID | done |
| Native Instruments Traktor Kontrol X1 | MIDI | done |
| Native Instruments Traktor Kontrol X1 MK2 (not in Mixxx's list; a community Mixxx HID script) | HID | done |
| Native Instruments Traktor Kontrol Z1 | HID | done |
| Nintendo Wii Remote | HID | done |
| Novation Dicer | MIDI | done |
| Novation Launchpad | MIDI | done |
| Novation Launchpad Mini | MIDI | done |
| Novation Launchpad Mini MK3 | MIDI | done |
| Novation Launchpad MK2 | MIDI | done |
| Numark DJ2Go | MIDI | done |
| Numark DJ2GO2 Touch | MIDI | done |
| Numark iDJ Live II | MIDI | done |
| Numark Mixstream Pro | MIDI | done |
| Numark MIXTRACK | MIDI | done |
| Numark Mixtrack (Pro) 3 | MIDI | done |
| Numark MixTrack (Pro) II | MIDI | done |
| Numark Mixtrack Platinum | MIDI | done |
| Numark Mixtrack Platinum FX | MIDI | done |
| Numark MixTrack Pro | MIDI | done |
| Numark Mixtrack Pro FX | MIDI | done |
| Numark N4 | MIDI | done |
| Numark NS4FX | MIDI | done |
| Numark NS6II | MIDI | done |
| Numark NS7 | MIDI | done |
| Numark Omni Control | MIDI | done |
| Numark Party Mix | MIDI | done |
| Numark Scratch | MIDI | done |
| Numark Total Control | MIDI | done |
| Numark V7 | MIDI | done |
| Pioneer CDJ HID | HID | done |
| Pioneer CDJ-2000 | MIDI | done |
| Pioneer CDJ-350 CH1 | MIDI | done |
| Pioneer CDJ-350 CH2 | MIDI | done |
| Pioneer CDJ-850 | MIDI | done |
| Pioneer DDJ-200 | MIDI | done |
| Pioneer DDJ-400 | MIDI | done |
| Pioneer DDJ-FLX4 | MIDI | done |
| Pioneer DDJ-SB | MIDI | done |
| Pioneer DDJ-SB2 | MIDI | done |
| Pioneer DDJ-SB3 | MIDI | done |
| Pioneer DDJ-SX | MIDI | done |
| Reloop Beatmix 2/4 MK2 | MIDI | done |
| Reloop Beatpad | MIDI | done |
| Reloop Digital Jockey 2 Controller | MIDI | done |
| Reloop Digital Jockey 2 Interface Edition | MIDI | done |
| Reloop Jockey 3 ME | MIDI | done |
| Reloop Mixage | MIDI | done |
| Reloop Terminal Mix 2/4 | MIDI | done |
| Roland DJ-505 | MIDI | done |
| Sony SixxAxis | HID | done |
| Soundless joyMIDI | MIDI | done |
| Stanton DJC.4 | MIDI | done |
| Stanton SCS.1d (unfinished) | MIDI | not mapped (see below) |
| Stanton SCS.1m | MIDI | done |
| Stanton SCS.3d | MIDI | not mapped (see below) |
| Stanton SCS.3d (alternate) | MIDI | not mapped (see below) |
| Stanton SCS.3m | MIDI | done |
| Tascam US-428 | MIDI | done |
| TrakProDJ iPad | MIDI | not mapped (see below) |
| Traktor Kontrol S2 MK3 | HID | done |
| Traktor Kontrol S3 | HID | done |
| Traktor Kontrol S4 MK2 | HID | done |
| Traktor Kontrol S4 MK3 | HID | done |
| Traktor MX2 | HID | done |
| Vestax Spin | MIDI | done |
| Vestax Typhoon | MIDI | done |
| Vestax Typhoon Enhanced | MIDI | done |
| Vestax VCI-100 | MIDI | done |
| Vestax VCI-100 (MixVibes 3DEX Editon) | MIDI | done |
| Vestax VCI-100 Hile Mod | MIDI | done |
| Vestax VCI-100MKII | MIDI | done |
| Vestax VCI-300 | MIDI | done |
| Vestax VCI-400 | MIDI | done |
| Wireless DJ App | MIDI | done |
| Yaeltex MiniMixxx | MIDI | done |

FluidoDJ also has presets Mixxx lacks: Pioneer DDJ-RB, AlphaTheta DDJ-FLX2, Hercules DJControl
Inpulse 200 MK3, Numark Mixtrack Go, Numark Party Mix II, Behringer CMD STUDIO 2a.

## Not mapped

These Mixxx mappings carry no usable message numbers on their own, so FluidoDJ has no preset
for them; MIDI Learn still works with each of them.

- **Behringer BCR2000**: Mixxx expects the unit reprogrammed with its own preset; there is no
  factory layout to read.
- **DJ-Tech Kontrol One** and **Keith McMillen QuNeo**: every control goes through script code
  that changes meaning by mode, so the numbers alone say nothing about a layout.
- **TrakProDJ iPad**: an iPad app whose messages are decoded in script code.
- **Stanton SCS.3d** (both mappings) and **SCS.1d**: the units need a two-way SysEx exchange
  (status request, mode switching) before they send usable controls. The SCS.1d mapping in
  Mixxx is marked unfinished.
