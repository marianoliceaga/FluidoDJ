# FluidoDJ en la Microsoft Store

Textos de la ficha y lista de pasos para el envío en Partner Center. Los textos de la ficha
están en inglés y en español, listos para pegar.

## Antes de enviar

| Paso | Estado |
|---|---|
| Reservar el nombre "FluidoDJ" en Partner Center | Hecho (01/12/2026, Store ID 9MWMQDD4XTHV) |
| Copiar `Package/Identity/Name` y `Publisher` de "Product identity" a `packaging/make-msix.ps1` | Hecho: coinciden (`2036Mendoza.FluidoDJ`, `CN=CEBE635E-…`) |
| Publicar la política de privacidad ([PRIVACY.md](../PRIVACY.md)) en una página pública | Hecho: Google Sites (01/12/2026) |
| Secretos `DISCOGS_KEY` y `DISCOGS_SECRET` en el repo | Sin confirmar (sin ellos no hay búsqueda de género por internet) |
| Acuerdo de licencia de ASIO con Steinberg | Sin confirmar (BATIDOMIX-PLAN.md: hay que firmarlo antes de publicar) |
| Probar en Windows las etapas 6 a 8 (canal y panel de AlbumWall, Tomar el control) | Sin confirmar |
| Correr el workflow `Release` con la versión 1.0.0 | Pendiente |
| Subir `FluidoDJ-1.0.0-x64-store.msix` a la sección "Packages" | Pendiente |

## Datos del envío

| Campo | Valor |
|---|---|
| Precio | USD 79.99 (escalón de la Store; no hay 79.00) |
| Prueba gratis | Sí, "la prueba no vence" en Partner Center: la app cuenta 140 horas de reproducción |
| Mercados | Todos |
| Categoría | Music (subcategoría: none) |
| Clasificación por edad (IARC) | Sin contenido propio, sin compras dentro de la app, sin intercambio entre usuarios. Accede a internet (streaming de Audius e Internet Archive), sin cuentas |
| URL de privacidad | https://sites.google.com/view/fluidodj-privacy-policy |
| Sitio web | https://ideapixel.com.ar |
| Contacto de soporte | support@ideapixel.com.ar |
| Requisitos | Windows 10/11 x64, placa de audio (ASIO o WASAPI); teclado y mouse; controlador MIDI opcional |
| Capacidad `runFullTrust` | Es una app de escritorio (Win32) empaquetada: explicarlo en "Submission options" cuando Partner Center lo pida |
| Fecha de publicación | "Publish as soon as it passes certification" o una fecha fija (3/12/2026). La certificación puede tardar hasta 3 días hábiles |

## Ficha en inglés

**Product name:** FluidoDJ

**Short description (≤ 1000 characters)**

DJ software for parties. Mix by hand on two decks, or let AlbumWall, the built-in auto-DJ,
plan and mix the whole night on its own. Take over whenever you want, and hand the mix back
when you are done.

**Description**

FluidoDJ is a DJ app for Windows built for parties. When someone is at the decks, it is a
full two-deck mixer. When nobody is, AlbumWall keeps the music going: an auto-DJ that plans
a set by styles, tempo and energy, and mixes it like a DJ would. No AI, no subscription, no
account.

AlbumWall, the auto-DJ
- Plan the night in sections: styles, BPM range and length for each one, or play forever.
- An energy curve shapes the set; you see it as a chart and as a track list.
- Four transitions (bass swap, one-phrase blend, cut and fade), chosen for each pair of
  tracks, with beatmatching and harmonic awareness.
- Pin, swap, remove or bring back any track of the plan; fix a wrong BPM or key.
- Skips fade-ins and silences, replaces tracks that fail, and levels every track with
  Normalize.
- Plays from your music folder and library, and from Audius and the Internet Archive.

Take Over and Back to AlbumWall
- One button moves the track AlbumWall is playing to a free deck, at the same point, without
  a gap. You keep mixing by hand.
- Another button hands the mix back: AlbumWall picks a track that fits what is playing (BPM,
  key and genre), matches it and makes the transition by itself.

Two decks for mixing by hand
- Sync, key lock, harmonic mixing, hotcues, loops and quantize.
- Two shared effect units, any channel into either or both: delay, echo, reverb, beatmasher and gater.
- Full control with mouse and keyboard, MIDI Learn for your controller.
- ASIO and WASAPI audio, headphone cue, master recording to WAV or MP3.

Your library, analysed
- Detects BPM, key and genre, offline, and writes them into your files' tags without
  overwriting what is already there.
- Analyse whole folders at once. Optional online genre lookup with Discogs.

Interface in English and Spanish. Your music and settings stay on your computer.

**Features (one per line, ≤ 200 characters each)**

- AlbumWall auto-DJ: plans and mixes the whole set by itself
- Plan in sections by style, BPM and length, or play forever
- Energy curve with chart and editable track list
- Four transitions with beatmatching: bass swap, blend, cut and fade
- Take Over: move the playing track to a deck without a gap
- Back to AlbumWall: the auto-DJ picks up from what is playing
- Two decks with sync, key lock, hotcues, loops and effects
- Mouse, keyboard and MIDI controller support (MIDI Learn)
- ASIO and WASAPI audio, headphone cue, master recording
- Offline BPM, key and genre detection, written to your tags
- Music from your folders, Audius and the Internet Archive
- English and Spanish interface

