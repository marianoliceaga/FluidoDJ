---
title: FluidoDJ User Manual
subtitle: Windows · December 2026
lang: en
---

# Welcome

FluidoDJ is DJ software for parties. It has two decks for mixing by hand, and **AlbumWall**, an
auto-DJ that builds a session from your music and mixes it by itself, so the music keeps going
when nobody is at the computer. You can take over from AlbumWall at any moment without a cut,
and hand the mix back to it when you are done.

This manual has two parts:

- **Quick start**: for the party host who just wants music playing in five minutes.
- **Reference**: every part of the app in detail, for DJs who want to know it all.

![The FluidoDJ window](manual/images/en-main.jpg)

# Part 1 · Quick start

## 1. Install and open

Install FluidoDJ from the Microsoft Store or with the installer from ideapixel.com.ar, then open
it. The first time it starts a **trial of 140 hours of music** with everything enabled (see
[Trial and licence](#trial-and-licence)).

## 2. Choose where the sound goes

Click **Preferences** (top right, or `Ctrl + ,`) and open the **Audio** tab.

- **Master output**: the speakers or the sound system.
- **Headphones (cue) output**: optional, for listening to a track before the crowd hears it.
  Leave it on *None* if you only have one output.

Press **Test** to hear a tone. Close the window.

## 3. Add your music

Click **Add music folder...** in the library (bottom of the window), or go to
**Preferences > Library**, and choose the folder where your music is. FluidoDJ scans it and
its subfolders. It reads MP3, WAV, AIFF and FLAC files.

## 4. Let AlbumWall play

1. In the library sidebar, click **AlbumWall**.
2. In **Styles**, type or pick the styles you want (for example *house, disco*), or leave it
   empty for any style.
3. In **Length**, type how many minutes the party lasts, or tick **Endless**.
4. Choose the tempo **Curve**: *Rising* to warm up, *Steady*, *Falling* to wind down, or
   *In waves*.
5. Press **Generate session**, then **Play** on the AlbumWall strip in the mixer.

That is all: AlbumWall picks the tracks, matches their tempo and key, and mixes them.
Tracks that do not have a BPM yet are analysed in the background and join the session as
soon as they are ready.

> **Tip.** No music of your own? Tick **Audius** or **Internet Archive** under **Sources**:
> AlbumWall finds free tracks of your styles on the internet.
>
> **Tip.** Want only the tracks of a playlist? Right-click it in the tree > **Play with
> AlbumWall** (see [Playing from playlists](#playing-from-playlists)).

## 5. Take the mix by hand (optional)

Press **Take Over** on the AlbumWall strip. The track that is playing moves to a free deck,
at the same point and with no cut, and now you mix with the two decks. When you are done,
press **Back to AlbumWall**: it takes the track you are playing and goes on from there.

## 6. Record the night (optional)

Press **REC** at the top (or `Ctrl + R`) to record everything that comes out of the master.
Press it again to stop. Recordings go to *Music\FluidoDJ* unless you choose another one in
**Preferences > General**.

# Part 2 · Reference

## The window

From top to bottom:

| Area | What it holds |
|---|---|
| Top bar | Audio device status, master level meter, **Q** (quantize), **REC**, **LEARN** (MIDI), **Library** (Browser mode), **Preferences**, trial/licence status, **About**, **Manual** |
| Waveforms | The two decks' scrolling waveforms, one over the other, coloured by frequency (red/orange lows, green mids, blue highs) |
| Decks and mixer | Deck A (left, blue), the mixer (centre) and deck B (right, orange) |
| Library | Tree (Collection, Playlists, Explorer, History, AlbumWall, Streaming) and the track list |

**Focus.** One deck at a time has the keyboard focus (its border lights up). Keys like Space
or Q/W act on that deck. Click a deck or press `Tab` to switch.

**Browser mode.** Press **Library** or `F5` for a large library with small decks (title,
BPM, key, CUE, PLAY, SYNC, MASTER, KEY, Load and the track's waveform) and no mixer, as in
Traktor's Browser layout. Handy for preparing a set. Press it again to go back.

The window adapts to small screens (down to 1366×768): on a laptop the hotcue and loop
rows of each deck become tabs.

## Decks

![A deck](manual/images/en-deck.jpg)

### Loading a track

- Drag a file from the library or from Windows Explorer onto a deck.
- Or select a track in the library and press `Enter` (loads on the focused deck).
- Or right-click a track > **Load on deck A / B**.
- Or press the deck's **Load** button.

A deck that is playing never takes a new track: pause it first. The library's status line says
so when a load is refused.

If a file is damaged or its encoding isn't supported, the status line says so and FluidoDJ
repairs a copy in the background while you keep mixing: *Repaired: ... You can load it now.*
The copy is saved in `%APPDATA%\FluidoDJ\Reparados` and your original file is never changed;
loading the original plays the copy. A file with no audio left in it can't be repaired.

The deck shows title, artist, BPM, key and time. Click the time to switch between elapsed and
remaining. Right-click the track's name to see where the file is, with **Copy path** and
**Show in folder** (for a streamed track, **Copy link**).

### Transport

| Control | Key | What it does |
|---|---|---|
| Play / Pause | `Space` | Starts or pauses the deck |
| Cue | `C` | Stopped: sets the cue point. Playing: goes back to the cue point and stops. Hold it to preview from the cue point |

### Tempo

- The **tempo fader** changes the speed. Double-click it to go back to 0 %.
- `Q` / `W` lower / raise the tempo (with `Shift`, in finer steps).
- The tempo range cycles through ±8 %, ±16 % and ±50 % (button next to the fader).
- **Nudge** (`E` / `R`) slows down or speeds up the deck for a moment to line up beats by hand.

### Waveforms

- The big waveform scrolls with the music. **Drag it** while playing to nudge; **drag it**
  while stopped to scratch through the track and find a point. The mouse wheel zooms
  (`Ctrl + =` / `Ctrl + -` too).
- The overview (the whole track, on the deck) shows what has played. Click or drag on it to
  jump.
- The coloured strip at the bottom shows the track's **phrases**: **Intro**, **Groove** (the beat
  is there, but not the peak), **Build-up**, **Drop**, **Break** and **Outro**. The pink line at
  the top shows where there are **vocals**, sung or spoken.
- **Right-click a phrase** to correct it: rename it, make it start at the playhead (on the
  nearest beat) or delete it. Your corrections are saved, and no analysis changes them again.
- Both are found automatically and can be wrong. Phrases work best on dance music, and a synth
  can show up as a vocal. Hide them in *Preferences > General*.

### Sync and Master

- **SYNC** (`S`) matches the deck's tempo to the master deck and lines up the beats; while it
  is on, the beats stay aligned.
- **MASTER** (`T`) makes this deck the tempo reference. FluidoDJ also chooses one by itself:
  the deck that plays alone.
- The **phase meter** over the waveform shows how far the beats are from the master (green =
  aligned), even without sync.
- Nudging or scratching while synced keeps the new offset when you let go; press SYNC again
  to realign exactly.

### Key

- **Key Lock** (`K`, padlock button): tempo changes do not change the pitch.
- **Key − / +** (`[` / `]`): transposes the track one semitone.
- **Key Sync** (`'`, or click the key chip): transposes the least possible so the key matches
  the other deck.
- The key notation (Camelot, Open Key or musical) is chosen in **Preferences > General**.

### Hotcues

Eight hotcues per deck, saved with the track.

- Click an empty pad (or press `1`–`8`) to set it; click a set pad to jump to it.
- Right-click (or `Shift + 1`–`8`) deletes it.

### Loops and beatjump

| Control | Key | What it does |
|---|---|---|
| Loop | `L` | Turns a loop of the shown size on or off |
| ½ / ×2 | `,` / `.` | Halves or doubles the loop size |
| Loop in / out | `I` / `O` | Sets a loop by hand |
| Beatjump | `←` / `→` | Jumps back or forward by the loop size |

With **Q** (quantize, top bar, on by default) hotcues and loops snap to the beat grid and
jumps keep the phase, so sync is not lost.

### Beat grid

The beat grid is drawn on the deck's waveform: a thin line on every beat and a stronger one
on beat 1 of each bar. It is saved in the library and in the file's tags.

Most tracks have a steady tempo. When the tempo varies (a live drummer, a BPM change), the
analysis notices and the grid gets several **markers**, each with its own tempo. The library
shows the average with a "~" (`~118.2`, for example) and the deck shows the BPM of the moment.
Sync, loops, beatjump, quantize and the effects follow that grid: when the master varies, the
other deck goes along with it, and when the follower varies, it speeds up or slows down to stay
with the master. When in doubt, the analysis keeps a fixed grid.

The **GRID** tab lets you fix it: play the track and press **Beat here** on a beat to move
the beat lines there (beat 1 stays in the same bar), or **Bar here** on beat 1 of a bar to
mark it. Both can be mapped to a key or a MIDI control. In a track whose tempo varies they only
fix the stretch you are in.

- **Add marker** (**+▼** in narrow windows): puts a marker at the current position. The tempo before it changes so that a
  beat falls exactly there.
- **Delete marker** (**−▼**): removes the nearest one. Markers show as small flags on the waveform.
- **Fixed grid** (**Fixed**): goes back to one tempo, the average, lined up where the track is.

### Effects

Two effect units, **FX 1** and **FX 2**, sit in a row on top of the mixer. Each has its
on/off button, effect, Dry/Wet and parameter. Every channel (deck A, deck B and AlbumWall)
has **1** and **2** buttons next to its CUE button: lit, the channel goes through that unit.
A channel in both goes through FX 1, then FX 2. Deck A starts in FX 1 and deck B in FX 2;
AlbumWall starts in neither.

The units are after the channel faders (the tails of delay and reverb keep sounding when
you pull the fader down or take the channel out of the unit). Delay, Gater and Beatmasher
follow the tempo of the sync master; with none, of the channel in the unit that plays (the
louder one when several do). The letter next to each unit (A, B or AW) shows whose tempo
it follows. Take Over and Back to AlbumWall carry the FX assignment along with the track.

| Effect | Parameter |
|---|---|
| Delay | Beat division synced to the BPM (1/8 to 2 beats) |
| Echo | Feedback (repeats that get darker) |
| Reverb | Size |
| Beatmasher | Length of the repeated slice (1 to 1/8 beat) |
| Gater | Gate rhythm on the grid (1/2 to 1/16 beat) |
| Echo Out | Length of the repeat (1/4 to 2 beats) |
| Wash Out | How long it takes to sink (4 to 32 beats) |
| Brake | How long it takes to stop (1/2 to 4 beats) |
| Roll Up | How long it speeds up (2 to 16 beats) |
| Riser | How long it rises (4 to 32 beats) |

The last five are for going from one track to the next. Choose one (that switches the unit
off), and switch the unit on when you want it to happen:

- **Echo Out** cuts the track and leaves what it just played repeating, darker and quieter,
  for 8 beats. Dry/Wet is the level of the repeats.
- **Wash Out** takes the lows away and sinks the track into a long reverb. Dry/Wet is the
  level of the reverb.
- **Brake** slows the track down to a stop, like a turntable switched off. Dry/Wet does nothing.
- **Roll Up** repeats 1 beat, then 1/2, 1/4 and 1/8, and keeps on the last until you switch
  it off. The track then goes on where it would be by now.
- **Riser** adds noise that rises over the music and cuts on its last beat. Dry/Wet is its level.

Roll Up and Riser start on the next beat; the others at once. When Echo Out, Wash Out or
Brake ends, every channel in that unit is **paused** and the unit switches off; press Play to
go on. Switch the unit off before the end and the track comes back where it would be by now.
AlbumWall does not use these effects in its own transitions.

Keys (they drive FX 1 when deck A has the focus and FX 2 when deck B has it): `F` on/off,
`G` next effect, `A` / `D` Dry/Wet, `Y` / `U` parameter. Double-click a control to reset it.

## Mixer

![The mixer with the AlbumWall strip](manual/images/en-mixer.jpg)

### Channels A and B

Each channel has **Gain**, three EQ bands (**High**, **Mid**, **Low**) with a **Kill** button
each (`B` / `N` / `M` cut lows, mids and highs of the focused deck), a **Filter** (left low-pass,
right high-pass), the **headphone cue** button (`H`), the **volume** fader and a level meter.

### Crossfader and master

- **Crossfader**: `Z` / `X` move it left / right, `V` centres it.
- **Master**: overall output level.
- **Cue mix** and **Phones**: what you hear in the headphones (from cue to master) and how
  loud. They only work with a headphones output chosen in Preferences > Audio.
- Volume keys: `F1` / `F2` channel A, `F3` / `F4` channel B.

### The AlbumWall strip

AlbumWall is a third channel of the mixer, with its own **Gain**, EQ, **Filter**, cue, fader
and meter, plus:

| Button | What it does |
|---|---|
| **Play / Pause** | Plays the AlbumWall session. With no session yet, makes one from the AlbumWall tab's last values |
| **Skip** | Mixes into the next track now |
| **Drop** | A drop on the next beat: build-up, one beat of silence, then the next track (*Drop into the next track*, which lands on that track's first drop: the first full kick after its first build-up) or the same one again (*Drop this track again*) |
| **Normalize** | Levels every track to the same loudness and keeps the peaks under −3 dB |
| **A / – / B** | Which side of the crossfader AlbumWall is on. With none, it goes straight to the master |
| **Take Over** | See [Take Over and Back to AlbumWall](#take-over-and-back-to-albumwall) |
| **Back to AlbumWall** | Same |

## Library

![The library](manual/images/en-library.jpg)

### The tree

The left side of the library is a tree, as in Traktor. Click the arrows to open or close
folders; the window remembers which ones are open.

| Node | What it shows |
|---|---|
| **Collection** | All the tracks in your music folders (and imported collections) |
| **Playlists** | Your playlists, in folders |
| **Explorer** | Your disk: the music folders, the Music folder and every drive. A folder shows the audio files in it (not in its subfolders) |
| **History** | The tracks played in each session (one per time you open the app; reopening within an hour continues the same one). *Current session* is the one now |
| **AlbumWall** | The auto-DJ's form and session (see [AlbumWall](#albumwall)) |
| **Streaming** | *Audius* and *Internet Archive*: trending tracks and search. *Beatport* is coming soon |

### The track list

- Columns, by default: Title, Artist, Album, Genre, BPM, Key, Length and Last played. **Right-click
  the header** to show or hide columns (Folder and File name are there too) or to **Restore
  default columns**. Drag a header to move a column and its edge to resize it. Click a header to
  sort. FluidoDJ remembers all of it.
- The text size of the tree and the lists (Small, Medium or Large) is chosen in
  **Preferences > General**.
- The first column marks the tracks played in this session (✓) and the tracks on a deck (**A**
  or **B**, in the deck's colour).
- **Search** (`Ctrl + F`) looks in the node chosen in the tree: the whole Collection, a
  playlist or an Explorer folder. The list on its left chooses where to look: **All fields**
  (artist, title, album, genre, file name and the names of the folders above the file), or only
  Title, Artist, Album, Genre, BPM, Key or Folder. For BPM type `128` (128.0 to 128.9) or a range
  such as `120-125`; for Key type it in any notation (`8A`, `1m`, `Am`).
- **Compatible only**: shows only the tracks whose key mixes well with the focused deck
  (harmonic mixing).
- `↑` / `↓` move through the list, `Enter` loads on the focused deck.
- `Ctrl + A` selects every track the list shows (while searching, only the results), for
  example to analyse them all at once. `Ctrl`-click and `Shift`-click select several.
- Right-click a track for **Analyse BPM/Key/Genre**, **Analyse all tracks without
  BPM/Key/Genre/Grid/Phrases/Vocals**, **Analyse the grids of all tracks**, **Find variable tempo**, **Analyse a folder and its
  subfolders...**, **Cancel analysis**, **Set genre**, **Load on deck A / B**, **Add to
  playlist**, **Show in Explorer** and **Remove from Collection** (in a playlist: **Remove from
  playlist**).
- **Find variable tempo** checks the selected tracks, also those that already have a grid: the ones
  that do not keep a steady tempo get a grid with markers and their average BPM. The others stay
  as they were. Use it for tracks analysed before this feature existed.
- **Analyse the grids of all tracks** finds the beat grid of every track the list shows (while
  searching, only the results) that has none. It writes only the grid: BPM, key and genre stay
  as they are, and a track with a BPM gets its grid at that BPM. Tracks with a grid are skipped.
- Right-click a playlist, a playlist folder (or **Playlists**) or an Explorer folder for
  **Analyse BPM/Key/Genre/Grid/Phrases/Vocals of the tracks missing them**: every track in it (with its
  subfolders, or the playlists inside the folder) that lacks any of those gets only what it
  lacks. The number shows how many Collection tracks are missing something.

### Playlists

- Right-click **Playlists** or a folder for **New playlist...** and **New folder...**;
  right-click a playlist or folder for **Rename...** and **Delete...** (the tracks stay in the
  Collection; the files are never touched).
- To add tracks, drag them from the list onto a playlist in the tree (all the selected ones
  go), or right-click > **Add to playlist**. A track is in a playlist only once. Tracks that are
  not in the Collection yet (from the Explorer) are added to it.
- Drag a playlist or folder onto another folder (or onto **Playlists**) to move it.
- In a playlist, the **#** column is its order. While the list is sorted by **#**, drag tracks
  up or down to reorder them. `Delete` takes the selected tracks out of the playlist (without
  asking; the Collection keeps them).
- **Import playlists (M3U, Traktor NML)...** (right-click Playlists or a folder) reads M3U / M3U8
  files and the playlists of a Traktor *collection.nml* (with its folders; Traktor's _LOOPS and
  _RECORDINGS lists are skipped). Their tracks join the Collection, with the BPM, key and grid
  the NML knows.
- **Export as M3U...** and **Export as Traktor NML...** (right-click a playlist or folder) save
  them for other programs. The NML carries the tracks' BPM, key, grid and hotcues too.
- **Play with AlbumWall** (right-click a playlist or folder) lets AlbumWall play from it (see
  [Playing from playlists](#playing-from-playlists)).

### Keyboard and controllers in the tree

`Shift + ↑` / `Shift + ↓` move through the tree and show what you land on; `Shift + →` opens a
folder (or goes into it) and `Shift + ←` closes it (or goes up to its folder). On the
**DDJ-200**, SHIFT + the left jog wheel moves through the tree, SHIFT + PLAY on the left deck
opens or closes the folder, SHIFT + the right jog wheel moves through the tracks, and SHIFT +
CUE loads the selected track on that deck. Any
controller can use these as MIDI Learn targets.

### Removing tracks from the Collection

Select one or more tracks and right-click > **Remove from Collection** (or press `Delete`).
FluidoDJ asks first. The files stay on disk; only the Collection forgets them, along with
their hotcues. Removed tracks don't come back when the folders are rescanned or a collection is
imported, and AlbumWall stops planning them (a removed track that is playing finishes
normally). **Preferences > Library > Restore removed tracks** brings them all back.

### Music folders

**Preferences > Library** lists the folders FluidoDJ scans (subfolders included). **Add
folder...**, **Remove** and **Rescan** manage them. New files appear when you rescan or open the
app. Shortcuts (*.lnk*) and links inside a music folder are followed too, so a shortcut to a
folder on another drive brings in that folder and its subfolders.

### Importing from and exporting to other DJ software

**Preferences > Library > Import...** reads a collection exported from iTunes
(*Library.xml*), Traktor (*collection.nml*) or Rekordbox (*File > Export Collection in xml
format*). It adds the tracks and fills in BPM, key and beat grid only where FluidoDJ does not
know them yet. Hotcues are not imported; playlists are imported from the tree (see
[Playlists](#playlists)).
A Rekordbox XML also carries the markers of tracks whose tempo varies; the Traktor NML carries
their average BPM.

**Preferences > Library > Export...** saves the whole Collection as a Traktor
*collection.nml* or a Rekordbox XML, with BPM, key, grid and hotcues, so you can take your
analysis to those programs.

### Analysis: BPM, key, genre and beat grid

FluidoDJ detects the BPM, the beat grid (with beat 1 of the bar) and the key of each track,
and **writes them into the file's tags** so other programs can use them too. A track is analysed when you load it on a
deck, when AlbumWall needs it, or when you ask for it from the right-click menu. While it
works, the status line under the list shows the progress in yellow (*Analysing
BPM/Key/Genre... 12 / 300*). If a file is read-only, the library says how many could not be
tagged.

- **Analyse all tracks without BPM/Key/Genre/Grid/Phrases/Vocals** also picks up tracks that
  already have BPM and key but lack any of the others (only what is missing is added; the BPM in the tags stays,
  even when it is half or double, and the grid is built at that BPM).
- **Analyse BPM/Key/Genre** on tracks you select looks their genre up again and **replaces**
  the one in the file. If nothing is found, the old genre stays. Use it to fix wrong genres.

The **genre** comes, in this order, from:

1. The file's own genre tag (replaced only when you analyse the track by hand, see above).
2. The streaming service, for tracks from Audius or the Internet Archive.
3. **Discogs**, when *Look up missing genres online (Discogs)* is on in Preferences > General.
   Only the artist and title are sent. When a genre comes from Discogs, the library shows
   *Data provided by Discogs* under the list.
4. FluidoDJ's own **offline** genre detector, which listens to the track. Its guess is written
   to the file. When it is not sure, the library marks it in grey with a "?" (for example
   *House?*), so you know which ones to check.

**The detector learns from your Collection.** The tracks whose genre came in the file or that
you set by hand are examples for it: while the analysis is idle, FluidoDJ listens to some of
them (a few seconds each) and learns what your genres sound like. The more tracks with a
genre you have, the better it guesses the rest. Its own guesses and the genres from Discogs
never count as examples.

**Set genre by hand.** Select one or more tracks, right-click > **Set genre** and choose a
family and one of its styles, or **Other genre...** to type it. It is written into the files
and the detector learns from it.

Genres are grouped into **families**, which AlbumWall uses to choose tracks that go together:
House, Minimal, Disco, Techno, Trance, Breakbeats, Electro, UK Bass, Drum & Bass, Hard Dance,
EDM, Latin and urban, Afro and global, Hip-hop and R&B, Pop, Rock, Punk and Emo, Metal, Synth
and Dark Wave, Soul and Funk, Jazz and Blues, Folk and Country, Ambient and Downtempo, IDM and
Experimental, Cumbia and Cuarteto, Tropical and Caribbean, Folklore and Tango, Regional
Mexican, Brazil, Reggae and Ska, Tango Electrónico and Other.

### History

Every track heard on the master for 30 seconds is logged with its time and deck. **Export text** and
**Export CSV** save a session's list, for example to report the music played.

## Streaming

**Audius** and **Internet Archive** are free music on the internet that you can play on the
decks and in AlbumWall. You need an internet connection.

- **Trending** lists what is popular now; use the **Genre** list to narrow it.
- **Search** finds an artist, title or genre. **More results** loads more.
- Load a track as usual: it downloads first (*Downloading...*).
- Right-click > **Open on Audius / Internet Archive** opens its page.
- Every track shows its licence. Audius music is under the Audius Open Music License, and
  Internet Archive music under Creative Commons licences that allow commercial use.
- **Beatport** (coming soon) will let you stream from the Beatport catalogue with a Beatport
  subscription.

## AlbumWall

![The AlbumWall tab](manual/images/en-albumwall.jpg)

AlbumWall is a rule-based auto-DJ: it does not use artificial intelligence. You describe the
session in the form; it chooses the tracks, plans a tempo curve and mixes each track into the
next one by matching beats and keys.

### The form

| Field | Meaning |
|---|---|
| **Styles** | The styles to play, separated by commas (*house, techno*), or chosen with *Add a style*. Empty = any style. Tracks without a genre are never left out |
| **Length** | *Total*: minutes of the session (up to 12 hours). *By segments*: the session lasts what its segments add up to |
| **Endless** | Never ends: AlbumWall plans the next part as it plays |
| **BPM** | The overall tempo range (minimum and maximum), or empty |
| **Curve** | How the tempo moves along the session: *Rising*, *Steady*, *Falling*, *In waves* |
| **Sources** | **Library** (your collection), **Audius**, **Internet Archive**, or **Playlist** (see below) |

**By segments.** Build the session in parts with **Add segment**. Each segment has its minutes,
its tempo and, optionally, its own styles:

- a tempo: `124`
- a ramp: `124>128` (goes from 124 to 128 BPM)
- a range: `120-124`

**ADVANCED**

| Field | Meaning |
|---|---|
| **Crossfade (s)** | How long each transition lasts (up to 30 seconds) |
| **Tolerance (%)** | How far from the curve a track's tempo may be |
| **Half and double tempo** | A track at half or double the tempo counts as on the curve (a 64 BPM track fits a 128 curve) |
| **Max trim (s)** | How much of a track's end may be cut so a segment ends on time (0 never cuts; up to 3 minutes) |
| **Seed** | The same seed and form give the same session. Empty = a new one each time |

Press **Generate session** to plan it. If there are not enough tracks, AlbumWall widens the
rules step by step (more tempo tolerance, half and double tempo, neighbouring styles, artists
repeating sooner) and says what it did in the notices under the chart.

While a session plays, the button becomes **Apply from the current track**: change the form
and the rest of the session is planned again from the track that is playing.

### Playing from playlists

Tick **Playlist** under **Sources** and press **Choose playlists...** to tick one or more
playlists (a ticked folder brings every playlist in it). Or right-click a playlist or folder
in the tree > **Play with AlbumWall**: it is chosen and AlbumWall starts (if a session is
playing, it applies from the track that is playing).

- **Playlist** replaces the other sources: Library, Audius and Internet Archive turn off.
- AlbumWall still puts the tracks in its own order (tempo curve, key), not the playlist's.
- **Styles** filter the playlist (empty = all of it), and each segment's styles too. Tracks
  without a genre are never left out.
- When the playlist runs out, or no track of it fits the curve, Collection tracks of the chosen
  styles follow. **Back to AlbumWall** also prefers playlist tracks.
- Playlist tracks that are not in the Collection are left out; the notices say how many, and
  how many don't fit the BPM curve (leave **BPM** empty to follow the playlist's own tempo).

### The chart

The tempo curve (the band is the tolerance) with a dot for each track. Pinned tracks have a
ring, and a line shows where the session is. **Click a dot** to play from that track.

### The plan

| Column | Meaning |
|---|---|
| Track | Artist and title, and where it comes from (Library, Audius, Archive) |
| Start | When it starts in the session |
| BPM, Key | The track's, and where the BPM comes from (*tags*, the analysis, or *by hand*) |
| Target | The tempo the curve asks for there |
| Δ % | How far the track's tempo is from the target |
| Segment | Which segment it belongs to |
| Transition | For the current and the next track: *Fade*, *Cut*, *Phrase mix*, *Bass swap* or *Drop* |

Buttons on each row (and on the right-click menu):

- **Pin / Unpin**: a pinned track stays in its place when the rest is planned again.
- **Other**: a similar track in its place.
- **Remove**: the track does not come back in this session. **Bring back removed tracks** undoes
  it.
- Click the BPM to set the **BPM and key by hand** (kept for the session, and in the library
  for your own tracks).
- Double-click a row to play from that track.

### How AlbumWall mixes

For each pair of tracks it chooses the transition from what it knows about their beats:
a **bass swap** (the new track's bass comes in as the old one's goes out), a **phrase mix**,
a **cut** on the beat, or a **fade** when a track has no clear beat. It starts the next track
on the beat, keeps it in time, and eases each track back to its own tempo a few seconds after
the transition. With **Normalize** on, every track sounds equally loud.

Tracks from Audius and the Internet Archive are downloaded a little before their turn into a
temporary folder, and deleted once played.

## Take Over and Back to AlbumWall

**Take Over** (enabled while AlbumWall plays a single track, not during a transition):

- The track moves to the deck that is not playing (with both free, the focused deck) at the
  same position and tempo, with Key Lock on, and the AlbumWall strip's EQ, filter and level.
- If the crossfader would hide that deck, it moves to its side.
- AlbumWall stops but keeps its plan and its clock. The strip says *You're mixing by hand*.

![After Take Over: the track plays on a deck and the strip says *You're mixing by hand*](manual/images/en-takeover.jpg)

Now mix as usual with the two decks.

**Back to AlbumWall** (enabled while a deck plays and AlbumWall does not):

- AlbumWall takes the track that is playing (with both decks playing: the sync master, or the
  louder one) at the same point, with no cut. The deck stops and is emptied.
- It picks a next track that suits it (close tempo, compatible key, same family of styles),
  and mixes into it at the end of the track. **Skip** does it now.
- Tracks you played by hand are not repeated, and the session then walks back to its curve.

Both are also keyboard and MIDI actions (no key by default; set one in **Preferences >
Keyboard**), and so is **AlbumWall: Take Over / Back**, one action that does whichever fits.
On most DJ controllers it is **SHIFT + LOAD** (see [MIDI controllers](#midi-controllers)). Pressing **Play** on the AlbumWall strip while you mix by hand does the same as
Back to AlbumWall.

## Recording

**REC** (`Ctrl + R`) records the master output to a file named with the date and time. The
button shows the time elapsed, and its tooltip the file. In **Preferences > General** choose
the **Recording format** (WAV 24-bit or MP3 320 kbps) and the **Recordings folder**.

## Sampler

Eight one-shot sounds that play over the mix (after the decks and AlbumWall, before the master
level), for the classic air horn at the drop. Each slot has a built-in sound made by the app:
**Air horn**, **Siren**, **Laser**, **Riser**, **Impact**, **Clap**, **Kick** and **Snare
roll**.

- Play them with the **SAMPLER** pads of your controller, or with the *Sampler 1* to
  *Sampler 8* actions (no key by default; give them keys in Preferences > Keyboard).
![Preferences > Sampler](manual/images/en-sampler.jpg)

- In **Preferences > Sampler**, **Play** lets you hear a slot, **Choose file...** puts your own sound in a slot (an audio file
  of up to 30 seconds), **Built-in sound** goes back to the app's one, and **Sampler level**
  sets how loud they play.

## Keyboard shortcuts

All keys can be changed in **Preferences > Keyboard**: click **Change** next to an action and
press the new key (`Esc` cancels), or **Clear** to remove it. **Restore defaults** goes back to
these. **Export...** and **Import...** save and load your shortcuts to a file.

### Focused deck

| Key | Action |
|---|---|
| `Space` | Play / Pause |
| `C` | Cue |
| `Q` / `W` | Tempo down / up (`Shift` = fine) |
| `E` / `R` | Nudge back / forward |
| `S` | Sync on/off |
| `T` | Make master |
| `K` | Key Lock on/off |
| `[` / `]` | Key down / up one semitone |
| `'` | Key Sync |
| `1`–`8` | Hotcues (`Shift` + number deletes) |
| `L` | Loop on/off |
| `,` / `.` | Halve / double loop size |
| `I` / `O` | Loop in / out |
| `←` / `→` | Beatjump back / forward |
| `B` / `N` / `M` | Kill low / mid / high |
| `H` | Headphone cue |
| `F` | FX on/off |
| `G` | Next effect |
| `A` / `D` | FX Dry/Wet down / up |
| `Y` / `U` | FX parameter down / up |

### Global

| Key | Action |
|---|---|
| `Tab` | Switch focused deck |
| `Z` / `X` / `V` | Crossfader left / right / centre |
| `F1` / `F2` | Volume A down / up |
| `F3` / `F4` | Volume B down / up |
| `↑` / `↓` | Library: previous / next track |
| `Shift + ↑` / `Shift + ↓` | Library tree: previous / next item |
| `Shift + →` / `Shift + ←` | Library tree: open / close folder |
| `Enter` | Load selected track |
| `Ctrl + F` | Search the library |
| `Ctrl + A` | Select all the tracks in the list |
| `Delete` | Remove the selected tracks from the Collection (asks first) or from the playlist shown |
| `F5` | Browser mode |
| `Ctrl + R` | Record on/off |
| `Ctrl + =` / `Ctrl + -` | Zoom waveforms in / out |
| `Ctrl + ,` | Preferences |
| (none) | AlbumWall: Take Over, Back to AlbumWall, Take Over / Back |
| (none) | Sampler 1–8 |

The default keys are those of a US English keyboard; on other layouts some symbol keys (`[`, `]`, `'`) are elsewhere.

## MIDI controllers

FluidoDJ works with any MIDI DJ controller. Plug it in by USB, before or after opening the
app: it is found within a few seconds.

### Controllers that work right away

About 150 controllers have a **built-in mapping**: connect one and it works, with no setup.
Among them:

| Brand | Models |
|---|---|
| Pioneer DJ / AlphaTheta | DDJ-RB, DDJ-400, DDJ-FLX4, DDJ-200, DDJ-FLX2, DDJ-SB, DDJ-SB2, DDJ-SB3, DDJ-SX, CDJ-350 / 850 / 2000 (MIDI and HID modes) |
| Hercules | DJControl Inpulse 200 MK3 / 300 / 500, Starlight, Jogvision, Compact, MIX, AIR, Instinct, MP3, DJ Console (Mk1, Mk2, Mk4, RMX, RMX 2, 4-Mx), P32 DJ |
| Numark | Mixtrack Go, Party Mix II, Mixtrack (Pro, 3, Platinum, Platinum FX, Pro FX), DJ2Go, DJ2GO2 Touch, NS4FX, NS6II, NS7, Mixstream Pro, N4 |
| Native Instruments | Traktor Kontrol F1, S2 (Mk1, MK2, MK3), S3, S4 (MK2, MK3), X1 (MK1, MK2), Z1, MX2 |
| Denon DJ | MC3000, MC4000, MC6000MK2, MC7000, DN-SC2000, DN-HS5500 |
| Reloop, Vestax, Behringer | Terminal Mix, Mixage, Beatmix MK2, Jockey 3; VCI-100 / 300 / 400, Typhoon; CMD Micro, CMD STUDIO 2a / 4a, BCD2000 / 3000 |
| Others | Roland DJ-505, Korg KAOSS DJ, Allen & Heath Xone:K1 / K2 / K3, Novation Launchpad, MIDI Fighter, Stanton, Gemini, American Audio, Ion, MixVibes... |

The full list is in the app's documentation (*docs/CONTROLLERS.md*). Native Instruments
Traktor controllers, the Pioneer CDJs in HID mode and a few others are **HID** devices, not
MIDI: FluidoDJ opens them by itself, and they show up as *HID: model* in Preferences >
Controllers, with MIDI Learn and lights working the same way.

The built-in mappings were made from the MIDI messages each brand publishes and have not all
been tried on every controller yet. If a control does something else, fix it with MIDI Learn
(below); what you learn replaces only that control.

The same layout on every controller, as far as its controls allow:

| Control | What it does |
|---|---|
| PLAY, CUE, SYNC | Play/pause, cue, sync. SHIFT + SYNC: make master (where it is free) |
| Tempo fader | Tempo, with soft takeover (it moves once the fader passes the current value) |
| Jog wheel | Playing: nudge (speeds the deck up or slows it down while you turn it). Paused: search. Touching the top in vinyl mode: scratch. VINYL (where the controller has one) turns vinyl mode on and off |
| Channel fader, TRIM, EQ, FILTER | The deck's mixer channel |
| Crossfader, MASTER, HEADPHONES level and mix, CUE | The master section |
| Browser knob, push | Move through the track list, enlarge the library |
| LOAD | Load the selected track on that deck |
| **SHIFT + LOAD** | **AlbumWall: Take Over / Back** |
| LOOP IN / OUT, RELOOP/EXIT, 4 BEAT | Loop in, loop out, loop on/off |
| CUE/LOOP CALL ◀ ▶ | Beatjump back / forward |
| FX buttons and knobs | Left side FX 1, right side FX 2: on/off, next effect, parameter, Dry/Wet |

Pads, by pad mode:

| Pad mode | Pads |
|---|---|
| HOT CUE | Hotcues 1–8 (1–4 on four-pad controllers). SHIFT + pad deletes |
| BEAT LOOP / LOOP / ROLL (SLICER on the DDJ-RB) | 1 loop on/off, 2 halve, 3 double, 4 loop in, 5 loop out, 7 beatjump back, 8 forward |
| BEAT JUMP | Beatjump back and forward |
| PAD FX / FX | FX on/off, next effect, parameter, Dry/Wet |
| SAMPLER | The [Sampler](#sampler) sounds 1–8 (on four-pad controllers, deck A plays 1–4 and deck B 5–8) |

Notes by model:

- **DDJ-RB**: SHIFT + pad mode button gives BEAT JUMP. FX1 and FX2 drive FX 1 and FX 2.
- **DDJ-400 / DDJ-FLX4**: BEAT FX drives FX 1, and the CH SELECT switch assigns deck 1, deck 2 or both to it.
- **DDJ-200**: no browser, LOAD, trim or master knob. SHIFT + the jog wheels move through the
  library (see [Keyboard and controllers in the tree](#keyboard-and-controllers-in-the-tree)) and
  SHIFT + CUE loads the selected track on that deck. Pads are hotcues; SHIFT + pad plays the
  sampler.
- **DDJ-FLX2**: no browser or LOAD. Pad modes with SHIFT + BEAT SYNC and a pad. **SMART FADER**
  is AlbumWall Take Over / Back.
- **Inpulse 200 MK3**: **ASSIST./PREP.** is AlbumWall Take Over / Back. SHIFT + HIGH: gain.
- **Starlight**: no browser or LOAD. SHIFT + FILTER: FX Dry/Wet; SHIFT + BASS: FX parameter.
- **Mixtrack Go**: MODE cycles the pads through hotcue, loop, FX and sampler.
- **Party Mix II**: CUE, LOOP, SAMPLER and EFFECT choose the pad mode.
- The **DDJ-200**, **Starlight** and **Party Mix II** have no free button for AlbumWall: use
  the app's buttons or a key.

![Preferences > Controllers](manual/images/en-controllers.jpg)

**Preferences > Controllers** lists the connected controllers, turns a built-in mapping on or
off, and **Back to the built-in mapping** forgets what you learned on that controller.

### MIDI Learn

1. Press **LEARN** in the top bar.
2. Click a control on the screen (a knob, fader or button), or press its key.
3. Move the knob, fader or button on the controller. The assignment shows next to the control.
4. Repeat for every control. Right-click a control to remove its assignment.
5. Press **LEARN** again to finish.

Use it for any other controller, or to change a control of one with a built-in mapping.

Every keyboard action can be learned, plus every knob and fader (EQ, filter, gain, volume,
crossfader, tempo, FX, Dry/Wet, master, cue mix, phones), and Take Over / Back to AlbumWall.
Knobs that send absolute values pick up softly (no jumps); endless encoders are detected
automatically. Buttons with lights (Play, Cue, Sync, Master, Key Lock, hotcues, loop, FX and
kills) light up on the controller. Assignments are saved automatically.

## Preferences

| Tab | Settings |
|---|---|
| **Audio** | Device type (ASIO, Windows Audio/WASAPI...), master output, headphones (cue) output, sample rate, buffer size, the device's control panel, test tone |
| **Keyboard** | Shortcuts (see above) |
| **Library** | Music folders, Rescan, Export and Import a collection (Traktor, Rekordbox, iTunes), Restore removed tracks |
| **Controllers** | Connected MIDI controllers, built-in mappings on/off, back to the built-in mapping |
| **Sampler** | The eight sampler sounds and the sampler level |
| **General** | Language (Spanish, English or system default), key notation, library text size (Small, Medium or Large, the default), recording format and folder, look up missing genres online (Discogs), show the phrases and vocals on the waveforms |

**Audio tips.** Use ASIO if your sound card has a driver for it: it gives the lowest latency.
With a DJ controller that has its own sound card, pick it as the device, with outputs 1-2 as
master and 3-4 as headphones. If the sound crackles, raise the buffer size.

## Trial and licence

- For the first **140 hours of music** everything works. Only the time something plays counts
  (decks, cue preview, AlbumWall, sampler), once even when two decks play together; time with
  everything paused does not. The top bar shows the hours left (minutes in the last hour), and
  a notice appears when 10 hours and 1 hour are left.
- When the trial ends the song playing finishes, but nothing new starts. FluidoDJ still opens,
  with your library and settings, but it does not play until you buy it.
- **Microsoft Store**: buy it from the licence window (**Buy in the Microsoft Store**); the
  licence follows your Microsoft account.
- **ideapixel.com.ar**: after buying you get a licence key by email. Click the trial status in
  the top bar, paste the key in **Licence key** and press **Activate** (needs internet once).
  To move a key to another computer, write to support.

## Help and support

- **Manual** (top bar) opens this manual in the app's language.
- **About** shows the version, the licence agreement, third-party notices and a **Write to
  support** link.
- Privacy policy: <https://sites.google.com/view/fluidodj-privacy-policy>

## Troubleshooting

| Problem | What to do |
|---|---|
| No sound | Preferences > Audio: check the device and the master output, press **Test**. Check the master and channel faders and the crossfader |
| Crackles or drop-outs | Raise the buffer size; use ASIO; close other heavy programs |
| A track has no BPM or the beats drift | Right-click > **Analyse BPM/Key/Genre**; fix the grid with **Beat here** / **Bar here** |
| A track has the wrong genre | Right-click > **Set genre**, or **Analyse BPM/Key/Genre** to look it up again |
| "files could not be tagged (read-only?)" | The files or the folder are read-only. FluidoDJ keeps the analysis in its library anyway |
| AlbumWall says there are not enough tracks | Add styles or sources, widen the BPM range or the tolerance, tick **Half and double tempo** |
| Streaming says *could not connect* | Check the internet connection; the service may be down for a while |
| The controller does nothing | Check Preferences > Controllers: it should be listed. If its built-in mapping is off, turn it on; if it has none, assign its controls with **LEARN** |
| A controller button does the wrong thing | Fix it with **LEARN**: click the control on the screen and press the button |
