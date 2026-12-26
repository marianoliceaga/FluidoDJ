---
title: Manual de FluidoDJ
subtitle: Windows · diciembre de 2026
lang: es
---

# Bienvenido

FluidoDJ es un programa de DJ para fiestas. Tiene dos bandejas para mezclar a mano y
**AlbumWall**, un auto-DJ que arma una sesión con tu música y la mezcla solo, para que la
música siga aunque no haya nadie en la computadora. Podés tomar el control en cualquier
momento sin cortar, y devolverle la mezcla a AlbumWall cuando termines.

Este manual tiene dos partes:

- **Inicio rápido**: para el anfitrión de la fiesta que quiere música sonando en cinco minutos.
- **Referencia**: cada parte del programa en detalle, para DJs que quieren conocerlo todo.

![La ventana de FluidoDJ](manual/images/es-main.jpg)

# Parte 1 · Inicio rápido

## 1. Instalar y abrir

Instalá FluidoDJ desde Microsoft Store o con el instalador de ideapixel.com.ar, y abrilo. La
primera vez empieza una **prueba de 140 horas de música** con todo habilitado (ver
[Prueba y licencia](#prueba-y-licencia)).

## 2. Elegir por dónde sale el sonido

Hacé clic en **Preferencias** (arriba a la derecha, o `Ctrl + ,`) y abrí la pestaña **Audio**.

- **Salida Master**: los parlantes o el equipo de sonido.
- **Salida de auriculares (Cue)**: opcional, para escuchar un tema antes de que lo escuche la
  pista. Dejala en *Ninguna* si tenés una sola salida.

Apretá **Probar** para escuchar un tono. Cerrá la ventana.

## 3. Agregar tu música

Hacé clic en **Agregar carpeta de música...** en la librería (abajo de la ventana), o andá a
**Preferencias > Librería**, y elegí la carpeta donde tenés la música. FluidoDJ la escanea con
sus subcarpetas. Lee archivos MP3, WAV, AIFF y FLAC.

## 4. Dejar que toque AlbumWall

1. En la barra lateral de la librería, hacé clic en **AlbumWall**.
2. En **Estilos**, escribí o elegí los estilos que querés (por ejemplo *house, disco*), o
   dejalo vacío para cualquier estilo.
3. En **Duración**, escribí cuántos minutos dura la fiesta, o marcá **Sin fin**.
4. Elegí la **Curva** de tempo: *Subiendo* para calentar, *Estable*, *Bajando* para cerrar, o
   *En ondas*.
5. Apretá **Generar sesión** y después **Play** en la tira de AlbumWall del mixer.

Listo: AlbumWall elige los temas, empareja su tempo y su tonalidad, y los mezcla. Los temas
que todavía no tienen BPM se analizan de fondo y se suman a la sesión apenas están listos.

> **Consejo.** ¿No tenés música propia? Marcá **Audius** o **Internet Archive** en
> **Fuentes**: AlbumWall busca en internet temas libres de tus estilos.
>
> **Consejo.** ¿Querés solo los temas de una playlist? Clic derecho en ella en el árbol >
> **Reproducir con AlbumWall** (ver [Tocar desde playlists](#tocar-desde-playlists)).

## 5. Tomar la mezcla a mano (opcional)

Apretá **Tomar el control** en la tira de AlbumWall. El tema que suena pasa a una bandeja
libre, en el mismo punto y sin corte, y ahora mezclás vos con las dos bandejas. Cuando
termines, apretá **Volver a AlbumWall**: toma el tema que estás tocando y sigue desde ahí.

## 6. Grabar la noche (opcional)

Apretá **REC** arriba (o `Ctrl + R`) para grabar todo lo que sale por el master. Apretalo otra
vez para parar. Las grabaciones van a *Música\FluidoDJ*, salvo que elijas otra en
**Preferencias > General**.

# Parte 2 · Referencia

## La ventana

De arriba hacia abajo:

| Zona | Qué tiene |
|---|---|
| Barra superior | Estado del dispositivo de audio, medidor del master, **Q** (quantize), **REC**, **LEARN** (MIDI), **Librería** (modo Browser), **Preferencias**, estado de la prueba o licencia, **Acerca de**, **Manual** |
| Formas de onda | Las formas de onda de las dos bandejas, una sobre otra, coloreadas por frecuencia (graves rojo/naranja, medios verde, agudos azul) |
| Bandejas y mixer | Bandeja A (izquierda, azul), el mixer (centro) y la bandeja B (derecha, naranja) |
| Librería | Árbol (Colección, Playlists, Explorador, Historial, AlbumWall, Streaming) y la lista de temas |

**Foco.** Una bandeja por vez tiene el foco del teclado (se ilumina su borde). Teclas como
Espacio o Q/W actúan sobre esa bandeja. Hacé clic en una bandeja o apretá `Tab` para cambiar.

**Modo Browser.** Apretá **Librería** o `F5` para tener una librería grande con bandejas chicas
(título, BPM, Key, CUE, PLAY, SYNC, MASTER, KEY, Cargar y la forma de onda del tema) y sin mixer,
como el layout Browser de Traktor. Cómodo para preparar un set. Apretalo de nuevo para volver.

La ventana se adapta a pantallas chicas (hasta 1366×768): en una notebook, las filas de
hotcues y loop de cada bandeja pasan a ser pestañas.

## Bandejas

![Una bandeja](manual/images/es-deck.jpg)

### Cargar un tema

- Arrastrá un archivo desde la librería o desde el Explorador de Windows a una bandeja.
- O elegí un tema en la librería y apretá `Enter` (se carga en la bandeja con foco).
- O clic derecho en un tema > **Cargar en bandeja A / B**.
- O el botón **Cargar** de la bandeja.

Una bandeja que está sonando nunca recibe otro tema: pausala primero. La línea de estado de la
librería te avisa cuando no se pudo cargar.

Si un archivo está dañado o su codificación no está soportada, la línea de estado te lo dice y
FluidoDJ repara una copia en segundo plano mientras seguís mezclando: *Reparado: ... Ya lo podés
cargar.* La copia queda en `%APPDATA%\FluidoDJ\Reparados` y tu archivo original nunca se toca;
al cargar el original suena la copia. Un archivo sin audio para rescatar no se puede reparar.

La bandeja muestra título, artista, BPM, tonalidad (Key) y tiempo. Hacé clic en el tiempo para
alternar entre transcurrido y restante. Clic derecho en el nombre del tema muestra dónde está el
archivo, con **Copiar ruta** y **Mostrar en la carpeta** (en un tema de streaming, **Copiar
enlace**).

### Transporte

| Control | Tecla | Qué hace |
|---|---|---|
| Play / Pausa | `Espacio` | Arranca o pausa la bandeja |
| Cue | `C` | Parada: marca el punto de cue. Sonando: vuelve al punto de cue y para. Mantenelo apretado para escuchar desde el cue |

### Tempo

- El **fader de tempo** cambia la velocidad. Doble clic lo vuelve a 0 %.
- `Q` / `W` bajan / suben el tempo (con `Shift`, en pasos más finos).
- El rango de tempo pasa por ±8 %, ±16 % y ±50 % (botón debajo del fader).
- El **nudge** (`E` / `R`) frena o acelera la bandeja un momento para alinear los beats a mano.

### Formas de onda

- La forma de onda grande se desplaza con la música. **Arrastrala** mientras suena para hacer
  nudge; **arrastrala** con la bandeja parada para scratchear y buscar un punto. La rueda del
  mouse hace zoom (también `Ctrl + =` / `Ctrl + -`).
- La vista general (todo el tema, en la bandeja) muestra lo que ya sonó. Clic o arrastrar ahí
  salta a ese punto.
- La franja de color de abajo muestra las **frases** del tema: **Intro**, **Groove** (con ritmo,
  sin ser el pico), **Subida**, **Drop**, **Break** y **Outro**. La línea rosa de arriba muestra
  dónde hay **voces**, cantadas o habladas.
- **Clic derecho en una frase** para corregirla: cambiarle el nombre, hacer que empiece en el
  cabezal (en el beat más cercano) o borrarla. Lo que corregís se guarda y ningún análisis lo
  vuelve a cambiar.
- Las dos se detectan solas y pueden equivocarse. Las frases salen mejor en la música electrónica,
  y un sintetizador puede aparecer como voz. Se ocultan en *Preferencias > General*.

### Sync y Master

- **SYNC** (`S`) iguala el tempo de la bandeja con la bandeja Master y alinea los beats;
  mientras está activo, los beats se mantienen alineados.
- **MASTER** (`T`) hace de esta bandeja la referencia de tempo. FluidoDJ también la elige solo:
  la bandeja que suena sola.
- El **medidor de fase** sobre la forma de onda muestra cuánto se separan los beats de la Master
  (verde = alineados), aun sin Sync.
- Si hacés nudge o scratch con Sync activo, al soltar se conserva el nuevo desfase; apretá SYNC
  de nuevo para alinear exacto.

### Tonalidad (Key)

- **Key Lock** (`K`, botón del candado): el tempo no cambia el tono.
- **Key − / +** (`[` / `]`): transpone el tema un semitono.
- **Key Sync** (`'`, o clic en el chip de Key): transpone lo mínimo para que la Key combine con
  la otra bandeja.
- La notación (Camelot, Open Key o musical) se elige en **Preferencias > General**.

### Hotcues

Ocho hotcues por bandeja, que se guardan con el tema.

- Clic en un pad vacío (o `1`–`8`) lo guarda; clic en uno guardado salta ahí.
- Clic derecho (o `Shift + 1`–`8`) lo borra.

### Loops y beatjump

| Control | Tecla | Qué hace |
|---|---|---|
| Loop | `L` | Activa o desactiva un loop del tamaño que se ve |
| ½ / ×2 | `,` / `.` | Loop a la mitad o al doble |
| Entrada / salida de loop | `I` / `O` | Marca un loop a mano |
| Beatjump | `←` / `→` | Salta atrás o adelante el tamaño del loop |

Con **Q** (quantize, en la barra superior, activado de fábrica) los hotcues y loops se ajustan a
la grilla de beats y los saltos conservan la fase, así no se pierde el Sync.

### Grilla de beats

La grilla se ve sobre la onda de la bandeja: una línea fina en cada beat y una más marcada en
el tiempo 1 de cada compás. Se guarda en la biblioteca y en las etiquetas del archivo.

La mayoría de los temas tiene un tempo fijo. Cuando el tempo varía (un baterista en vivo, un
cambio de BPM), el análisis lo detecta y la grilla lleva varios **marcadores**, cada uno con su
tempo. La biblioteca muestra el promedio con "~" (por ejemplo, `~118.2`) y la bandeja el BPM del
momento. Sync, loops, beatjump, quantize y los efectos siguen esa grilla: si varía el master,
la otra bandeja lo acompaña, y si varía el que sigue, se acelera o frena para quedar con el
master. Ante la duda, el análisis deja la grilla fija.

La pestaña **GRID** sirve para corregirla: hacé sonar el tema y apretá **Beat acá** sobre un
golpe para correr las líneas de beat ahí (el tiempo 1 queda en el mismo compás), o **Compás
acá** sobre el tiempo 1 de un compás para marcarlo. Los dos se pueden asignar a una tecla o a
un control MIDI. En un tema de tempo variable corrigen solo el tramo donde estás.

- **Agregar marcador** (**+▼** en ventanas angostas): pone un marcador en la posición actual. El tempo de antes cambia para
  que un beat caiga justo ahí.
- **Borrar marcador** (**−▼**): saca el más cercano. Los marcadores se ven como banderitas sobre la onda.
- **Grilla fija** (**Fija**): vuelve a un solo tempo, el promedio, alineado donde está el tema.

### Efectos

Dos unidades de efectos, **FX 1** y **FX 2**, están en una fila arriba del mixer. Cada una
tiene su botón de activar, el efecto, Dry/Wet y parámetro. Cada canal (bandeja A, bandeja B
y AlbumWall) tiene botones **1** y **2** al lado de su CUE: encendido, el canal pasa por esa
unidad. Un canal en las dos pasa por el FX 1 y después por el FX 2. La bandeja A arranca en
el FX 1 y la B en el FX 2; AlbumWall no arranca en ninguna.

Las unidades van después de los faders (las colas del delay y la reverb siguen sonando
cuando bajás el fader o sacás el canal de la unidad). Delay, Gater y Beatmasher siguen el
tempo del master de sync; si no hay, el del canal de la unidad que suena (el más fuerte si
suenan varios). La letra al lado de cada unidad (A, B o AW) muestra qué tempo sigue. Tomar
el control y Volver a AlbumWall llevan la asignación de FX junto con el tema.

| Efecto | Parámetro |
|---|---|
| Delay | División sincronizada al BPM (de 1/8 a 2 beats) |
| Eco | Realimentación (repeticiones que se oscurecen) |
| Reverb | Tamaño |
| Beatmasher | Largo del fragmento que se repite (de 1 a 1/8 de beat) |
| Gater | Ritmo del corte sobre la grilla (de 1/2 a 1/16 de beat) |
| Echo Out | Largo de la repetición (de 1/4 a 2 beats) |
| Wash Out | Cuánto tarda en hundirse (de 4 a 32 beats) |
| Freno | Cuánto tarda en frenar (de 1/2 a 4 beats) |
| Roll Up | Cuánto dura la aceleración (de 2 a 16 beats) |
| Riser | Cuánto dura la subida (de 4 a 32 beats) |

Los últimos cinco son para pasar de un tema a otro. Elegí uno (eso apaga la unidad) y
encendé la unidad cuando quieras que pase:

- **Echo Out** corta el tema y deja repitiéndose lo último que sonó, cada vez más oscuro y
  más bajo, durante 8 beats. Dry/Wet es el nivel de las repeticiones.
- **Wash Out** saca los graves y hunde el tema en una reverb larga. Dry/Wet es el nivel de
  la reverb.
- **Freno** frena el tema hasta pararlo, como un vinilo cuando apagás la bandeja. Dry/Wet no
  hace nada.
- **Roll Up** repite 1 beat, después 1/2, 1/4 y 1/8, y sigue con el último hasta que lo
  apagues. El tema vuelve en el punto por donde iría.
- **Riser** suma un ruido que sube encima de la música y corta en su último beat. Dry/Wet es
  su nivel.

Roll Up y Riser arrancan en el próximo beat; los otros, en el acto. Cuando terminan Echo Out,
Wash Out o Freno, todos los canales de esa unidad quedan **en pausa** y la unidad se apaga;
tocá Play para seguir. Si apagás la unidad antes del final, el tema vuelve en el punto por
donde iría. AlbumWall no usa estos efectos en sus propias transiciones.

Teclas (manejan el FX 1 cuando la bandeja A tiene el foco y el FX 2 cuando lo tiene la B):
`F` activar/desactivar, `G` cambiar efecto, `A` / `D` Dry/Wet, `Y` / `U` parámetro. Doble
clic en un control lo restablece.

## Mixer

![El mixer con la tira de AlbumWall](manual/images/es-mixer.jpg)

### Canales A y B

Cada canal tiene **Gain**, tres bandas de EQ (**Agudos**, **Medios**, **Graves**) con un botón
**Kill** cada una (`B` / `N` / `M` cortan graves, medios y agudos de la bandeja con foco), un
**Filtro** (a la izquierda pasa-bajos, a la derecha pasa-altos), el botón de **cue de
auriculares** (`H`), el fader de **volumen** y un medidor de nivel.

### Crossfader y master

- **Crossfader**: `Z` / `X` lo mueven a la izquierda / derecha, `V` lo centra.
- **Master**: el nivel general de salida.
- **Mezcla Cue** y **Auriculares**: qué escuchás en los auriculares (del cue al master) y a qué
  volumen. Funcionan solo con una salida de auriculares elegida en Preferencias > Audio.
- Teclas de volumen: `F1` / `F2` canal A, `F3` / `F4` canal B.

### La tira de AlbumWall

AlbumWall es un tercer canal del mixer, con su propio **Gain**, EQ, **Filtro**, cue, fader y
medidor, y además:

| Botón | Qué hace |
|---|---|
| **Play / Pausa** | Toca la sesión de AlbumWall. Si todavía no hay, arma una con los últimos valores de la pestaña AlbumWall |
| **Saltar** | Mezcla ya a la pista siguiente |
| **Drop** | Un drop en el próximo golpe: subida, un golpe de silencio y después la pista siguiente (*Drop a la pista siguiente*, que cae en el primer drop de esa pista: el primer bombo lleno después de su primera subida) o la misma otra vez (*Drop de esta pista otra vez*) |
| **Normalizar** | Nivela todos los temas al mismo volumen y mantiene los picos debajo de −3 dB |
| **A / – / B** | De qué lado del crossfader está AlbumWall. Sin lado, va directo al master |
| **Tomar el control** | Ver [Tomar el control y Volver a AlbumWall](#tomar-el-control-y-volver-a-albumwall) |
| **Volver a AlbumWall** | Ídem |

## Librería

![La librería](manual/images/es-library.jpg)

### El árbol

El lado izquierdo de la librería es un árbol, como en Traktor. Hacé clic en las flechas para
abrir o cerrar carpetas; la ventana recuerda cuáles quedaron abiertas.

| Nodo | Qué muestra |
|---|---|
| **Colección** | Todos los temas de tus carpetas de música (y de colecciones importadas) |
| **Playlists** | Tus playlists, en carpetas |
| **Explorador** | Tu disco: las carpetas de música, la carpeta Música y cada unidad. Una carpeta muestra los archivos de audio que tiene (no los de sus subcarpetas) |
| **Historial** | Los temas tocados en cada sesión (una por cada vez que abrís el programa; si lo volvés a abrir antes de una hora, sigue la misma). *Sesión actual* es la de ahora |
| **AlbumWall** | El formulario y la sesión del auto-DJ (ver [AlbumWall](#albumwall)) |
| **Streaming** | *Audius* e *Internet Archive*: tendencias y búsqueda. *Beatport* llega próximamente |

### La lista de temas

- Columnas, por defecto: Título, Artista, Álbum, Género, BPM, Key, Duración y Última
  reproducción. **Clic derecho en el encabezado** para mostrar u ocultar columnas (ahí están
  también Carpeta y Nombre de archivo) o **Volver a las columnas por defecto**. Arrastrá un
  encabezado para mover la columna y su borde para cambiarle el ancho. Clic en un encabezado
  ordena. FluidoDJ recuerda todo.
- El tamaño de letra del árbol y de las listas (Chico, Mediano o Grande) se elige en
  **Preferencias > General**.
- La primera columna marca los temas que ya sonaron en esta sesión (✓) y los que están en una
  bandeja (**A** o **B**, con el color de la bandeja).
- **Buscar** (`Ctrl + F`) busca en el nodo elegido en el árbol: toda la Colección, una playlist
  o una carpeta del Explorador. La lista a su izquierda elige dónde buscar: **Todos**
  (artista, título, álbum, género, nombre de archivo y los nombres de las carpetas que contienen
  al archivo), o solo Título, Artista, Álbum, Género, BPM, Key o Carpeta. Para BPM escribí `128`
  (de 128.0 a 128.9) o un rango como `120-125`; la Key en cualquier notación (`8A`, `1m`, `Am`).
- **Sólo compatibles**: muestra sólo los temas cuya Key combina con la bandeja con foco (mezcla
  armónica).
- `↑` / `↓` recorren la lista, `Enter` carga en la bandeja con foco.
- `Ctrl + A` selecciona todos los temas que muestra la lista (mientras buscás, solo los
  resultados), por ejemplo para analizarlos todos juntos. `Ctrl` + clic y `Shift` + clic
  seleccionan varios.
- Clic derecho en un tema: **Analizar BPM/Key/Género**, **Analizar todos los temas sin
  BPM/Key/Género/Grilla/Frases/Voces**, **Analizar las grillas de todos los temas**, **Buscar tempo variable**, **Analizar una carpeta y
  sus subcarpetas...**, **Cancelar análisis**, **Poner género**, **Cargar en bandeja A / B**, **Agregar a playlist**,
  **Mostrar en el Explorador** y **Quitar de la Colección** (en una playlist: **Quitar de la
  playlist**).
- **Buscar tempo variable** revisa los temas elegidos, también los que ya tienen grilla: a los que
  no mantienen el tempo les pone la grilla con marcadores y el BPM promedio. Los demás quedan como
  estaban. Sirve para los temas analizados antes de que existiera esta función.
- **Analizar las grillas de todos los temas** busca la grilla de cada tema que muestra la lista
  (mientras buscás, solo los resultados) y no la tiene. Escribe solo la grilla: BPM, Key y género
  quedan como están, y un tema con BPM recibe la grilla a ese BPM. Los temas con grilla se saltean.
- Clic derecho en una playlist, una carpeta de playlists (o **Playlists**) o una carpeta del
  Explorador: **Analizar BPM/Key/Género/Grilla/Frases/Voces de los temas sin esos datos**. Cada tema de adentro
  (con sus subcarpetas, o las playlists de la carpeta) al que le falte alguno recibe solo lo que le
  falta. El número dice cuántos temas de la Colección tienen algo pendiente.

### Playlists

- Clic derecho en **Playlists** o en una carpeta: **Nueva playlist...** y **Nueva carpeta...**;
  clic derecho en una playlist o carpeta: **Renombrar...** y **Borrar...** (los temas siguen en la
  Colección; los archivos nunca se tocan).
- Para agregar temas, arrastralos desde la lista sobre una playlist del árbol (van todos los
  seleccionados), o clic derecho > **Agregar a playlist**. Un tema está una sola vez en cada
  playlist. Los temas que todavía no están en la Colección (desde el Explorador) se agregan a ella.
- Arrastrá una playlist o carpeta sobre otra carpeta (o sobre **Playlists**) para moverla.
- En una playlist, la columna **#** es su orden. Mientras la lista está ordenada por **#**,
  arrastrá temas hacia arriba o abajo para reordenarlos. `Supr` saca los temas seleccionados de
  la playlist (sin preguntar; la Colección los conserva).
- **Importar playlists (M3U, Traktor NML)...** (clic derecho en Playlists o en una carpeta) lee
  archivos M3U / M3U8 y las playlists de un *collection.nml* de Traktor (con sus carpetas; se
  saltean las listas _LOOPS y _RECORDINGS de Traktor). Sus temas se suman a la Colección, con el
  BPM, la Key y la grilla que conoce el NML.
- **Exportar como M3U...** y **Exportar como Traktor NML...** (clic derecho en una playlist o
  carpeta) las guardan para otros programas. El NML lleva también BPM, Key, grilla y hotcues.
- **Reproducir con AlbumWall** (clic derecho en una playlist o carpeta) hace que AlbumWall toque
  desde ella (ver [Tocar desde playlists](#tocar-desde-playlists)).

### Teclado y controladores en el árbol

`Shift + ↑` / `Shift + ↓` recorren el árbol y muestran lo que elegís; `Shift + →` abre una
carpeta (o entra en ella) y `Shift + ←` la cierra (o sube a la carpeta que la contiene). En la
**DDJ-200**, SHIFT + el jog izquierdo recorre el árbol, SHIFT + PLAY de la bandeja izquierda
abre o cierra la carpeta, SHIFT + el jog derecho recorre los temas, y SHIFT + CUE carga el tema
elegido en esa bandeja. Cualquier controlador puede
usar estas acciones con MIDI Learn.

### Quitar temas de la Colección

Seleccioná uno o más temas y clic derecho > **Quitar de la Colección** (o apretá `Supr`).
FluidoDJ pregunta antes. Los archivos quedan en el disco; solo la Colección se olvida de ellos,
junto con sus hotcues. Los temas quitados no vuelven al re-escanear las carpetas ni al importar
una colección, y AlbumWall deja de planificarlos (si uno está sonando, termina normalmente).
**Preferencias > Librería > Restaurar temas quitados** los devuelve a todos.

### Carpetas de música

**Preferencias > Librería** muestra las carpetas que escanea FluidoDJ (con sus subcarpetas).
**Agregar carpeta...**, **Quitar** y **Re-escanear** las administran. Los archivos nuevos
aparecen al re-escanear o al abrir el programa. También se siguen los accesos directos (*.lnk*)
y los enlaces que haya dentro de una carpeta de música: un acceso directo a una carpeta de otro
disco suma esa carpeta y sus subcarpetas.

### Importar desde otros programas de DJ y exportar a ellos

**Preferencias > Librería > Importar...** lee una colección exportada de iTunes
(*Library.xml*), Traktor (*collection.nml*) o Rekordbox (*Archivo > Exportar colección en
formato xml*). Agrega los temas y completa BPM, Key y grilla solo donde FluidoDJ todavía no los
conoce. No se importan hotcues; las playlists se importan desde el árbol (ver
[Playlists](#playlists)).

**Preferencias > Librería > Exportar...** guarda toda la Colección como un *collection.nml* de
Traktor o un XML de Rekordbox, con BPM, Key, grilla y hotcues, para llevar tu análisis a esos
programas.
Un XML de Rekordbox lleva también los marcadores de los temas de tempo variable; el NML de
Traktor lleva el BPM promedio.

### Análisis: BPM, Key, género y grilla

FluidoDJ detecta el BPM, la grilla de beats (con el tiempo 1 del compás) y la tonalidad de
cada tema, y **los escribe en las etiquetas del archivo** para que otros programas también los aprovechen. Un tema se analiza al
cargarlo en una bandeja, cuando AlbumWall lo necesita, o cuando lo pedís desde el menú del clic
derecho. Mientras trabaja, la línea de estado debajo de la lista muestra el avance en amarillo
(*Analizando BPM/Key/Género... 12 / 300*). Si un archivo es de sólo lectura, la librería avisa
cuántos no se pudieron etiquetar.

- **Analizar todos los temas sin BPM/Key/Género/Grilla/Frases/Voces** también toma los temas que ya
  tienen BPM y Key pero les falta otro de esos datos (se agrega solo lo que falta; el BPM de las etiquetas se
  respeta aunque sea la mitad o el doble, y la grilla se arma con ese BPM).
- **Analizar BPM/Key/Género** sobre los temas que elegís vuelve a buscar su género y
  **reemplaza** el del archivo. Si no encuentra nada, queda el que tenía. Sirve para corregir
  géneros equivocados.

El **género** sale, en este orden, de:

1. La etiqueta de género del propio archivo (solo se reemplaza cuando analizás el tema a mano,
   ver arriba).
2. El servicio de streaming, para temas de Audius o Internet Archive.
3. **Discogs**, si está activado *Buscar en internet los géneros que faltan (Discogs)* en
   Preferencias > General. Solo se envían el artista y el título. Cuando un género viene de
   Discogs, la librería muestra *Data provided by Discogs* debajo de la lista.
4. El detector de género **sin conexión** de FluidoDJ, que escucha el tema. Lo que adivina se
   escribe en el archivo. Cuando no está seguro, la librería lo marca en gris y con "?" (por
   ejemplo *House?*), para que sepas cuáles revisar.

**El detector aprende de tu Colección.** Los temas cuyo género vino en el archivo o que pusiste a
mano le sirven de ejemplo: mientras el análisis está quieto, FluidoDJ escucha algunos (unos
segundos cada uno) y aprende cómo suenan tus géneros. Cuantos más temas con género tengas, mejor
adivina el resto. Lo que adivina él mismo y los géneros de Discogs nunca cuentan como ejemplo.

**Poner el género a mano.** Elegí uno o más temas, clic derecho > **Poner género** y elegí una
familia y uno de sus estilos, u **Otro género...** para escribirlo. Se escribe en los archivos y
el detector aprende de él.

Los géneros se agrupan en **familias**, que AlbumWall usa para elegir temas que combinen: House,
Minimal, Disco y afines, Techno, Trance, Breakbeats, Electro, UK Bass y Club, Drum & Bass, Hard
Dance, EDM y Crossover, Latino y urbano, Afro y global, Hip-hop y R&B, Pop, Rock, Punk, Emo y
Post-punk, Metal, Synth y Dark Wave, Soul y Funk, Jazz y Blues, Folk y Country, Ambient y
Downtempo, IDM y Experimental, Cumbia y Cuarteto, Tropical y Caribe, Folklore y Tango, Regional
mexicano, Brasil, Reggae y Ska, Tango Electrónico y Otros.

### Historial

Cada tema que suena 30 segundos en el master queda anotado con su hora y su bandeja.
**Exportar texto** y **Exportar CSV** guardan la lista de una sesión, por ejemplo para informar
la música pasada.

## Streaming

**Audius** e **Internet Archive** son música libre en internet que podés tocar en las bandejas y
en AlbumWall. Hace falta conexión a internet.

- **Tendencias** muestra lo que está sonando ahora; la lista de **Género** la acota.
- **Buscar** encuentra un artista, un título o un género. **Más resultados** carga más.
- Cargá un tema como siempre: primero se descarga (*Descargando...*).
- Clic derecho > **Abrir en Audius / Internet Archive** abre su página.
- Cada tema muestra su licencia. La música de Audius está bajo la Audius Open Music License, y
  la de Internet Archive bajo licencias Creative Commons que permiten uso comercial.
- **Beatport** (próximamente) va a permitir tocar el catálogo de Beatport con una suscripción
  de Beatport.

## AlbumWall

![La pestaña AlbumWall](manual/images/es-albumwall.jpg)

AlbumWall es un auto-DJ por reglas: no usa inteligencia artificial. Describís la sesión en el
formulario; él elige las pistas, planifica una curva de tempo y mezcla cada pista con la
siguiente emparejando beats y tonalidades.

### El formulario

| Campo | Significado |
|---|---|
| **Estilos** | Los estilos a tocar, separados por comas (*house, techno*), o elegidos con *Agregar un estilo*. Vacío = cualquier estilo. Los temas sin género nunca quedan afuera |
| **Duración** | *Total*: minutos de la sesión (hasta 12 horas). *Por tramos*: la sesión dura lo que suman sus tramos |
| **Sin fin** | No termina nunca: AlbumWall planifica lo que sigue sobre la marcha |
| **BPM** | El rango general de tempo (mínimo y máximo), o vacío |
| **Curva** | Cómo se mueve el tempo en la sesión: *Subiendo*, *Estable*, *Bajando*, *En ondas* |
| **Fuentes** | **Librería** (tu colección), **Audius**, **Internet Archive**, o **Playlist** (ver abajo) |

**Por tramos.** Armá la sesión por partes con **Agregar tramo**. Cada tramo tiene sus minutos,
su tempo y, si querés, sus propios estilos:

- un tempo: `124`
- una rampa: `124>128` (va de 124 a 128 BPM)
- un rango: `120-124`

**AVANZADO**

| Campo | Significado |
|---|---|
| **Crossfade (s)** | Cuánto dura cada transición (hasta 30 segundos) |
| **Tolerancia (%)** | Cuánto puede alejarse de la curva el tempo de una pista |
| **Mitad y doble tempo** | Una pista a la mitad o al doble del tempo cuenta como dentro de la curva (una de 64 BPM entra en una curva de 128) |
| **Recorte máx. (s)** | Lo máximo que se puede cortar del final de una pista para que un tramo termine a tiempo (0 nunca corta; hasta 3 minutos) |
| **Semilla** | La misma semilla y el mismo formulario dan la misma sesión. Vacía = una nueva cada vez |

Apretá **Generar sesión** para planificarla. Si no alcanzan las pistas, AlbumWall afloja las
reglas de a poco (más tolerancia de tempo, mitad y doble tempo, estilos vecinos, artistas que
se repiten antes) y lo avisa debajo del gráfico.

Mientras suena una sesión, el botón pasa a ser **Aplicar desde la pista actual**: cambiá el
formulario y el resto de la sesión se vuelve a planificar desde la pista que suena.

### Tocar desde playlists

Marcá **Playlist** en **Fuentes** y apretá **Elegir playlists...** para tildar una o más
playlists (una carpeta tildada trae todas las playlists que tiene). O clic derecho en una
playlist o carpeta del árbol > **Reproducir con AlbumWall**: queda elegida y AlbumWall arranca (si
ya suena una sesión, se aplica desde la pista que suena).

- **Playlist** reemplaza a las otras fuentes: Librería, Audius e Internet Archive se apagan.
- AlbumWall igual pone los temas en su propio orden (curva de tempo, tonalidad), no en el de la
  playlist.
- Los **Estilos** filtran la playlist (vacío = toda), y también los estilos de cada tramo. Los
  temas sin género nunca quedan afuera.
- Cuando la playlist se termina, o ningún tema suyo encaja en la curva, siguen temas de la
  Colección de los estilos elegidos. **Volver a AlbumWall** también prefiere temas de la playlist.
- Los temas de la playlist que no están en la Colección quedan afuera; los avisos dicen cuántos, y
  cuántos no encajan en la curva de BPM (dejá **BPM** vacío para seguir el tempo propio de la
  playlist).

### El gráfico

La curva de tempo (la franja es la tolerancia) con un punto por pista. Las pistas fijadas
tienen un aro, y una línea marca por dónde va la sesión. **Clic en un punto** toca desde esa
pista.

### El plan

| Columna | Significado |
|---|---|
| Pista | Artista y título, y de dónde viene (Librería, Audius, Archive) |
| Inicio | Cuándo empieza en la sesión |
| BPM, Key | Los de la pista, y de dónde sale el BPM (*tags*, el análisis o *a mano*) |
| Objetivo | El tempo que pide la curva en ese momento |
| Δ % | Cuánto se aleja el tempo de la pista del objetivo |
| Tramo | A qué tramo pertenece |
| Transición | Para la pista actual y la siguiente: *Fundido*, *Corte*, *Mezcla de una frase*, *Cambio de bajos* o *Drop* |

Botones de cada fila (también en el menú del clic derecho):

- **Fijar / Soltar**: una pista fijada queda en su lugar cuando se vuelve a planificar el resto.
- **Otra**: una pista parecida en su lugar.
- **Quitar**: la pista no vuelve en esta sesión. **Recuperar quitadas** lo deshace.
- Clic en el BPM para poner el **BPM y tono a mano** (queda para la sesión, y en la librería
  para tus temas).
- Doble clic en una fila toca desde esa pista.

### Cómo mezcla AlbumWall

Para cada par de pistas elige la transición según lo que sabe de sus beats: **cambio de bajos**
(entran los graves de la nueva mientras salen los de la anterior), **mezcla de una frase**,
**corte** sobre el golpe, o **fundido** cuando una pista no tiene un beat claro. Arranca la
siguiente sobre el beat, la mantiene en tiempo y lleva cada pista de vuelta a su propio tempo
unos segundos después de la transición. Con **Normalizar** activado, todas suenan igual de
fuerte.

Las pistas de Audius e Internet Archive se descargan un poco antes de su turno a una carpeta
temporal, y se borran después de sonar.

## Tomar el control y Volver a AlbumWall

**Tomar el control** (disponible mientras AlbumWall toca una sola pista, no durante una
transición):

- La pista pasa a la bandeja que no suena (si las dos están libres, a la que tiene foco) en la
  misma posición y tempo, con Key Lock activado, y con el EQ, el filtro y el nivel de la tira de
  AlbumWall.
- Si el crossfader tapara esa bandeja, se mueve a su lado.
- AlbumWall se detiene pero guarda su plan y su reloj. La tira dice *Estás mezclando a mano*.

![Después de Tomar el control: la pista suena en una bandeja y la tira dice *Estás mezclando a mano*](manual/images/es-takeover.jpg)

Ahora mezclás como siempre con las dos bandejas.

**Volver a AlbumWall** (disponible mientras suena una bandeja y AlbumWall no):

- AlbumWall toma el tema que suena (si suenan las dos: la Master del Sync, o la que se escucha
  más fuerte) en el mismo punto, sin corte. La bandeja se detiene y se vacía.
- Elige una pista siguiente que encaje (tempo cercano, Key compatible, misma familia de
  estilos) y la mezcla al final del tema. **Saltar** lo hace ya.
- Los temas que tocaste a mano no se repiten, y después la sesión vuelve de a poco a su curva.

Los dos también son acciones de teclado y MIDI (sin tecla de fábrica; asignale una en
**Preferencias > Teclado**), igual que **AlbumWall: tomar el control / volver**, una sola acción
que hace lo que corresponda. En la mayoría de los controladores es **SHIFT + LOAD** (ver
[Controladores MIDI](#controladores-midi)). Apretar **Play** en la tira de AlbumWall mientras mezclás a mano
hace lo mismo que Volver a AlbumWall.

## Grabación

**REC** (`Ctrl + R`) graba la salida Master en un archivo con la fecha y la hora en el nombre.
El botón muestra el tiempo transcurrido, y su globo de ayuda el archivo. En
**Preferencias > General** elegís el **Formato de grabación** (WAV 24 bits o MP3 320 kbps) y la
**Carpeta de grabaciones**.

## Sampler

Ocho sonidos cortos que suenan sobre la mezcla (después de las bandejas y AlbumWall, antes del
nivel Master), para la clásica bocina en el drop. Cada lugar trae un sonido incorporado hecho por
el programa: **Bocina**, **Sirena**, **Láser**, **Subida**, **Impacto**, **Aplauso**, **Bombo** y
**Redoble**.

- Se tocan con los pads en modo **SAMPLER** del controlador, o con las acciones *Sampler 1* a
  *Sampler 8* (sin tecla de fábrica; asignales teclas en Preferencias > Teclado).
![Preferencias > Sampler](manual/images/es-sampler.jpg)

- En **Preferencias > Sampler**, **Play** te deja escuchar cada sonido, **Elegir archivo...** pone un sonido tuyo en un lugar (un
  archivo de audio de hasta 30 segundos), **Sonido incorporado** vuelve al del programa, y
  **Nivel del sampler** ajusta el volumen.

## Atajos de teclado

Todas las teclas se pueden cambiar en **Preferencias > Teclado**: clic en **Cambiar** al lado de
una acción y apretá la nueva tecla (`Esc` cancela), o **Quitar** para sacarla.
**Restaurar predeterminados** vuelve a estas. **Exportar...** e **Importar...** guardan y cargan
tus atajos en un archivo.

### Bandeja con foco

| Tecla | Acción |
|---|---|
| `Espacio` | Play / Pausa |
| `C` | Cue |
| `Q` / `W` | Bajar / subir tempo (`Shift` = fino) |
| `E` / `R` | Nudge atrás / adelante |
| `S` | Sync activar/desactivar |
| `T` | Hacer Master |
| `K` | Key Lock activar/desactivar |
| `[` / `]` | Bajar / subir Key un semitono |
| `'` | Key Sync |
| `1`–`8` | Hotcues (`Shift` + número borra) |
| `L` | Loop activar/desactivar |
| `,` / `.` | Loop a la mitad / al doble |
| `I` / `O` | Entrada / salida de loop |
| `←` / `→` | Beatjump atrás / adelante |
| `B` / `N` / `M` | Kill graves / medios / agudos |
| `H` | Cue auriculares |
| `F` | FX activar/desactivar |
| `G` | Cambiar efecto |
| `A` / `D` | FX Dry/Wet − / + |
| `Y` / `U` | FX parámetro − / + |

### Globales

| Tecla | Acción |
|---|---|
| `Tab` | Cambiar bandeja con foco |
| `Z` / `X` / `V` | Crossfader a la izquierda / derecha / centro |
| `F1` / `F2` | Bajar / subir volumen A |
| `F3` / `F4` | Bajar / subir volumen B |
| `↑` / `↓` | Librería: tema anterior / siguiente |
| `Shift + ↑` / `Shift + ↓` | Árbol de la librería: elemento anterior / siguiente |
| `Shift + →` / `Shift + ←` | Árbol de la librería: abrir / cerrar carpeta |
| `Enter` | Cargar tema seleccionado |
| `Ctrl + F` | Buscar en la librería |
| `Ctrl + A` | Seleccionar todos los temas de la lista |
| `Supr` | Quitar los temas seleccionados de la Colección (pregunta antes) o de la playlist que se ve |
| `F5` | Modo Browser |
| `Ctrl + R` | Grabar activar/desactivar |
| `Ctrl + =` / `Ctrl + -` | Acercar / alejar las formas de onda |
| `Ctrl + ,` | Preferencias |
| (ninguna) | AlbumWall: tomar el control, Volver a AlbumWall, tomar el control / volver |
| (ninguna) | Sampler 1–8 |

Las teclas de fábrica son las de un teclado en inglés (US); en otro idioma de teclado, algunas
de signos (`[`, `]`, `'`) quedan en otro lugar.

## Controladores MIDI

FluidoDJ funciona con cualquier controlador MIDI de DJ. Conectalo por USB, antes o después de
abrir el programa: aparece en unos segundos.

### Controladores que funcionan solos

Unos 150 controladores tienen un **mapeo incorporado**: los conectás y funcionan, sin configurar
nada. Entre ellos:

| Marca | Modelos |
|---|---|
| Pioneer DJ / AlphaTheta | DDJ-RB, DDJ-400, DDJ-FLX4, DDJ-200, DDJ-FLX2, DDJ-SB, DDJ-SB2, DDJ-SB3, DDJ-SX, CDJ-350 / 850 / 2000 (modos MIDI y HID) |
| Hercules | DJControl Inpulse 200 MK3 / 300 / 500, Starlight, Jogvision, Compact, MIX, AIR, Instinct, MP3, DJ Console (Mk1, Mk2, Mk4, RMX, RMX 2, 4-Mx), P32 DJ |
| Numark | Mixtrack Go, Party Mix II, Mixtrack (Pro, 3, Platinum, Platinum FX, Pro FX), DJ2Go, DJ2GO2 Touch, NS4FX, NS6II, NS7, Mixstream Pro, N4 |
| Native Instruments | Traktor Kontrol F1, S2 (Mk1, MK2, MK3), S3, S4 (MK2, MK3), X1 (MK1, MK2), Z1, MX2 |
| Denon DJ | MC3000, MC4000, MC6000MK2, MC7000, DN-SC2000, DN-HS5500 |
| Reloop, Vestax, Behringer | Terminal Mix, Mixage, Beatmix MK2, Jockey 3; VCI-100 / 300 / 400, Typhoon; CMD Micro, CMD STUDIO 2a / 4a, BCD2000 / 3000 |
| Otros | Roland DJ-505, Korg KAOSS DJ, Allen & Heath Xone:K1 / K2 / K3, Novation Launchpad, MIDI Fighter, Stanton, Gemini, American Audio, Ion, MixVibes... |

La lista completa está en la documentación de la app (*docs/CONTROLLERS.md*). Los controladores
Traktor de Native Instruments, las CDJ de Pioneer en modo HID y algunos otros son dispositivos
**HID**, no MIDI: FluidoDJ los abre solo, y aparecen como *HID: modelo* en Preferencias >
Controladores, con MIDI Learn y luces igual que los demás.

Los mapeos incorporados se hicieron con los mensajes MIDI que publica cada marca y todavía no se
probaron todos en cada controlador. Si un control hace otra cosa, corregilo con MIDI Learn (más
abajo); lo que aprendés reemplaza solo ese control.

La misma distribución en todos, hasta donde sus controles lo permiten:

| Control | Qué hace |
|---|---|
| PLAY, CUE, SYNC | Play/pausa, cue, sync. SHIFT + SYNC: hacer Master (donde está libre) |
| Fader de tempo | Tempo, con toma suave (se mueve cuando el fader pasa por el valor actual) |
| Jog wheel | Sonando: nudge (acelera o frena la bandeja mientras lo girás). En pausa: busca. Tocando la parte de arriba en modo vinilo: scratch. VINYL (si el controlador lo tiene) prende y apaga el modo vinilo |
| Fader del canal, TRIM, EQ, FILTER | El canal del mixer de la bandeja |
| Crossfader, MASTER, nivel y mezcla de HEADPHONES, CUE | La sección Master |
| Perilla del navegador, apretarla | Moverse por la lista de temas, agrandar la librería |
| LOAD | Cargar el tema elegido en esa bandeja |
| **SHIFT + LOAD** | **AlbumWall: tomar el control / volver** |
| LOOP IN / OUT, RELOOP/EXIT, 4 BEAT | Entrada de loop, salida de loop, loop activar/desactivar |
| CUE/LOOP CALL ◀ ▶ | Beatjump atrás / adelante |
| Botones y perillas de FX | Lado izquierdo FX 1, lado derecho FX 2: activar/desactivar, cambiar efecto, parámetro, Dry/Wet |

Los pads, según el modo:

| Modo de pads | Pads |
|---|---|
| HOT CUE | Hotcues 1–8 (1–4 en controladores de cuatro pads). SHIFT + pad borra |
| BEAT LOOP / LOOP / ROLL (SLICER en el DDJ-RB) | 1 loop activar/desactivar, 2 a la mitad, 3 al doble, 4 entrada de loop, 5 salida, 7 beatjump atrás, 8 adelante |
| BEAT JUMP | Beatjump atrás y adelante |
| PAD FX / FX | FX activar/desactivar, cambiar efecto, parámetro, Dry/Wet |
| SAMPLER | Los sonidos 1–8 del [Sampler](#sampler) (en controladores de cuatro pads, la bandeja A toca 1–4 y la B 5–8) |

Notas por modelo:

- **DDJ-RB**: SHIFT + botón de modo de pads da BEAT JUMP. FX1 y FX2 manejan el FX 1 y el FX 2.
- **DDJ-400 / DDJ-FLX4**: BEAT FX maneja el FX 1, y la llave CH SELECT le asigna la bandeja 1, la 2 o las dos.
- **DDJ-200**: no tiene navegador, LOAD, trim ni perilla Master. SHIFT + los jogs recorren la
  librería (ver [Teclado y controladores en el árbol](#teclado-y-controladores-en-el-árbol)) y
  SHIFT + CUE carga el tema elegido en esa bandeja. Los pads son hotcues; SHIFT + pad toca el
  sampler.
- **DDJ-FLX2**: no tiene navegador ni LOAD. Modos de pads con SHIFT + BEAT SYNC y un pad.
  **SMART FADER** es AlbumWall: tomar el control / volver.
- **Inpulse 200 MK3**: **ASSIST./PREP.** es AlbumWall: tomar el control / volver. SHIFT + HIGH:
  gain.
- **Starlight**: no tiene navegador ni LOAD. SHIFT + FILTER: FX Dry/Wet; SHIFT + BASS: parámetro
  del FX.
- **Mixtrack Go**: MODE pasa los pads por hotcue, loop, FX y sampler.
- **Party Mix II**: CUE, LOOP, SAMPLER y EFFECT eligen el modo de los pads.
- El **DDJ-200**, el **Starlight** y el **Party Mix II** no tienen un botón libre para AlbumWall:
  usá los botones del programa o una tecla.

![Preferencias > Controladores](manual/images/es-controllers.jpg)

**Preferencias > Controladores** muestra los controladores conectados, activa o apaga un mapeo
incorporado, y **Volver al mapeo incorporado** olvida lo aprendido en ese controlador.

### MIDI Learn

1. Apretá **LEARN** en la barra superior.
2. Hacé clic en un control de la pantalla (perilla, fader o botón), o tocá su tecla.
3. Mové la perilla, el fader o el botón del controlador. La asignación aparece al lado del
   control.
4. Repetí con cada control. Clic derecho en un control borra su asignación.
5. Apretá **LEARN** otra vez para terminar.

Sirve para cualquier otro controlador, o para cambiar un control de uno con mapeo incorporado.

Se pueden asignar todas las acciones del teclado, todas las perillas y faders (EQ, filtro, gain,
volumen, crossfader, tempo, FX, Dry/Wet, master, mezcla cue, auriculares), y Tomar el control /
Volver a AlbumWall. Las perillas absolutas toman el valor suavemente (sin saltos) y los encoders
sin fin se detectan solos. Los botones con luz (Play, Cue, Sync, Master, Key Lock, hotcues,
loop, FX y kills) se encienden en el controlador. Las asignaciones se guardan solas.

## Preferencias

| Pestaña | Opciones |
|---|---|
| **Audio** | Tipo de dispositivo (ASIO, Windows Audio/WASAPI...), salida Master, salida de auriculares (Cue), frecuencia de muestreo, tamaño de buffer, panel de control del dispositivo, tono de prueba |
| **Teclado** | Atajos (ver arriba) |
| **Librería** | Carpetas de música, Re-escanear, Exportar e Importar una colección (Traktor, Rekordbox, iTunes), Restaurar temas quitados |
| **Controladores** | Controladores MIDI conectados, mapeos incorporados activados o no, volver al mapeo incorporado |
| **Sampler** | Los ocho sonidos del sampler y su nivel |
| **General** | Idioma (español, inglés o el del sistema), notación de Key, tamaño de letra de la librería (Chico, Mediano o Grande, el que viene por defecto), formato y carpeta de grabación, buscar en internet los géneros que faltan (Discogs), mostrar las frases y las voces en las formas de onda |

**Consejos de audio.** Usá ASIO si tu placa de sonido tiene driver: da la menor latencia. Con un
controlador de DJ que tiene placa propia, elegilo como dispositivo, con las salidas 1-2 como
master y 3-4 como auriculares. Si el sonido chisporrotea, subí el tamaño de buffer.

## Prueba y licencia

- Durante las primeras **140 horas de música** funciona todo. Solo cuenta el tiempo en que algo
  suena (decks, escucha con CUE, AlbumWall, sampler), una sola vez aunque suenen dos decks a la
  vez; el tiempo con todo en pausa no cuenta. La barra superior muestra las horas que quedan
  (minutos en la última hora) y aparece un aviso cuando quedan 10 horas y 1 hora.
- Cuando termina la prueba, el tema que está sonando llega al final pero no arranca nada nuevo.
  FluidoDJ sigue abriendo con tu librería y tu configuración, pero no reproduce hasta que lo
  compres.
- **Microsoft Store**: compralo desde la ventana de licencia (**Comprar en Microsoft Store**);
  la licencia queda en tu cuenta de Microsoft.
- **ideapixel.com.ar**: después de comprar te llega una clave de licencia por mail. Hacé clic en
  el estado de la prueba en la barra superior, pegá la clave en **Clave de licencia** y apretá
  **Activar** (necesita internet una vez). Para pasar una clave a otra computadora, escribí a
  soporte.

## Ayuda y soporte

- **Manual** (barra superior) abre este manual en el idioma del programa.
- **Acerca de** muestra la versión, el contrato de licencia, los avisos de terceros y un enlace
  **Escribir a soporte**.
- Política de privacidad: <https://sites.google.com/view/fluidodj-privacy-policy>

## Problemas frecuentes

| Problema | Qué hacer |
|---|---|
| No suena nada | Preferencias > Audio: revisá el dispositivo y la salida Master, apretá **Probar**. Revisá los faders del master y del canal, y el crossfader |
| Chisporroteos o cortes | Subí el tamaño de buffer; usá ASIO; cerrá otros programas pesados |
| Un tema no tiene BPM o los beats se corren | Clic derecho > **Analizar BPM/Key/Género**; corregí la grilla con **Beat acá** / **Compás acá** |
| Un tema tiene mal el género | Clic derecho > **Poner género**, o **Analizar BPM/Key/Género** para buscarlo de nuevo |
| "archivos no se pudieron etiquetar (¿sólo lectura?)" | Los archivos o la carpeta son de sólo lectura. FluidoDJ guarda el análisis en su librería igual |
| AlbumWall dice que no hay temas suficientes | Sumá estilos o fuentes, ampliá el rango de BPM o la tolerancia, marcá **Mitad y doble tempo** |
| Streaming dice *no se pudo conectar* | Revisá la conexión a internet; el servicio puede estar caído un rato |
| El controlador no hace nada | Mirá Preferencias > Controladores: tiene que aparecer. Si su mapeo incorporado está apagado, activalo; si no tiene, asigná sus controles con **LEARN** |
| Un botón del controlador hace otra cosa | Corregilo con **LEARN**: clic en el control de la pantalla y apretá el botón |
