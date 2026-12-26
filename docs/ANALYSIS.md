# Análisis de BPM, tonalidad y grilla

Etapa 2 del plan (01/12/2026). FluidoDJ tiene un solo analizador en C++
(`src/analysis/TrackAnalyzer.cpp`), armado con lo que mejor anduvo de los tres que había:
el de BatidoMix, el de AlbumWall-DJ (TypeScript) y el de bpm-key-tagger (Python, librosa).

## Banco de pruebas

`tests/bench` genera canciones sintéticas con BPM y tonalidad conocidos y mide cuánto
acierta el analizador. Hay 108 temas: 9 estilos (house, techno, trance, drum & bass, hip-hop
con swing, reggaetón, dubstep, disco y ambient sin batería), las 24 tonalidades, cuatro
progresiones de acordes por modo, tempos enteros y con decimales, desafinaciones de hasta
±12 cents, y una estructura real (intro solo de batería, tema, break sin batería, tema).
Desde el 12/12/2026 cada tema arranca en el tiempo 1, 2, 3 o 4 del compás, después de hasta
1,5 s de silencio, como pasa con temas reales; `truth.csv` trae una quinta columna,
`downbeat`, con el segundo en que cae un tiempo 1.

```
FluidoDJAnalysisBench generate <carpeta> 108     # escribe los WAV y truth.csv
FluidoDJAnalysisBench score <carpeta>/truth.csv  # analiza y muestra el resultado
FluidoDJAnalysisBench score truth.csv otros.csv  # puntúa los resultados de otro programa
FluidoDJAnalysisBench score truth.csv --genre    # con el estilo como género del tema
```

Para medir con temas propios: un `truth.csv` con las columnas `file,bpm,key,style` (rutas
absolutas o relativas al CSV, la tonalidad en cualquier notación: `Am`, `8A`, `A minor`) y
`score` sobre ese archivo.

Las medidas:

- **BPM ±0,01 / ±0,1**: tempo correcto con esa tolerancia (para sincronizar hace falta
  precisión: 0,1 BPM de error son 2 compases de desfase cada 5 minutos a 128 BPM).
- **BPM 4 %**: la medida habitual de los papers (MIREX "Accuracy 1").
- **x2/x3**: acepta el doble, la mitad o el triple ("Accuracy 2").
- **Tonalidad exacta** y **MIREX**: 1 punto la tonalidad exacta, 0,5 a una quinta, 0,3 la
  relativa, 0,2 la paralela.
- **Grilla (beats)**: las líneas de beat caen a menos de 10 ms de los golpes reales (con el
  tempo correcto: con otro tempo la grilla se corre igual).
- **Grilla (tiempo 1)**: además, el ancla cae en el tiempo 1 del compás, como en Traktor.

## Resultados (108 temas sintéticos)

| Analizador | BPM ±0,01 | BPM ±0,1 | BPM 4 % | x2/x3 | Tonalidad exacta | MIREX | Grilla (beats) | Grilla (tiempo 1) |
|---|---|---|---|---|---|---|---|---|
| **FluidoDJ** | **92,7 %** | **93,8 %** | 93,8 % | 100 % | **60,2 %** | **71,3 %** | **93,8 %** | **93,8 %** |
| FluidoDJ con el género del tema (`--genre`) | 99,0 % | 100 % | 100 % | 100 % | 60,2 % | 71,3 % | 100 % | 100 % |
| FluidoDJ antes de la grilla por compás (11/12/2026) | 92,7 % | 93,8 % | 93,8 % | 100 % | 60,2 % | 71,3 % | 78,1 % | 16,7 % |
| BatidoMix (antes) | — | 62,5 % | 93,8 % | 100 % | 49,1 % | 56,2 % | — | — |
| AlbumWall-DJ (sin rango por estilo) | — | 61,5 % | 61,5 % | 95,8 % | 53,7 % | 59,6 % | — | — |
| bpm-key-tagger (BPM sin redondear) | — | 71,9 % | 71,9 % | 87,5 % | 31,5 % | 47,2 % | — | — |
| bpm-key-tagger (BPM entero, como lo graba) | — | 53,1 % | 71,9 % | 87,5 % | 31,5 % | 47,2 % | — | — |

