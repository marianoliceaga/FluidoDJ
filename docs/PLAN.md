# FluidoDJ — Plan y decisiones

Plan aprobado el 30/11/2026. Una sola app para pasar música en una fiesta: mezcla a mano con
las bandejas de BatidoMix, o AlbumWall, un auto-DJ (sin IA) que mezcla solo cuando nadie
atiende. Las decisiones heredadas de BatidoMix siguen en [BATIDOMIX-PLAN.md](BATIDOMIX-PLAN.md).

## Decisiones (entrevista del 29 y 30/11/2026)

| Tema | Decisión |
|---|---|
| Repositorio | `FluidoDJ`, privado, código cerrado; empieza con un primer commit limpio (sin la historia de BatidoMix) |
| Base | El código de BatidoMix (C++ / JUCE); AlbumWall-DJ y bpm-key-tagger se reescriben en C++ adentro |
| Apps existentes | BatidoMix y AlbumWall-DJ se siguen publicando por separado, con sus fichas en la Store |
| Plataforma | Solo Windows. Compila en Linux únicamente para correr los tests en la nube |
| Idiomas | Español e inglés |
| AlbumWall | Un tercer canal del mixer, con su propia tira de canal, al lado de las bandejas A y B. Sin web, servidor Node ni Electron; la CLI `batidj` se descarta |
| AlbumWall: se mantiene | Plan por estilos, rango de BPM y tramos; curva de energía; Fijar, Otra, Quitar, Recuperar; Aplicar cambios; correcciones de BPM y tonalidad; duración infinita; reemplazo de pistas que fallan; salteo de fundidos y silencios; cuatro transiciones (cambio de bajos, mezcla de una frase, corte, fundido); cuadrar golpes; Drop; Normalizar |
| AlbumWall: se quita | Exportar M3U, guardar y abrir sesiones, su grabador propio (queda el grabador del master), la fuente Spotify, el plan escrito como texto ("10m@118"): los tramos se arman en el formulario (01/12/2026) |
| Fuentes | Carpeta de música, biblioteca, Audius, Internet Archive y, más adelante, Beatport (cuando haya acuerdo de partner) |
| Tomar el control | Botón "Take Over": la pista que suena en AlbumWall pasa a una bandeja libre, en la misma posición, sin que se note; AlbumWall se pausa |
| Volver a AlbumWall | Botón "Back to AlbumWall": AlbumWall elige una pista que encaje con lo que suena (BPM, tonalidad, género), la cuadra y hace la transición sola |
| Take Over y Volver (01/12/2026) | Bandeja: la que no suena; si las dos están libres, la que tiene el foco; con las dos sonando o en una transición, el botón se desactiva. La bandeja recibe EQ, filtro, volumen y nivel de la tira, y el crossfader se mueve si la tapaba. Al volver: la bandeja que suena (con dos, la master de sync o la que más se oye); su pista entra a AlbumWall en el mismo punto y AlbumWall mezcla al final de esa pista (Saltar: ya). La pista que sigue sale de las fuentes de la sesión, sin repetir lo que sonó, ni lo pasado a mano. El reloj de la curva sigue corriendo y lo que queda se replanifica hacia la curva. Sin BPM: fundido. Play en la tira mientras mezclás a mano = Volver |
| Género | Primero la etiqueta, después el género de la fuente, después una búsqueda en internet y, sin conexión, un modelo propio dentro de la app. Tiene que funcionar sin internet |
| Modelo de género | Entrenado con temas Creative Commons (CC BY, BY-SA, CC0) |
| Lista de géneros | Las familias de estilos de AlbumWall |
| Guardado | BPM, tonalidad y género se escriben solos en las etiquetas del archivo (TBPM, TKEY, TCON) y en la biblioteca; nunca se pisa un dato que el archivo ya tiene |
| Analizadores | Los tres (BatidoMix, AlbumWall y bpm-key-tagger) se unifican en uno; queda lo más preciso según un banco de pruebas |
| Análisis por carpeta | Se mantiene como acción de la biblioteca (carpeta y subcarpetas) |
| Compilación y tests | En la nube |

## Puntos que estaban abiertos (y cómo quedaron)

| Tema | Cómo quedó |
|---|---|
| Servicio de búsqueda de género en internet | Discogs (elegido el 01/12/2026; ver [GENRE.md](GENRE.md)) |
| Género con poca confianza | Se escribe en el archivo igual (TekTek, 03/12/2026); la biblioteca lo muestra en gris con "?" |
| AlbumWall y el crossfader | El canal de AlbumWall no pasa por el crossfader; los botones A / – / B de la tira lo asignan a un lado |
| Normalizar | Solo en el canal de AlbumWall |
| Identidad en la Store | Reservada el 01/12/2026 (Store ID 9MWMQDD4XTHV); ver [STORE.md](STORE.md) |
| Política de privacidad | Publicada en Google Sites el 01/12/2026 |

