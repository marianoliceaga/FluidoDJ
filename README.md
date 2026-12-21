# FluidoDJ

*[English version](README.en.md)*

Software de DJ para fiestas, para Windows. Tiene dos bandejas para mezclar a mano (con mouse y
teclado, unos 150 controladores MIDI y HID con mapeo incorporado o MIDI Learn, ASIO/WASAPI,
sync, key lock, grilla de beats, mezcla armónica, dos unidades de efectos compartidas que se
asignan a cualquier canal, sampler y grabación) y AlbumWall: un auto-DJ (sin IA) que arma y
mezcla la sesión solo, como tercer canal del mixer, para dejar la música sonando sin nadie al
lado. AlbumWall toca de la Colección, de Audius, de Internet Archive o solo de las playlists que
elijas. Con "Tomar el control" pasás a mezclar a mano sin cortar, y con "Volver a AlbumWall" el
auto-DJ retoma desde lo que suena. La librería es como la de Traktor (árbol con Colección,
playlists, Explorador e Historial; importa y exporta Traktor y Rekordbox). Detecta BPM,
tonalidad, grilla y género (el género sin conexión, aprendiendo de la propia Colección) y los
escribe en las etiquetas. Interfaz en español e inglés.

**Repositorio privado. Software propietario: Copyright (C) 2026 Mariano Liceaga. Todos los
derechos reservados.** No publicar ni compartir este código.

- Licencia para usuarios finales: [EULA.md](EULA.md)
- Componentes de terceros y sus licencias: [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md)
- Política de privacidad: [PRIVACY.md](PRIVACY.md), publicada en Google Sites:
  https://sites.google.com/view/fluidodj-privacy-policy (si cambia PRIVACY.md, hay que
  actualizar esa página a mano).
- Manual de uso: [docs/MANUAL.es.md](docs/MANUAL.es.md) y [docs/MANUAL.en.md](docs/MANUAL.en.md). Los PDF
  (`docs/manual/`) van dentro del ejecutable (botón del libro arriba a la derecha); después de
  cambiar el manual o las capturas, regenerarlos con `tools/manual/build.sh` (pandoc + Node con
  Playwright).
- Plan y etapas: [docs/PLAN.md](docs/PLAN.md)
- Género (familias, Discogs, credenciales): [docs/GENRE.md](docs/GENRE.md)
- Controladores MIDI y HID (mapeos incorporados, sampler): [docs/CONTROLLERS.md](docs/CONTROLLERS.md)
- AlbumWall en C++ (planificador, transiciones, Tomar el control, fuente Playlist): [docs/AUTODJ.md](docs/AUTODJ.md)
- Análisis de BPM, tonalidad y grilla: [docs/ANALYSIS.md](docs/ANALYSIS.md)
- Ficha de la Microsoft Store (textos en inglés y español): [docs/STORE.md](docs/STORE.md)
- Beatport y otros servicios de streaming: [docs/BEATPORT.md](docs/BEATPORT.md),
  [docs/STREAMING-PARTNERS.md](docs/STREAMING-PARTNERS.md)

## Origen

FluidoDJ parte del código de [BatidoMix](https://github.com/marianoliceaga/BatidoMix) del
15/11/2026 (commit `d39e5ca`), en un repositorio nuevo, sin su historia. Le suma, reescrito en
C++, el auto-DJ de [AlbumWall-DJ](https://github.com/marianoliceaga/AlbumWall-DJ) y la
detección de BPM, tonalidad y género de
[bpm-key-tagger](https://github.com/marianoliceaga/bpm-key-tagger). BatidoMix y AlbumWall-DJ
siguen publicándose por separado, cada uno con su ficha en la Store.

Las decisiones de diseño heredadas de BatidoMix están en
[docs/BATIDOMIX-PLAN.md](docs/BATIDOMIX-PLAN.md).

## Requisitos (Windows)

- Visual Studio 2026 con la carga de trabajo **"Desarrollo para escritorio con C++"**
  (incluye el compilador MSVC y CMake).
- Git (CMake descarga las dependencias la primera vez).

## Compilar

Desde una "Developer PowerShell for VS 2026":

```powershell
cmake --preset vs2026
cmake --build --preset release
```

El ejecutable queda en `build/FluidoDJ_artefacts/Release/FluidoDJ.exe`, junto a
`libmp3lame.dll`, que tiene que acompañarlo siempre, y `onnxruntime.dll`. La detección de género
con CLAP busca `clap_audio.onnx` al lado del ejecutable (no está en el repo: lo arman
`tools/genre/clap_export.py` y `clap_fp16.py`, y el workflow `Release` lo incluye);
`-DFLUIDODJ_CLAP_MODEL=<ruta>` lo copia ahí en cada compilación. Sin él, la app usa el primer
modelo de género. Los tests:
`build/FluidoDJTests_artefacts/Release/FluidoDJTests.exe` (código de salida 0 = todo bien).

## Tests en Linux (solo para desarrollo)

FluidoDJ se publica solo para Windows, pero también compila en Linux para correr los tests en
las sesiones en la nube (Ubuntu 24.04):

```bash
sudo apt-get install -y ninja-build libasound2-dev libjack-jackd2-dev libcurl4-openssl-dev \
  libfreetype6-dev libfontconfig1-dev libx11-dev libxcomposite-dev libxcursor-dev libxext-dev \
  libxinerama-dev libxrandr-dev libxrender-dev
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --target FluidoDJTests
build/FluidoDJTests_artefacts/Release/FluidoDJTests
```

Si la red no deja bajar SQLite de `www.sqlite.org`, se puede usar una copia local de la misma
versión con `-DFETCHCONTENT_SOURCE_DIR_SQLITE=<carpeta con sqlite3.c y sqlite3.h>`.

## Banco de pruebas del análisis

`FluidoDJAnalysisBench` mide cuánto aciertan la detección de BPM y de tonalidad, con temas
sintéticos o con los tuyos. Ver [docs/ANALYSIS.md](docs/ANALYSIS.md).

## Releases

El workflow `Release` (a mano desde Actions, o con un tag `1.2.3`) compila en Windows y publica
el zip portable, el instalador de Inno Setup y los dos MSIX (sin firmar para Partner Center, y
autofirmado para instalar a mano), con el codificador CLAP adentro. La identidad del MSIX en
`packaging/make-msix.ps1` es la que reservó Partner Center (`2036Mendoza.FluidoDJ`). Los pasos
de cada envío a la Store y los textos de la ficha están en [docs/STORE.md](docs/STORE.md).

## Traducciones

Los textos del código están en inglés dentro de `TRANS("...")`. Cada idioma adicional es un
archivo en `resources/translations/` con el formato de JUCE:

```
"Deck A" = "Bandeja A"
```

Para agregar un idioma: crear el archivo, sumarlo a `juce_add_binary_data` en `CMakeLists.txt`
y registrarlo en `src/i18n/Localisation.cpp`.