Las filas de los otros programas son del banco anterior (temas que arrancaban en el tiempo 1).
Con el banco nuevo FluidoDJ pasó de 91,7 % a 92,7 % en BPM ±0,01 y de 71,0 % a 71,3 % en MIREX
solo porque cambiaron los archivos. Todos los temas con el tempo correcto tienen la grilla y el
tiempo 1 bien; los que fallan son hip-hop leído al doble sin género.

Tarda unos 0,85 s por tema en una CPU de la nube (todo el tema, no solo 90 segundos); la
grilla por compás suma unos 0,1 s.

## Qué cambió

**BPM.** Se mantiene el método de BatidoMix (flujo espectral medido en cada tempo candidato
y sus armónicos, rango 70–180 BPM), que fue el que mejor eligió la octava. Se quitó el
último paso, que corregía el tempo midiendo cómo se corre la fase del pulso entre la
primera y la segunda mitad del tema: cuando el bajo o la batería cambian entre secciones,
o hay un break, la fase salta y la corrección empeoraba el tempo (62,5 % dentro de 0,1 BPM).
Ahora el tempo exacto sale del pico de periodicidad sobre todo el tema, con interpolación
entre pasos de 0,005 BPM: 93,8 % dentro de 0,1 BPM y 91,7 % dentro de 0,01. La grilla
(primer golpe) se sigue calculando con los bombos, como antes.

**Tonalidad.** Dos cambios, probados por separado sobre el banco:

1. Cada frecuencia cuenta según qué tan cerca está de una nota (1 en la nota, 0 a un cuarto
   de tono), como hacía AlbumWall-DJ, en vez de asignarla entera a la nota más cercana.
2. Perfiles de Temperley (corpus Kostka-Payne) en lugar de los de Krumhansl-Kessler.

Juntos llevan la tonalidad exacta de 49 % a 60 %. Probé también estimar la afinación,
pesar más el bajo, comprimir la magnitud (raíz o logaritmo), cambiar el rango de
frecuencias, contar acordes y favorecer el modo menor: ninguno mejoró el resultado.

El analizador ahora también da una **confianza** de la tonalidad (0 a 1, cuánto le gana a
la segunda), para usarla más adelante.

**Grilla (12/12/2026).** La grilla es como la de Traktor: un tempo fijo y un ancla en el
tiempo 1 de un compás (`firstBeat`, el primer tiempo 1, entre 0 y un compás desde el comienzo).
Tres pasos:

1. *Dónde cae el beat*: como antes, el bombo (la parte más fuerte de los graves, plegada sobre
   cada beat). Dos correcciones nuevas con la envolvente de ataques de toda la banda: si casi
   ningún ataque cae ahí (un bajo más largo que el bombo engañó a los graves, pasaba en disco)
   se toma el punto con más ataques dentro de un cuarto de beat; y si los graves suenan casi
   igual medio beat después (drum & bass: bombo en el 1 y en el "y" del 3) se queda con la
   mitad que tiene más ataques, porque los redoblantes caen en el beat. Drum & bass pasó de
   0 % a 100 %, disco de 75 % a 100 %.
2. *Cuál de cada cuatro beats es el tiempo 1*: se mide beat por beat el cambio de armonía
   (los acordes cambian en el 1), los saltos de energía (las secciones empiezan en el 1) y
   dónde no está el contratiempo (redoblantes y palmas en el 2 y el 4). Gana la posición del
   compás que más los junta.
3. Si las etiquetas traen un BPM muy distinto del detectado (mitad, doble o puesto a mano),
   se respeta ese BPM y la grilla se arma con él.

