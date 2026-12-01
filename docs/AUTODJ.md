# AlbumWall's brain (stage 5)

AlbumWall-DJ's auto-DJ logic, rewritten in C++ in `src/autodj/` (namespace `bati::autodj`).
It is pure calculation: no audio, no UI and no network. Stage 6 connects it to the mixer's
third channel and stage 7 to the panel.

| File | What it does | Ported from (AlbumWall-DJ) |
|---|---|---|
| `AutoDjTypes.h` | Session spec, tracks, plan entries, warnings | `packages/core/src/types.ts` |
| `Music.h/.cpp` | Seeded random numbers, Camelot distance, tempo fit, target curve, BPM windows, manual corrections, analysis results, playback timeline | `random`, `camelot`, `tempo`, `curve`, `windows`, `overrides`, `analysis`, `playback`, `time` |
| `Planner.h/.cpp` | Form validation, relaxation steps, beam search, `planMix`, `replanAfter`, `swapEntry` (Otra), `extendPlan` | `planner/*`, `spec/validate.ts` |
| `Transitions.h/.cpp` | Beat matching, choice of transition (bass swap, phrase, cut, fade), their steps, the Drop | `apps/web/src/player/beats.ts`, `transitions.ts`, `packages/analysis/src/pattern.ts` |
| `AutoDjSession.h/.cpp` | A session and its live changes: Generar, Aplicar cambios, Fijar, Quitar, Otra, Recuperar, BPM corrections, analysis, replacing a track that fails, extending a continuous session | `apps/web/src/session.ts` |

Styles, families, neighbours and typical tempos come from `src/genre/StyleCatalog`, already
ported in stage 3.

## Differences from AlbumWall-DJ

- No plan text (`10m@118, 15m@124>128`): the form builds the segments (decided 1/12/2026).
  The command line parser and its error messages are gone.
- No Spotify, so no provider rule against overlapping tracks: every track can crossfade.
- No M3U export and no session files (decided in the plan).
- Messages are in English and translated with `TRANS` (Spanish in
  `resources/translations/es.txt`), instead of hard-coded Spanish.
- Random numbers use the same mulberry32 generator, so a seed gives the same choices.

## Tests

`tests/AutoDjTests.cpp` holds the cases of AlbumWall-DJ's tests (`packages/core/test`:
planner, live, curve, playback, analysis, validate, music; `apps/web/test`: transitions,
beats, session), with the same synthetic catalogue of about 500 tracks. They run in a
couple of seconds with the rest of `FluidoDJTests`.