## Etapas

Cada etapa termina en un pull request.

1. **Esqueleto.** El código de BatidoMix renombrado a FluidoDJ, sin Linux ni macOS como productos, con los tests pasando.
2. **Analizador unificado de BPM y tonalidad.** Banco de pruebas de precisión, análisis automático al cargar, escritura de etiquetas y análisis por carpeta. Resultados en [ANALYSIS.md](ANALYSIS.md).
3. **Género con conexión.** Columna de género, familias de estilos, género de la fuente y búsqueda en internet. Con el género, corregir el BPM al rango típico del estilo (mitad o doble), como hace AlbumWall-DJ. Detalles en [GENRE.md](GENRE.md).
4. **Género sin conexión.** El modelo dentro de la app y cómo se entrena (en GitHub Actions, con temas CC del Free Music Archive). Ver [GENRE.md](GENRE.md).
5. **El cerebro de AlbumWall.** Planificador, curva, elección de transiciones y replanificación en C++, con los tests de TypeScript portados. Ver [AUTODJ.md](AUTODJ.md).
6. **El canal de AlbumWall.** Tercera fuente del mixer, sus reproductores internos, las cuatro transiciones, cuadrar golpes, Drop y Normalizar. Ver [AUTODJ.md](AUTODJ.md).
7. **El panel de AlbumWall.** Pestaña "AlbumWall" en la biblioteca: formulario con tramos, gráfica, lista del plan, Fijar, Otra, Quitar, Recuperar y correcciones de BPM/tono. Fuentes: biblioteca (las pistas sin BPM se analizan y se suman solas), Audius e Internet Archive por estilo. La tira queda con Play/Pausa, Saltar, Drop y Normalizar; Play sin sesión usa los últimos valores del formulario. Ver [AUTODJ.md](AUTODJ.md).
8. **Take Over y Back to AlbumWall.** Botones "Tomar el control" y "Volver a AlbumWall" en la tira, con teclado y MIDI. Ver [AUTODJ.md](AUTODJ.md).
9. **Beatport**, cuando haya acuerdo de partner.
10. **Release** con la identidad propia de FluidoDJ en la Store.

**Estado al 21/12/2026.** Las etapas 1 a 8 y la 10 están hechas (PR #1 a #12). La primera versión publicada fue la 1.0.1
(02/12/2026); la última, la 1.9.0 (21/12/2026), en GitHub, ideapixel.com.ar, Polar y la Store. La etapa 9 espera el acuerdo de partner con Beatport: el código está preparado y apagado
(PR #27, [BEATPORT.md](BEATPORT.md)).

## Después del plan

Lo que se sumó después de las etapas, cada cosa con su PR:

| Tema | PR |
|---|---|
| Manual en inglés y español, con botón Manual | #13 |
| Ícono nuevo (disco blanco y negro) | #14 |
| Columna Carpeta, Ctrl+A, análisis de género junto con BPM/Key | #15, #17 |
| Controladores: 9 mapeos incorporados y sampler; después motor nuevo (scratch, 14 bits, LEDs) y unos 150 modelos MIDI y HID | #16, #28, #30, #31, #35, #36 |
| Género con CLAP; más familias y detección que aprende de la Colección; género a mano | #18, #41 |
| Atajos .lnk en las carpetas de música | #22 |
| Nunca cargar sobre una bandeja que suena | #23 |
| Drop de AlbumWall cae en el primer drop de la pista siguiente | #24 |
| Aviso de por qué no carga un tema y reparación de archivos dañados | #25 |
| Quitar temas de la Colección | #26 |
| Prueba de 140 horas de reproducción | #29 |
| Ruta del tema en la bandeja, exportar la colección (Traktor, Rekordbox) | #32 |
| Grilla de beats anclada en el tiempo 1 | #33 |
| AlbumWall por las bandejas A/B (#34), revertido en 1.6.0: vuelve a su canal propio | #34, #37 |
| Librería como Traktor Pro: árbol, playlists, columnas, modo Browser | #38 |
| Fuente Playlist de AlbumWall, con filtro de estilos | #39, #42 |
| Tamaño de letra de la librería | #40 |
| Analizar grillas y analizar lo que falta desde el árbol | #43 |
| Dos unidades de efectos compartidas (FX 1 / FX 2) | #44 |
| Género: umbral de confianza 0,80 y la Colección aprende de seis tramos de cada tema | #46, #48 |