## Tempo variable (26/12/2026)

Un tema puede tener varios tempos: la grilla es entonces una lista de marcadores
(`library/TempoMap.h`), cada uno en un beat, con el tempo hasta el siguiente. Entre dos
marcadores siempre hay una cantidad entera de beats. Un tema de tempo fijo sigue con un BPM y su
primer tiempo 1.

Cómo se detecta (`TrackAnalyzer::detectTempoMap`):

1. *Curva de tempo.* La periodicidad de los ataques en ventanas de 10 s, una por segundo, entre
   23 % más lento y 30 % más rápido que el BPM del tema, y el camino más probable entre ellas
   (Viterbi): los cambios chicos cuestan poco, un salto necesita varias ventanas de acuerdo.
2. *Beats.* Programación dinámica (Ellis, 2007) con el largo de beat que da esa curva.
3. *¿Es variable?* Los beats se suavizan con sus 8 vecinos de cada lado (queda el tempo, no cómo
   cae cada golpe) y se comparan con la mejor recta. Si se alejan menos de 30 ms, si los golpes
   están muy dispersos (más de 20 ms) o si no son claros, la grilla queda fija.
   También queda fija si un solo tempo explica el tema de punta a punta: al menos el 62 % de los
   ataques cae a 15 ms de un cuarto de beat de ese tempo, al menos el 66 % de los beats claros va
   a ese tempo (±0,3 %) y no hay un tramo claro y largo a otro. En los cortes y donde cambia la
   batería, el seguidor de beats se corre medio beat o un cuarto y lo recupera con una ráfaga de
   otro tempo que no está en la música; por eso se compara por cuartos de beat.
4. *Marcadores.* Los menos posibles para seguir a los beats con 10 ms de tolerancia.
5. *Beat y tiempo 1.* Los mismos pasos que la grilla fija, plegando el audio sobre la grilla
   encontrada.

`FluidoDJAnalysisBench variable [por tipo]` lo mide con temas sintéticos, 12 por tipo:

| Temas | Reciben grilla variable | Beats a menos de 25 ms | Tiempo 1 |
|---|---|---|---|
| Fijos | 0 de 12 | | |
| Fijos, tocados a mano (golpes corridos hasta 12 ms) | 0 de 12 | | |
| Se corren 1 % | 12 de 12 | 85,8 % | 10 de 12 |
| Se corren 3 % | 12 de 12 | 92,4 % | 11 de 12 |
| Se corren 6 % | 12 de 12 | 98,8 % | 12 de 12 |
| Cambian 8 % de golpe | 12 de 12 | 98,2 % | 12 de 12 |
| Cambian 20 % de golpe | 12 de 12 | 98,5 % | 10 de 12 |

Los que bajan el promedio son reggaetones leídos a 3/2 del tempo, un error del BPM que ya
existía. De los 108 temas del banco de tempo fijo, ninguno recibe una grilla variable y los
resultados de la tabla de arriba no cambian. `FluidoDJAnalysisBench inspect <carpeta>` muestra el
tempo y la grilla de cada archivo de una carpeta, para mirar temas reales.

Con 69 grabaciones reales de netlabels (Creative Commons, archive.org: electrónica, rock, hip hop,
ska, folk y otros), la regla de un solo tempo bajó las grillas variables de 50 a 21. Los 29 temas
que pasaron a fija quedaron en un BPM entero, salvo uno en 128,57, lo que indica que eran parejos.
Los umbrales se eligieron mirando estos mismos temas, y no hay grillas hechas a mano para
compararlos. Entre los 21 que siguen variables hay al menos dos que parecen parejos (metal con
batería programada, a 110 BPM).

En el archivo, los marcadores van en `FLUIDODJ_TEMPOMAP` (`grilla|segundos:tempo:beat;...`), al
lado de `FLUIDODJ_BEATGRID`, que lleva el promedio. En la biblioteca, en la columna `tempo_map`
(versión 6).

