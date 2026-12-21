# FluidoDJ

*[Versión en español](README.md)*

DJ software for parties, for Windows. It has two decks for mixing by hand (with mouse and
keyboard, about 150 MIDI and HID controllers with a built-in mapping or MIDI Learn, ASIO/WASAPI,
sync, key lock, beat grid, harmonic mixing, two shared effect units that any channel can be
assigned to, a sampler and recording) and AlbumWall: a rule-based auto-DJ (no AI) that plans and
mixes the session by itself, as a third mixer channel, so the music keeps going with nobody at
the computer. AlbumWall plays from the Collection, Audius, the Internet Archive or only the
playlists you choose. "Take Over" moves you to mixing by hand without a cut, and "Back to
AlbumWall" lets the auto-DJ carry on from what is playing. The library is like Traktor's (a tree
with Collection, playlists, Explorer and History; it imports and exports Traktor and Rekordbox).
It detects BPM, key, beat grid and genre (genre offline, learning from the user's own
Collection) and writes them into the tags. Interface in English and Spanish.

**Private repository. Proprietary software: Copyright (C) 2026 Mariano Liceaga. All rights
reserved.** Do not publish or share this code.

- End-user licence: [EULA.md](EULA.md)
- Third-party components and their licences: [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md)
- Privacy policy: [PRIVACY.md](PRIVACY.md), published on Google Sites:
  https://sites.google.com/view/fluidodj-privacy-policy (if PRIVACY.md changes, that page has
  to be updated by hand).
- User manual: [docs/MANUAL.en.md](docs/MANUAL.en.md) and [docs/MANUAL.es.md](docs/MANUAL.es.md).
  The PDFs (`docs/manual/`) are built into the executable (the book button at the top right);
  after changing the manual or its screenshots, rebuild them with `tools/manual/build.sh`
  (pandoc + Node with Playwright).
- Plan and stages: [docs/PLAN.md](docs/PLAN.md) (Spanish)
- Genre (families, Discogs, credentials, the offline model): [docs/GENRE.md](docs/GENRE.md) (Spanish)
- MIDI and HID controllers (built-in mappings, sampler): [docs/CONTROLLERS.md](docs/CONTROLLERS.md)
- AlbumWall in C++ (planner, transitions, Take Over, Playlist source): [docs/AUTODJ.md](docs/AUTODJ.md)
- BPM, key and grid analysis: [docs/ANALYSIS.md](docs/ANALYSIS.md) (Spanish)
- Microsoft Store listing (texts in English and Spanish): [docs/STORE.md](docs/STORE.md)
- Beatport and other streaming services: [docs/BEATPORT.md](docs/BEATPORT.md),
  [docs/STREAMING-PARTNERS.md](docs/STREAMING-PARTNERS.md) (Spanish)

## Origin

FluidoDJ starts from the [BatidoMix](https://github.com/marianoliceaga/BatidoMix) code of
2026-11-15 (commit `d39e5ca`), in a new repository without its history. It adds, rewritten in
C++, the auto-DJ of [AlbumWall-DJ](https://github.com/marianoliceaga/AlbumWall-DJ) and the BPM,
key and genre detection of [bpm-key-tagger](https://github.com/marianoliceaga/bpm-key-tagger).
BatidoMix and AlbumWall-DJ keep being released separately, each with its own Store listing.

The design decisions inherited from BatidoMix are in
[docs/BATIDOMIX-PLAN.md](docs/BATIDOMIX-PLAN.md) (Spanish).

## Requirements (Windows)

- Visual Studio 2026 with the **"Desktop development with C++"** workload (it includes the
  MSVC compiler and CMake).
- Git (CMake downloads the dependencies the first time).

## Building

From a "Developer PowerShell for VS 2026":

```powershell
cmake --preset vs2026
cmake --build --preset release
```

The executable ends up in `build/FluidoDJ_artefacts/Release/FluidoDJ.exe`, next to
`libmp3lame.dll`, which must always go with it, and `onnxruntime.dll`. Genre detection with
CLAP looks for `clap_audio.onnx` next to the executable (it is not in the repository:
`tools/genre/clap_export.py` and `clap_fp16.py` make it, and the `Release` workflow includes it);
`-DFLUIDODJ_CLAP_MODEL=<path>` copies it there after each build. Without it, the app uses the
first genre model. The tests: `build/FluidoDJTests_artefacts/Release/FluidoDJTests.exe` (exit
code 0 = all good).

## Tests on Linux (development only)

FluidoDJ ships for Windows only, but it also builds on Linux so the tests can run in cloud
sessions (Ubuntu 24.04):

```bash
sudo apt-get install -y ninja-build libasound2-dev libjack-jackd2-dev libcurl4-openssl-dev \
  libfreetype6-dev libfontconfig1-dev libx11-dev libxcomposite-dev libxcursor-dev libxext-dev \
  libxinerama-dev libxrandr-dev libxrender-dev
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --target FluidoDJTests
build/FluidoDJTests_artefacts/Release/FluidoDJTests
```

If the network does not allow downloading SQLite from `www.sqlite.org`, use a local copy of the
same version with `-DFETCHCONTENT_SOURCE_DIR_SQLITE=<folder with sqlite3.c and sqlite3.h>`.

## Analysis bench

`FluidoDJAnalysisBench` measures how often the BPM and key detection are right, with synthetic
tracks or your own. See [docs/ANALYSIS.md](docs/ANALYSIS.md).

## Releases

The `Release` workflow (by hand from Actions, or with a `1.2.3` tag) builds on Windows and
publishes the portable zip, the Inno Setup installer and the two MSIX packages (unsigned for
Partner Center, and self-signed to install by hand), with the CLAP encoder inside. The MSIX
identity in `packaging/make-msix.ps1` is the one Partner Center reserved
(`2036Mendoza.FluidoDJ`). The steps of each Store submission and the listing texts are in
[docs/STORE.md](docs/STORE.md).

## Translations

The texts in the code are in English inside `TRANS("...")`. Each additional language is a file
in `resources/translations/` in JUCE's format:

```
"Deck A" = "Bandeja A"
```

To add a language: create the file, add it to `juce_add_binary_data` in `CMakeLists.txt` and
register it in `src/i18n/Localisation.cpp`.
