# AlbumWall in FluidoDJ (stages 5 to 7)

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

The strip's buttons are Play/Pausa, Saltar and Drop (a menu: into the next track, or this
one again), plus Normalizar and the crossfader side. Play with no session yet makes one from
the AlbumWall tab's last values. (Stage 6's temporary "Arrancar AlbumWall" button is gone;
`fixedSpec` stays for the tests.)

## The panel (stage 7)

| File | What it does | Ported from (AlbumWall-DJ) |
|---|---|---|
| `autodj/AlbumWallForm.h/.cpp` | The form as typed (kept in the settings as JSON), its checks and the session spec it asks for; segment tempos `124`, `124>128`, `120-124` | `apps/web/src/form.ts`, `SegmentEditor.tsx` |
| `ui/AlbumWallPanel.h/.cpp` | The "AlbumWall" row of the library sidebar: form, chart (curve band, ideal line, a dot per track, pinned rings, playhead; click a dot to play from it), notices, plan table (Fijar, Otra, Quitar, Recuperar, BPM and key by hand, double-click to play from a track) | `SessionForm`, `PlanChart`, `PlanList`, `BpmEditor`, `Notices` |
| `autodj/AlbumWallController` | Generar and Aplicar cambios, the sources, background analysis, the downloads, the transport | `App.tsx`, `packages/sources/src/load.ts` |
| `streaming/*Provider::searchStyle` | Tracks of a style: Audius by its genre (or a parent genre plus words) and tempo window, popular first; the Archive by a text search | `packages/sources/src/audius/provider.ts`, `genres.ts` |

Sources:

- **Library**: tracks with a BPM, styled by their genre and its family. Tracks without a BPM
  whose genre fits the styles (all of them, with no style chosen; at most 200 per
  session) go to the analysis queue, which writes the BPM and key to the file as usual; each
  one joins the session when it is done.
- **Audius**: up to six styles, each in every tempo window of the session, plus the half
  tempo windows when half and double tempo is on (Audius sometimes reports half tempo). 50
  tracks per request; tracks under 1.5 or over 12 minutes are left out (DJ mixes). Audius's
  BPM is corrected to the style's typical range, as AlbumWall did.
- **Internet Archive**: a search per style. It has no BPM: up to 16 tracks per search are
  downloaded and analysed in the background and join the plan when done.

Internet tracks are downloaded to a private temporary folder (`FluidoDJ-albumwall`) ahead of
their turn: the beat analysis of the next track downloads it, and the two tracks after the
one playing are fetched in the background. Files of tracks that have played, or that are
far ahead, are deleted, and the folder goes when the app closes.

A BPM and key set by hand stay for the session, and for library tracks also in the library
(not in the file's tags).

## Differences from AlbumWall-DJ

- No plan text (`10m@118, 15m@124>128`): the form builds the segments (decided 1/12/2026).
  The command line parser and its error messages are gone.
- No Spotify, so no provider rule against overlapping tracks: every track can crossfade.
- No M3U export and no session files (decided in the plan).
- Aplicar cambios adds the tracks of newly chosen sources; unticking a source does not take
  its tracks out of a session already made (Generar sesión starts over).
- The plan table shows the transition only for the track playing and the next one: the
  player chooses each transition when it knows both tracks' beats.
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

Stage 7 adds `tests/AlbumWallFormTests.cpp` (the form's checks and its JSON, segment tempos,
styles to Audius searches, internet tracks as AlbumWall's, library tracks to analyse) and,
in `AlbumWallChannelTests.cpp`, the panel's actions on a session made from a scanned
library folder (Generar without playing, Fijar, Quitar, Recuperar, Otra, a BPM by hand that
reaches the plan and the library, Play, Pause, a started track that cannot be pinned).