## Límites conocidos

- **Cambios de tempo de más de 30 %** (o a la mitad o el doble) no se detectan: hay que poner los
  marcadores a mano en la pestaña GRID.

- **Tiempo 1 en música real.** El banco tiene acordes que cambian en cada compás y secciones
  de 8 compases, así que el tiempo 1 es fácil de ver. En temas reales sin cambios de acorde
  (techno minimal, por ejemplo) puede caer en otro tiempo: se corrige con **Compás acá** en la
  pestaña GRID.

- **Relativa mayor/menor.** De los 43 temas que no acierta, 39 son la relativa: en
  progresiones de menor natural (por ejemplo i–VI–III–VII) da la mayor relativa. Las dos
  tienen el mismo número en la rueda Camelot, así que para mezclar en armonía el número es
  correcto en el 96 % de los temas.
- **Hip-hop al doble.** Sin género, 5 de 12 temas de hip-hop (86–96 BPM) salen al doble.
  Desde la etapa 3, si el tema tiene género, el rango típico del estilo lo corrige: con
  género, 100 % dentro de 0,1 BPM (ver [GENRE.md](GENRE.md); `score ... --genre`).
- **Solo audio sintético.** La red de la nube no deja bajar audio real (bases como
  GiantSteps), así que no hay medición con música real todavía. Se puede hacer con temas
  propios y un `truth.csv` (ver arriba).

## Frases (26/12/2026)

`src/analysis/PhraseAnalyzer.cpp`. Mide compás por compás, sobre la grilla del tema, el nivel de
doce bandas de frecuencia; corta donde el sonido cambia (programación dinámica: los tramos más
parejos con la menor cantidad de cortes, y con preferencia por tramos de 8 compases); y le pone
nombre a cada tramo según los graves y cuánto del arreglo suena, siempre comparado con el propio
tema:

- **Break**: faltan los graves. **Subida** (build): el final de un break que crece, 16 compases
  como mucho, justo antes de un drop.
- **Drop**: los graves vuelven completos, al volumen más alto del tema, después de un tramo sin
  ellos. Cuando el bombo entra por primera vez después de la intro es groove, salvo que haya una
  subida. Los tramos que siguen a más de 32 compases del drop son groove.
- **Groove**: hay ritmo y no es nada de lo anterior. **Intro** y **outro**: lo que suena antes y
  después del arreglo completo.

No se distingue estrofa de estribillo. `FluidoDJAnalysisBench phrases <carpeta>` muestra los
tramos y las medidas de cada tema. No hay todavía una medición contra temas etiquetados: los
umbrales se eligieron mirando 15 temas electrónicos de netlabels (Creative Commons) y una prueba
automática controla un tema sintético con las seis frases.

## Voces (26/12/2026)

`src/analysis/VocalDetector.cpp`. Spleeter (Deezer, MIT) separa voz y acompañamiento; acá solo se
usa qué parte de cada momento es voz, entre 150 Hz y 6 kHz. Cuenta como voz cuando llega a -16 dB
de lo que suena y a -14 dB de los momentos fuertes del tema, por mayoría en un segundo.

Medido con el corpus de Jamendo (Ramona 2008, 93 canciones Creative Commons etiquetadas):

| Canciones | Tiempo bien | Precisión | Cobertura |
|---|---|---|---|
| Prueba (16) | 85,3 % | 91,8 % | 75,4 % |
| Validación (16, con las que se eligieron los umbrales) | 80,4 % | 87,8 % | 70,7 % |

Son casi todas canciones, no música de baile. Un umbral más bajo de volumen (-18 dB) acierta
parecido (85,7 % en la prueba) y encuentra más voces, pero en temas electrónicos marca más sintetizadores
como voz, así que se eligió el más estricto. Tarda unos 5 segundos por tema en un núcleo de la
nube. `FluidoDJAnalysisBench vocals <carpeta> [etiquetas]` repite la medición; los modelos se
bajan con `tools/vocals/fetch_models.py`. En Linux hace falta `-DFLUIDODJ_CLAP=ON`.

