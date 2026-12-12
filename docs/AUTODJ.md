# AlbumWall in FluidoDJ (stages 5 to 8)

AlbumWall-DJ's auto-DJ logic, rewritten in C++ in `src/autodj/` (namespace `bati::autodj`).
Stage 5 is the brain: pure calculation, no audio, no UI and no network. Stage 6 played it on
a third mixer channel; stage 7 adds the panel; stage 8 hands the mix between AlbumWall and
the DJ (Take Over, Back to AlbumWall). Since 12/12/2026 AlbumWall plays on decks A and B
themselves (see [AlbumWall on decks A and B](#albumwall-on-decks-a-and-b)).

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
| `audio/AlbumWallAutomation.h/.cpp` | The moves on decks A and B's mixer controls: fader (fades), Low knob (bass swap), Filter knob to HP (build-up), Gain knob (levelling); the noise riser and Normalizar on the master. Moves land on the audio clock | `apps/web/src/player/webaudio.ts` |
| `autodj/AlbumWallController.h/.cpp` | Runs it all on the message thread: the library as tracks, the session, the player, background analysis and decoding, endless extension | `apps/web/src/App` wiring |

Normalizar: each track levelled to -14 LUFS (at most +6 dB) by the player, on its deck's
Gain knob, and the compressor and limiter on the master while AlbumWall drives the decks.

AlbumWall's bar on top of the mixer has Play/Pausa, Saltar and Drop (a menu: into the next
track, or this one again), Normalizar, Tomar el control and Volver a AlbumWall.

Drop into the next track lands it on its **first drop**: the first full kick after its first
build-up or breakdown, not its start or intro. The background analysis (`firstDrop` in
`MixAnalysis`) looks at the low end (below 150 Hz) every 10 ms: the first point where the
six seconds before lack it (median of half-second blocks at least 8 dB under the track's
typical low end, so a kick roll in the build-up does not hide it) and the six seconds after
have it in full (within 4 dB), with a clear beat from there (confidence at least 0.5, the
same bar as the grids). It is then moved to the jump itself and to the attack of its first
kick. Only the first half of the track is searched (four minutes at most), and the landing
has to leave a minute to play. A track without one (full from the start and never breaking
down, or without kicks) lands where it gets loud, on its beat, as before. Play with no session yet makes one from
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

## AlbumWall on decks A and B

Decided with TekTek on 12/12/2026; it replaces stage 6's third channel and stage 8's
handover. AlbumWall's two players are decks A and B: player 0 is deck A, player 1 deck B.

- **What AlbumWall moves.** The real controls of the deck's mixer channel, so the screen
  shows the mix as if a DJ made it: the channel fader (fades; gain = fader², as the mixer),
  the Low knob all the way down and back to where it was (bass swap), the Filter knob towards
  HP (the Drop's build-up; the knob's HP cutoff is 20 Hz to 8 kHz, exponential) and the Gain
  knob (the track's levelling). The tempo fader carries AlbumWall's tempo (Key Lock on, sync
  off). A control is only written while AlbumWall moves it: anything the DJ moves stays, and
  AlbumWall's next move starts from there. While AlbumWall drives, the engine works in
  128-sample steps so its moves land within 3 ms.
- **The crossfader** goes to the middle when AlbumWall starts; it mixes with the faders.
- **The riser** goes straight to the master. **Normalizar's** compressor and limiter work
  on the master only while AlbumWall drives (gliding in and out over 0.15 s). Their 5 ms
  lookahead delays the master always, and the headphone cue the same, so cue and master stay
  together for beatmatching by ear.
- **Loading.** AlbumWall puts its tracks on the silent deck at once
  (`AudioEngine::putTrack`), with what the library (or the source) knows shown on the deck.
- **The DJ's hands.** While AlbumWall plays, Play/Pause, Cue or Load on either deck is a
  Take Over first (`Deck::beforeTransport`, `AudioEngine::beforeLoad`); in the middle of a
  transition or a drop it is ignored. Other controls (EQ, faders, FX, loops...) just act.
- **MIDI soft takeover.** A knob or fader that AlbumWall (or the mouse) moved has to reach
  the new value before it acts again.

| File | What it does |
|---|---|
| `audio/AlbumWallAutomation` | The moves on the controls, the riser, Normalizar on the master |
| `autodj/MixPlayer` | `MixDeck::adopt` (Back: a player already playing the track), `MixDeck::forget` and `detach()` (Take Over: let go without touching) |
| `autodj/Handoff.h/.cpp` | Which deck AlbumWall takes back, the track that follows what the DJ played (`chooseFollower`) |
| `autodj/AutoDjSession::resume` | Puts the deck's track in the plan on the session's clock, the follower after it, and plans the rest again |
| `autodj/AlbumWallController` | The players on decks A and B (`EngineDeck`), `takeOver()`, `backToAlbumWall()`, the DJ's hands, plays by hand |

### Take Over

Enabled while AlbumWall has the decks, not during a transition or a drop, and not while the
other deck sounds too. "Silent" is a deck not playing, or playing with the crossfader all
the way to the other side.

- The deck playing goes on exactly as it is: same track, position, tempo and controls.
- The silent deck is the DJ's.
- AlbumWall stops and keeps its plan; the plan's clock keeps running. The bar says
  "Estás mezclando a mano". Play on the bar then does Back to AlbumWall.
- Normalizar's compressor leaves the master; the deck playing is turned down on its Gain
  knob by what the compressor took away over the last second (loudness out against in), so
  the level holds (within about 0.2 dB in the tests).

### Back to AlbumWall

Enabled while a deck plays and AlbumWall does not. Starting AlbumWall (Play, or a track of
the plan) while a deck plays is the same.

- The deck it takes: the only one playing; with both, the one the crossfader is on the side
  of, or with it in the middle the one heard louder.
- AlbumWall takes that deck as it is: no copy, no cut, its tempo kept until the next
  transition and its Gain knob as its level. The crossfader goes to the middle and the
  deck's Gain makes up for it; Normalizar's compressor comes back on the master and the deck
  gets back on its Gain what it was turned down at the Take Over.
- If the other deck plays too, it fades out over 3 s and stops.
- In the plan the track becomes the entry after the last one AlbumWall played, starting so
  that it is at the session's clock now (`PlanEntry::resumed`; the playback timeline starts
  it there). Tracks played by hand for 30 s or more, and this one, are not planned again.
- The next track suits what is heard: close in tempo (half or double time allowed), a
  compatible key and the same family of styles, pulled a little towards the curve. Then
  the planner goes back to the curve: off it, each track may be one DJ step away (6 %, or
  the tolerance when wider) and closer to the curve; landing on it at once is allowed but
  costs more, and is what happens when no track lies on the way.
- AlbumWall puts the next track on the other deck and mixes into it at the end of the deck's
  track, as with any track; Saltar does it now. With no session, one is made from the form's
  last values first.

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
`tests/AlbumWallAutomationTests.cpp` (the moves on the decks' controls measured on real
audio, the library as tracks, and a whole session over WAV files on the engine's decks that
beatmixes into the next track without silence, moving the faders, with the peaks at -3 dBFS).

Stage 7 adds `tests/AlbumWallFormTests.cpp` (the form's checks and its JSON, segment tempos,
styles to Audius searches, internet tracks as AlbumWall's, library tracks to analyse) and,
in `AlbumWallAutomationTests.cpp`, the panel's actions on a session made from a scanned
library folder (Generar without playing, Fijar, Quitar, Recuperar, Otra, a BPM by hand that
reaches the plan and the library, Play, Pause, a started track that cannot be pinned).

Stage 8 adds `tests/HandoffTests.cpp`: which deck, the follower, the plan after coming back
(the clock, tracks played by hand left out, the walk back to the curve), and a whole round
on a running session on decks A and B: Take Over (the playing deck untouched, the silent one
the DJ's), playing by hand, Back to AlbumWall taking the deck as it is, the DJ's Play on a
deck as a Take Over, and Back with both decks playing (the other fades out), never silent
and with the level within 1.5 dB.
