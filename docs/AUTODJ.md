# AlbumWall in FluidoDJ (stages 5 and 6)

AlbumWall-DJ's auto-DJ logic, rewritten in C++ in `src/autodj/` (namespace `bati::autodj`).
Stage 5 is the brain: pure calculation, no audio, no UI and no network. Stage 6 plays it on
the mixer's third channel; stage 7 adds the panel.

| File | What it does | Ported from (AlbumWall-DJ) |
|---|---|---|
| `AutoDjTypes.h` | Session spec, tracks, plan entries, warnings | `packages/core/src/types.ts` |
| `Music.h/.cpp` | Seeded random numbers, Camelot distance, tempo fit, target curve, BPM windows, manual corrections, analysis results, playback timeline | `random`, `camelot`, `tempo`, `curve`, `windows`, `overrides`, `analysis`, `playback`, `time` |
| `Planner.h/.cpp` | Form validation, relaxation steps, beam search, `planMix`, `replanAfter`, `swapEntry` (Otra), `extendPlan` | `planner/*`, `spec/validate.ts` |
| `Transitions.h/.cpp` | Beat matching, choice of transition (bass swap, phrase, cut, fade), their steps, the Drop | `apps/web/src/player/beats.ts`, `transitions.ts`, `packages/analysis/src/pattern.ts` |
| `AutoDjSession.h/.cpp` | A session and its live changes: Generar, Aplicar cambios, Fijar, Quitar, Otra, Recuperar, BPM corrections, analysis, replacing a track that fails, extending a continuous session | `apps/web/src/session.ts` |

Styles, families, neighbours and typical tempos come from `src/genre/StyleCatalog`, already
ported in stage 3.

## The channel (stage 6)

| File | What it does | Ported from (AlbumWall-DJ) |
|---|---|---|
| `autodj/MixPlayer.h/.cpp` | Plays a plan on two alternating players: plans each transition from what the analysis knows, starts the next track on the beat, keeps it there (jumps while silent, tempo nudges while audible), eases back to its own tempo, the Drop, levelling, replacing tracks that fail | `apps/web/src/player/engine.ts` |
| `autodj/MixAnalysis.h/.cpp` | Prepares each track: where it is audible, BS.1770 loudness, beat grids and rhythm patterns at both ends | `packages/analysis` (`mix.ts`, `loudness.ts`, `pattern.ts`, `onset.ts`), `apps/web/src/player/analyzer.ts` |
| `autodj/Dynamics.h/.cpp` | Normalizar's master: soft-knee glue compressor and lookahead limiter at -3 dBFS | `apps/web/src/player/dynamics.ts` |
| `audio/AlbumWallChannel.h/.cpp` | The audio: two Key Lock Decks, each through high-pass (build-up), low shelf at 200 Hz (bass swap), trim (levelling) and gain (fades), a noise riser, and the master. Moves land on the audio clock | `apps/web/src/player/webaudio.ts` |
| `autodj/AlbumWallController.h/.cpp` | Runs it all on the message thread: the library as tracks, the session, the player, background analysis and decoding, endless extension | `apps/web/src/App` wiring |

In the mixer the channel has its own strip (gain, EQ, filter, cue, fader, meter). It goes
straight to the master unless its crossfader side is set to A or B. Normalizar applies to
this channel only: each track levelled to -14 LUFS (at most +6 dB) by the player, and the
compressor and limiter on the channel's sum.

"Arrancar AlbumWall" (temporary, until the panel) plans an endless session over the library
tracks with a known BPM, flat, within the middle half of their tempos (at least 6 BPM wide),
with an 8 s crossfade and a new seed each time. Styles come from each track's genre and its
family. Audius and Internet Archive come with the panel.

## Differences from AlbumWall-DJ

- No plan text (`10m@118, 15m@124>128`): the form builds the segments (decided 1/12/2026).
  The command line parser and its error messages are gone.
- No Spotify, so no provider rule against overlapping tracks: every track can crossfade.
- No M3U export and no session files (decided in the plan).
- Messages are in English and translated with `TRANS` (Spanish in
  `resources/translations/es.txt`), instead of hard-coded Spanish.
- Random numbers use the same mulberry32 generator, so a seed gives the same choices.
- Tempo comes from FluidoDJ's own analyser (`TrackAnalyzer::detectTempo`), with the phase,
  confidence and rhythm pattern measured as AlbumWall did. A grid needs a beat confidence of
  0.5 instead of 0.2: with this measure plain noise reaches up to about 0.33, steady drums
  0.95, and a track without a clear beat simply fades.
- Tracks are decoded whole into memory (as on decks A and B); the analysis of the next track
  leaves it decoded, so it starts without a gap.

## Tests

`tests/AutoDjTests.cpp` holds the cases of AlbumWall-DJ's tests (`packages/core/test`:
planner, live, curve, playback, analysis, validate, music; `apps/web/test`: transitions,
beats, session), with the same synthetic catalogue of about 500 tracks. They run in a
couple of seconds with the rest of `FluidoDJTests`.

Stage 6 adds `tests/MixPlayerTests.cpp` (the cases of `engine.test.ts`, with a fake player
driven in 0.1 s steps), `tests/MixAnalysisTests.cpp` (`mix`, `loudness`, `analyzer` and
`dynamics` tests, plus grids on the bench's synthetic tracks) and
`tests/AlbumWallChannelTests.cpp` (the channel's moves measured on real audio, the library
as tracks, and a whole session over WAV files that beatmixes into the next track without
silence and with the peaks at -3 dBFS).