**Dónde se guardan.** En la biblioteca y en el archivo, en campos propios: `FLUIDODJ_PHRASES`
(`1;0.000:intro;30.720:drop`, o `1e;...` si se corrigió a mano) y `FLUIDODJ_VOCALS`
(`1;12.30-20.15`; `1` solo si es instrumental). Los tiempos van en segundos, así que no dependen del
formato de la grilla. Se calculan al final de cada análisis, después de guardar BPM, tonalidad y
grilla, y se interrumpen si se carga un tema en una bandeja.

## Cuándo se analiza y qué se escribe

| Cuándo | Qué hace |
|---|---|
| Se carga un tema en una bandeja (sin grilla todavía) | Analiza en segundo plano. Si es un archivo local, escribe en las etiquetas el BPM, la tonalidad y la grilla que les falten. Los temas de streaming solo lo muestran en la bandeja |
| "Analizar todos los temas sin BPM/Key/Género/Grilla/Frases/Voces" | Completa solo lo que falta. Incluye los temas que ya tienen BPM y tonalidad pero no género o grilla (a esos se les busca el género o se decodifican para la grilla) |
| "Analizar una carpeta y sus subcarpetas..." | Recorre la carpeta y completa solo lo que falta; los archivos que ya tienen BPM, tonalidad y grilla se saltean sin decodificarlos. No hace falta que la carpeta esté en la biblioteca |
| "Analizar las grillas de todos los temas" (21/12/2026) | Los temas que muestra la lista (Colección, playlist, carpeta del Explorador o Historial; buscando, solo los resultados) que no tienen grilla. Calcula solo la grilla, al BPM que ya tiene el tema; BPM, tonalidad y género no se tocan (`AnalysisQueue::Mode::gridOnly`) |
| "Analizar BPM/Key/Género/Grilla/Frases/Voces de los temas sin esos datos" en el árbol (21/12/2026) | En carpetas del Explorador (reemplaza a "Analizar esta carpeta y sus subcarpetas"), playlists y carpetas de playlists, con subcarpetas y playlists de adentro. Completa solo lo que falta; el número es cuántos temas de la Colección tienen algo pendiente (los archivos fuera de la Colección se analizan igual) |
| "Analizar BPM/Key/Género" sobre temas elegidos | Es el pedido explícito: reemplaza BPM, tonalidad, género y grilla. Si no encuentra género, deja el que tenía |
| Se corrige una frase con clic derecho en la forma de onda | Se guarda en la biblioteca y en las etiquetas del archivo; ningún análisis la vuelve a cambiar |
| Se corrige la grilla con Beat acá / Compás acá | Se guarda en la biblioteca y en las etiquetas del archivo |

Un BPM de las etiquetas que difiere más de 0,5 del analizado (mitad, doble, o puesto a mano
en otro programa) se respeta, y la grilla se arma con ese BPM.

**Dónde se guarda la grilla.** En la biblioteca y en el archivo, en un campo propio,
`FLUIDODJ_BEATGRID`, con el tempo exacto y el primer tiempo 1 en segundos (`127.9850;0.123456`):
TXXX en ID3v2 (MP3, WAV, AIFF), comentario Vorbis en FLAC y OGG, átomo libre en M4A. Al leer
el archivo se usa mientras la etiqueta BPM siga siendo la misma; si otro programa cambió el
BPM, la grilla se ignora y se vuelve a analizar. Una grilla que la biblioteca ya tenía (por
ejemplo importada de Traktor) se escribe en el archivo sin decodificarlo.

Las grillas guardadas antes del 12/12/2026 estaban ancladas en cualquier beat, no en el
tiempo 1: la biblioteca las olvida una vez (salvo las importadas de Traktor o Rekordbox) y
se vuelven a calcular al cargar el tema o al analizar.