**Search terms (up to 7)**

DJ, auto DJ, mixer, party, DJ software, music mixing, BPM

**Release notes (1.0.0)**

First release of FluidoDJ: two-deck DJ software with AlbumWall, the auto-DJ, Take Over and
Back to AlbumWall, offline BPM, key and genre detection, and music from Audius and the
Internet Archive.

**Copyright:** © 2026 Mariano Liceaga

## Ficha en español

**Nombre:** FluidoDJ

**Descripción breve**

Software de DJ para fiestas. Mezclá a mano con dos bandejas, o dejá que AlbumWall, el
auto-DJ incluido, arme y mezcle la noche solo. Tomá el control cuando quieras y devolvele la
mezcla cuando termines.

**Descripción**

FluidoDJ es una aplicación de DJ para Windows pensada para fiestas. Cuando hay alguien en
las bandejas, es un mixer completo de dos bandejas. Cuando no hay nadie, AlbumWall mantiene
la música: un auto-DJ que arma un set por estilos, tempo y energía, y lo mezcla como lo haría
un DJ. Sin IA, sin suscripción, sin cuentas.

AlbumWall, el auto-DJ
- Armá la noche en tramos: estilos, rango de BPM y duración de cada uno, o sin fin.
- Una curva de energía da forma al set; la ves como gráfica y como lista de temas.
- Cuatro transiciones (cambio de bajos, mezcla de una frase, corte y fundido), elegidas para
  cada par de temas, cuadrando los golpes y respetando la tonalidad.
- Fijá, cambiá, quitá o recuperá cualquier tema del plan; corregí un BPM o una tonalidad.
- Saltea fundidos y silencios, reemplaza los temas que fallan y empareja el volumen con
  Normalizar.
- Toma música de tu carpeta y tu biblioteca, de Audius y de Internet Archive.

Tomar el control y Volver a AlbumWall
- Un botón pasa el tema que suena en AlbumWall a una bandeja libre, en el mismo punto, sin
  cortes. Seguís mezclando a mano.
- Otro botón le devuelve la mezcla: AlbumWall elige un tema que encaje con lo que suena (BPM,
  tonalidad y género), lo cuadra y hace la transición solo.

Dos bandejas para mezclar a mano
- Sync, key lock, mezcla armónica, hotcues, loops y quantize.
- Dos unidades de efectos compartidas, cualquier canal en una o las dos: delay, echo, reverb, beatmasher y gater.
- Control total con mouse y teclado, MIDI Learn para tu controlador.
- Audio ASIO y WASAPI, pre-escucha con auriculares, grabación del master en WAV o MP3.

Tu biblioteca, analizada
- Detecta BPM, tonalidad y género, sin conexión, y los escribe en las etiquetas de tus
  archivos sin pisar lo que ya tienen.
- Analizá carpetas enteras de una vez. Búsqueda de género por internet con Discogs, opcional.

Interfaz en español e inglés. Tu música y tu configuración quedan en tu computadora.

**Funciones**

- Auto-DJ AlbumWall: arma y mezcla el set entero solo
- Plan en tramos por estilo, BPM y duración, o sin fin
- Curva de energía con gráfica y lista de temas editable
- Cuatro transiciones cuadrando golpes: cambio de bajos, mezcla, corte y fundido
- Tomar el control: el tema que suena pasa a una bandeja sin cortes
- Volver a AlbumWall: el auto-DJ retoma desde lo que suena
- Dos bandejas con sync, key lock, hotcues, loops y efectos
- Mouse, teclado y controladores MIDI (MIDI Learn)
- Audio ASIO y WASAPI, pre-escucha y grabación del master
- Detección de BPM, tonalidad y género sin conexión, escrita en las etiquetas
- Música de tus carpetas, Audius e Internet Archive
- Interfaz en español e inglés

**Términos de búsqueda**

DJ, auto DJ, mezclador, fiesta, software DJ, mezclar música, BPM

**Notas de la versión (1.0.0)**

Primera versión de FluidoDJ: software de DJ de dos bandejas con AlbumWall, el auto-DJ, Tomar
el control y Volver a AlbumWall, detección de BPM, tonalidad y género sin conexión, y música
de Audius e Internet Archive.

## Capturas (1366×768 o más, PNG)

1. Las dos bandejas y el mixer, con AlbumWall sonando en su tira.
2. La pestaña AlbumWall: formulario con tramos, gráfica de energía y lista del plan.
3. Una transición de AlbumWall en curso (ondas de las dos pistas internas).
4. "Tomar el control": la pista pasada a una bandeja, con el botón "Volver a AlbumWall".
5. La biblioteca con BPM, tonalidad y género, y la sección Streaming.
6. Preferencias de audio (ASIO) y MIDI Learn.

Una tanda en inglés y otra en español.

## Después del 1.0

- Beatport, cuando haya acuerdo de partner (etapa 9), sale en una actualización.
