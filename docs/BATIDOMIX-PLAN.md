# BatidoMix — Plan y decisiones

Software de mezcla para DJ con 2 bandejas, inspirado en el flujo de trabajo de Traktor Pro, controlable íntegramente con mouse + teclado.

## Versión cerrada: BatidoMix (10/11/2026)

BatidoMix es la versión paga y de código cerrado, separada de BatiFondo (que sigue pública y
AGPL). Las secciones siguientes, hasta "Etapas", son la historia de BatiFondo, de donde viene.

| Tema | Decisión |
|---|---|
| Lenguaje | Se queda en C++ / JUCE (se descartó reescribir en Rust: la licencia de JUCE resuelve lo mismo con mucho menos trabajo) |
| JUCE | Licencia JUCE 8 Starter (gratis hasta US$ 20.000/año de facturación); Indie (US$ 800 pago único) al superarlo |
| Repositorio | Privado, github.com/marianoliceaga/BatidoMix, carpeta D:\Projects\BatidoMix; parte del tag `restore-point-juce` |
| Nombre | La versión paga se llama BatidoMix; la libre sigue como BatiFondo |
| Mantenimiento | Se desarrolla en BatidoMix; lo que se quiera liberar se pasa después a BatiFondo |
| Key Lock / Key Shift | Signalsmith Stretch (MIT) en lugar de Rubber Band (GPL) |
| Grabación MP3 | LAME como DLL aparte (`libmp3lame.dll`, LGPL, reemplazable) |
| ASIO | Licencia propietaria de Steinberg: hay que firmar su acuerdo antes de publicar |
| Licencia | EULA propia ([EULA.md](../EULA.md)): titular Mariano Liceaga; una persona, todas sus PCs; uso personal y comercial |
| Soporte | support@ideapixel.com.ar |
| Datos de la app | `%APPDATA%\BatidoMix` y `Música\BatidoMix` (separados de BatiFondo) |

## Streaming (11/11/2026)

Pedido: buscar, explorar y cargar en los decks temas de servicios de streaming. Revisados los
términos de cada API para una app paga:

| Servicio | Estado |
|---|---|
| Audius | Se integra. API Terms + Open Music License permiten apps comerciales que reproducen música, sin costo. Condiciones: caché solo durante la sesión; crédito al artista, aviso de copyright, mención de la OML y link al tema; informar a los usuarios la política de privacidad y los API Terms de Audius. Audius puede cortar el acceso sin aviso |
| Jamendo | No: la API es gratis solo para uso no comercial; el uso comercial requiere licencia paga (licensing@jamendo.com) |
| hearthis.at | No: sin términos publicados; la API ya no da el audio completo (`stream_url` es una página, solo hay preview corto) |
| Beatport, TIDAL, SoundCloud, Apple Music | No por ahora: requieren acuerdo de partner DJ (Apple no lo permite). Se suman cuando haya acuerdo y credenciales |

| Tema | Decisión |
|---|---|
| Arquitectura | Proveedores enchufables (`StreamingProvider`) en un registro, para sumar otros servicios sin rehacer nada |
| Audius | `app_name=BatidoMix`, sin API key. Host elegido de la lista que da `https://api.audius.co`, con fallback. Trending (por género) y búsqueda. BPM y tonalidad de Audius ("E minor") convertidos a la rueda de la app |
| Carga en deck | Se baja el MP3 completo (servidores espejo como fallback) a un archivo temporal y se carga como un archivo local; el deck muestra el % de descarga. No suena antes de terminar de bajar |
| Caché | Carpeta temporal propia; cada archivo se borra al sacar el tema del deck, y la carpeta entera al cerrar la app y al abrirla (restos de un cierre forzado) |
| Análisis | BPM y tonalidad de Audius en la tabla; al cargar, el analizador local calcula la grilla (y BPM/tonalidad si faltan) |
| Interfaz | Grupo "Streaming" en la barra lateral de la biblioteca: "Audius · Trending" (con selector de género) y "Audius · Búsqueda". Misma tabla, buscador (con espera al tipear) y filtro de compatibles; carga con doble clic, Enter, arrastre o menú |
| Preview | Sin pre-escucha por ahora: se carga en un deck y se escucha con CUE |
| Historial | Los temas de streaming pasados quedan en el historial (artista, título, "Audius"), sin el audio |
| Hotcues y grilla | No se guardan para temas de streaming (el archivo es temporal) |
| Créditos | Pie de la tabla: "Música de Audius bajo la Open Music License · © de cada artista", con links a los términos y la privacidad de Audius; clic derecho → "Abrir en Audius" |
| Privacidad | PRIVACY.md reescrita (qué se envía a Audius); permiso `internetClient` en el MSIX; Audius en THIRD-PARTY-NOTICES |

### Más servicios (15/11/2026)

Pedido: sumar todos los servicios posibles, gratuitos y pagos, que permitan mezclar en vivo.
Resultado de la revisión:

| Servicio | Estado |
|---|---|
| Internet Archive | Se integra (decisión del 15/11). Solo ítems con licencia que permite uso comercial y adaptación: CC BY, CC BY-SA, CC0 y dominio público; nunca NC ni ND. Zona gris asumida: los términos del sitio hablan de uso para estudio e investigación |
| Beatport, Beatsource, TIDAL, Apple Music, Spotify, SoundCloud, Deezer, Amazon Music | Solo con contrato de partner DJ: no hay credenciales ni permiso sin él. La API pública de SoundCloud prohíbe el uso comercial y modificar el audio. Se preparan las solicitudes: [STREAMING-PARTNERS.md](STREAMING-PARTNERS.md). El código de cada uno se escribe al tener el acuerdo |
| Jamendo, hearthis.at | Requieren acuerdo: consultas redactadas en [STREAMING-PARTNERS.md](STREAMING-PARTNERS.md) |
| Openverse | Descartado: su música es la de Jamendo, servida desde los servidores de Jamendo |
| Servidores propios (Subsonic/Navidrome, Jellyfin), ccMixter | Ofrecidos y no elegidos por ahora |

| Tema | Decisión |
|---|---|
| Internet Archive: listas | "Trending" = lanzamientos de la colección `netlabels` más bajados en la semana, por género (subject); "Todos los géneros" = cualquiera de los géneros de la lista. Búsqueda en `netlabels` y `opensource_audio`, 12 lanzamientos por página |
| Internet Archive: temas | Cada lanzamiento se abre para listar sus temas (hasta 30 por lanzamiento, de 1 minuto o más). Se prefiere el MP3; si no hay, FLAC o WAV. No se usa Ogg (los decks no lo leen) |
| Internet Archive: BPM/tonalidad | El Archive no los da: los calcula el analizador local al cargar el tema |
| Licencia por tema | Columna "Licencia" en la tabla (solo para servicios con licencia por tema); el aviso al pie explica el filtro; clic derecho → "Abrir en Internet Archive" |
| CC BY-SA | Si se graba y publica un mix con temas BY-SA, la licencia pide compartirlo igual: es responsabilidad de quien publica |

## Linux y macOS (15/11/2026)

Pedido: una versión para Linux y otra para macOS. Solo de BatidoMix; BatiFondo no cambia.

| Tema | Decisión |
|---|---|
| Estado | Beta: no hay Mac ni PC con Linux para probar. Linux se prueba en WSL (Ubuntu 24.04) en la PC de desarrollo: interfaz, biblioteca y streaming, sin audio ni MIDI reales. macOS solo se compila y corre los tests en GitHub Actions |
| Linux: paquete | AppImage x86_64 (`BatidoMix-<v>-x86_64.AppImage`), compilado en Ubuntu 22.04 para que corra en distribuciones más viejas. Lleva adentro `libmp3lame.so`; el resto (X11, FreeType, Fontconfig, ALSA, libcurl) lo pone el sistema |
| Linux: audio | ALSA y JACK (JACK se carga solo si está instalado; sirve también con PipeWire) |
| Linux: red | JUCE usa libcurl (su implementación propia no hace HTTPS), solo en Linux |
| macOS: paquete | DMG para Apple Silicon (arm64, macOS 11 o posterior), `BatidoMix-<v>-macOS-arm64.dmg`. Sin firma de Apple (firma ad hoc): se abre con clic derecho → Abrir. Firmar y notarizar queda para cuando haya cuenta de Apple Developer (US$ 99/año) |
| macOS: audio | CoreAudio. No se pide permiso de micrófono (la app no abre entradas) |
| LAME | Sigue como biblioteca aparte y reemplazable: `libmp3lame.so` junto al ejecutable, `libmp3lame.dylib` en `Contents/Frameworks` |
| Datos de la app | Linux: `~/.config/BatidoMix`. macOS: `~/Library/Application Support/BatidoMix`. Grabaciones en `Música/BatidoMix` en los dos |
| Teclado | Mismos atajos que en Windows (con Ctrl, también en macOS) |
| Releases | El workflow de release sube también el AppImage y el DMG, con un apartado "beta, sin probar" en las notas. Si alguno falla, el release de Windows sale igual |
| CI | Los minutos de macOS cuentan x10 en un repositorio privado: solo se compila a mano (`Unix builds`, o el release) |
| Descartado por ahora | `.deb`, Flatpak, tar.gz, binario universal (Intel), Mac App Store |

## Decisiones tomadas (entrevista inicial)

| Tema | Decisión |
|---|---|
| Plataforma | Escritorio nativo, C++ / JUCE, build con CMake |
| Sistema operativo | Windows (Visual Studio 2026) |
| Licencia | Código abierto, AGPL-3.0 |
| Idiomas | Español + Inglés (extensible), cambiable en vivo |
| Interfaz | Disposición clásica Traktor (waveforms arriba, bandejas a los lados, mixer al centro, librería abajo), tema oscuro, A = azul, B = naranja |
| Teclado físico | Inglés (US) |
| Modelo de control | Bandeja con foco + teclas comunes; foco con Tab (alterna) o clic en la bandeja |
| Mixer por teclado | Teclas fijas globales (crossfader y volúmenes no dependen del foco) |
| Mouse | Arrastrar vertical en perillas/faders, doble clic = reset, arrastrar en waveform = scratch/nudge |
| Atajos | Totalmente reasignables con editor + perfiles importables/exportables |
| Librería por teclado | ↑↓ navegar, Enter carga en bandeja con foco, Ctrl+F buscar, drag & drop a bandeja |
| BPM / Key | Leer de etiquetas; si falta, analizar y ofrecer escribirlo en el archivo |
| Notación de Key | Configurable: Camelot / Open Key / Musical |
| Formatos | MP3, WAV, AIFF, FLAC (tags ID3 también en WAV/AIFF) |
| Audio | Placa de 4 salidas: Master + Auriculares (Cue). ASIO/WASAPI |
| Cues / Loops | 8 hotcues por pista, auto-loop 1/32–32 beats, loop In/Out, beatjump |
| Sync | Master deck/tempo, Sync On/Off por bandeja con Phase Sync |
| Key | Key Lock (botón por bandeja), Key Shift ±semitono, Key Sync |
| Mixer | Gain, EQ 3 bandas con Kill, Filtro, volumen, crossfader, Cue |
| FX | 1 unidad por bandeja (3 efectos en cadena o 1 avanzado) |
| Grabación | WAV o MP3 (elegible) |
| Extras | Beatgrid editable, importar iTunes XML / Traktor NML / Rekordbox XML, MIDI learn |
| Historial | Guarda las sesiones pasadas agrupadas por fecha, exporta a texto/CSV y marca en la librería los temas que ya sonaron en la sesión actual |
| Fuera de la v1 | Playlists/Crates |
| EQ / Filtro | Perillas sólo con el mouse; los Kills (B / N / M) sí tienen teclas |

## Detalles de audio (etapa 1)

| Tema | Decisión |
|---|---|
| Placa | Behringer UMC404HD (UMC ASIO Driver). Al primer arranque se prueba cada driver ASIO y se elige el que abra con 4 salidas |
| Ruteo | Master → salidas 1-2, Auriculares (Cue) → salidas 3-4; configurable en "Configuración de audio" |
| Pistas | Se decodifican completas en memoria (~20 MB por minuto) |
| EQ | Estilo Traktor Classic: 3 bandas Linkwitz-Riley (cruces 200 Hz y 2,5 kHz), −26 a +12 dB, Kill corta la banda completa |
| Filtro | Una perilla: izquierda pasa-bajos (20 kHz → 60 Hz), derecha pasa-altos (20 Hz → 8 kHz), resonancia fija |
| Gain | −12 a +12 dB |
| Crossfader | Curva de potencia constante (ajustable en Preferencias más adelante) |
| Cue | CDJ: en pausa fija el punto y pre-escucha mientras se mantiene; en Play vuelve al punto y frena |
| Auriculares | Cue pre-fader, perilla de mezcla Cue/Master y volumen de auriculares |

## Control (etapa 2)

| Tema | Decisión |
|---|---|
| Foco | Tab alterna, clic en la bandeja o su waveform la elige. Bandeja con foco: borde iluminado; la otra atenuada; su waveform de arriba marcada |
| Teclas mantenidas | Un toque = un paso chico; mantener = movimiento continuo que acelera (×1 → ×3 en 1,5 s) |
| Pasos | Tempo 0,1 % (Shift 0,01 %); crossfader 5 %; volumen 2 %; nudge con E/R ±3 % (Shift ±1 %) mientras se mantiene |
| Tempo | Fader vertical en el borde exterior de cada bandeja, arriba = más lento. Rango ±8 / ±16 / ±50 % con botón (y acción sin tecla por defecto) |
| Tiempo | Restante por defecto (−2:31.4); clic alterna a transcurrido en ambas; rojo en los últimos 30 s |
| Preferencias | Una ventana (botón o Ctrl + ,) con pestañas Audio, Teclado y General (idioma) |
| Atajos | Editor con "Cambiar" (presionar tecla, Esc cancela) y "Quitar"; una tecla por acción; si la tecla ya estaba en uso se quita de la otra; exportar/importar perfiles `.batikeys` |

## Librería (etapa 3)

### Decisiones

| Tema | Decisión |
|---|---|
| Origen | Carpetas elegidas por el usuario (con subcarpetas), en Preferencias → Librería; re-escaneo incremental al abrir la app y con un botón |
| Columnas | Artista, Título, BPM, Key (orden por clic en el encabezado) |
| Espacio | "Modo Librería": F5 o botón agranda la librería tapando bandejas y mixer; las waveforms de arriba siguen visibles; F5 vuelve |
| Notación de Key | Open Key (1m) por defecto; Camelot y Musical en Preferencias → General |
| Compatibles | Respecto de la bandeja con foco: misma Key, ±1 y relativa mayor/menor. Se resaltan, y un botón filtra sólo los compatibles |
| Búsqueda | Ctrl+F; filtra mientras se escribe en artista, título y nombre de archivo; varias palabras = todas deben estar; Esc limpia |
| Teclado | ↑↓ navegar, Enter carga en la bandeja con foco, arrastrar un tema a una bandeja también carga |
| Bandeja | Artista + Título (si faltan tags, el nombre del archivo), BPM efectivo (BPM × tempo) y Key con el color de la rueda Camelot |
| Historial | Panel lateral: "Colección" y debajo "Historial" con una entrada por sesión (fecha); al elegirla, lista de temas con hora |
| Sesión | Una por apertura de la app; si se reabre dentro de 1 hora continúa la anterior |
| Tocado | Cuenta cuando sonó en Play y audible en el Master (fader y crossfader abiertos) al menos 30 s; la pre-escucha no cuenta. Los ya tocados en la sesión actual se marcan en la colección |
| Exportar | Cada sesión se exporta a texto (tracklist) o CSV |

### Implementación

1. **Dependencias**: TagLib 2 (LGPL) y SQLite (dominio público) vía FetchContent.
2. **Base de datos** (`%APPDATA%\BatiFondo\library.db`): tablas `folders`, `tracks` (ruta, fecha de modificación, tamaño, artista, título, BPM, Key, duración), `sessions` y `plays`.
3. **Lectura de tags**: ID3v2 en MP3, WAV y AIFF; Vorbis comments en FLAC; BPM (`TBPM`/`BPM`) y Key (`TKEY`/`INITIALKEY`), entendiendo las notaciones Camelot, Open Key y musical.
4. **Escáner** en segundo plano: agrega, actualiza (por fecha de modificación) y quita temas sin trabar la interfaz.
5. **Modelo de Key**: 24 tonalidades, conversión entre notaciones, colores Camelot y reglas de compatibilidad.
6. **Panel de librería**: barra lateral (Colección / Historial), búsqueda, tabla ordenable, resaltado y filtro de compatibles, marca de tocados, arrastrar a bandeja.
7. **Modo Librería** (F5) y nuevas acciones de teclado (↑↓, Enter, Ctrl+F, F5) en el editor de atajos.
8. **Bandejas**: artista, título, BPM efectivo y Key coloreada.
9. **Historial**: detección de "tocado", sesiones, vista y exportación a texto y CSV.
10. **Preferencias**: pestaña Librería (carpetas, re-escanear) y notación de Key en General.
11. **Pruebas**: lectura de tags con archivos generados, conversión de Key y compatibilidad, base de datos, detección de "tocado" y sesiones.

El análisis de BPM y Key para los temas que no los traen en los tags queda para la etapa 4.

Notas de la implementación:
- Si un archivo de atajos guardado no tiene acciones nuevas (por ejemplo las de la librería), reciben su tecla por defecto salvo que ya esté en uso.
- Al activarse la ventana, el teclado vuelve a las bandejas (salvo que se esté escribiendo en la búsqueda).
- Teclas nuevas: ↑ / ↓ (librería), Enter (cargar en la bandeja con foco), Ctrl+F (buscar), F5 (modo librería). En la búsqueda: ↑↓ mueven la selección, Enter carga y Esc limpia.

## Análisis de BPM y Key (etapa 4, adelantada)

| Tema | Decisión |
|---|---|
| Acceso | Botón derecho sobre la lista: "Analizar BPM/Key" (uno o varios temas, Ctrl/Shift+clic), "Analizar todos los temas sin BPM/Key", "Cancelar análisis", "Cargar en bandeja A/B" |
| Guardado | Base de datos y etiquetas del archivo (TBPM / TKEY en notación musical, p. ej. "Am"); si el archivo no se puede escribir, queda sólo en la base y se avisa |
| Existentes | El análisis manual reemplaza los valores anteriores |
| BPM | Envolvente de ataques (flujo espectral) medida a la frecuencia de cada tempo candidato y sus armónicos (Goertzel); rango 70–180 BPM (más rápido o lento se muestra a doble/mitad); precisión 0,01 |
| Key | Cromagrama 65 Hz–2 kHz correlacionado con los perfiles de Krumhansl-Kessler; implementación propia (libKeyFinder necesitaba FFTW) |
| Tiempo | ~5 s por tema (MP3) en segundo plano; el progreso se ve en la barra de la librería |

## Sync y Key (etapa 5)

| Tema | Decisión |
|---|---|
| Master | Automática (la bandeja que suena sola, o la que sigue sonando cuando la Master se detiene; nunca una bandeja con Sync) + manual con T / botón MASTER. Apretar SYNC en una bandeja hace Master a la otra |
| Sync | S / botón SYNC: iguala el BPM con la Master y alinea los beats; mientras está activo, un lazo corrige la fase continuamente (±4 % de velocidad); errores mayores a 0,12 beats se corrigen con un salto. Al activar Sync o darle Play a la bandeja sincronizada, salta a la fase correcta |
| Grilla | El ancla del beat sale del bombo: graves (<120 Hz, filtrado sin desfase) promediados sobre todos los beats del tema; se busca el máximo de energía (el cuerpo del bombo, que en techno domina sobre el bajo con sidechain) y el ataque en los 80 ms previos. Se guarda sólo en la base de datos; al cargar un tema sin grilla se analiza desde memoria. Las grillas del método anterior se descartaron una vez (base versión 2) |
| Key Lock | Rubber Band (motor R3, tiempo real). Encendido por defecto; K / botón KEY LOCK |
| Key Shift | [ / ] y botones − / + (±12 semitonos) |
| Key Sync | ' o clic en el chip de Key: transpone lo mínimo para que la Key sea compatible con la otra bandeja |
| Key mostrada | El chip muestra la Key que suena: con Key Shift y, sin Key Lock, con el cambio de tono del tempo |
| Precisión BPM | Tras la estimación espectral, se mide la fase del pulso en la primera y la segunda mitad del tema; su diferencia corrige el tempo (precisión ~0,001 BPM). Si queda a menos de 0,03 de un entero, se redondea |
| Nudge con Sync | Mientras se hace nudge o scratch, el Sync no corrige la fase; al soltar conserva el nuevo desfase (como Traktor). Activar Sync de nuevo vuelve a alinear exacto |
| Key Lock y posición | La posición que se escucha avanza con la velocidad y se corrige lentamente (~1 s) hacia lo que Rubber Band realmente consumió menos su demora (medida al arrancar): sin saltos ni deriva aunque el Sync cambie la velocidad todo el tiempo |
| Medidor de fase | Barra sobre la waveform de cada bandeja: desfase de beats respecto de la Master (verde = alineados), también sin Sync |

## Cues, loops y grilla (etapa 6)

| Tema | Decisión |
|---|---|
| Hotcues | 8 por tema (teclas 1–8, botones en la bandeja). Estilo Traktor: vacío = guarda en la posición actual; con hotcue = salta y sigue sonando (en pausa salta y queda en pausa). Shift + número o clic derecho = borrar. Se guardan en la librería por archivo |
| Quantize | Botón Q global, encendido por defecto: hotcues y loops se colocan sobre el beat más cercano y los saltos conservan la fase (no se pierde el Sync) |
| Loop automático | L activa/desactiva; arranca en 4 beats; , / . dividen o duplican (1/32 a 32) |
| Loop manual | I = entrada, O = salida (activa el loop) |
| Beatjump | ← / → saltan el tamaño de loop; con loop activo, mueven el loop |
| Grilla | Modo GRID en la bandeja: muestra las líneas de beat sobre la waveform y un botón "Beat acá" que hace que la posición actual sea un beat (se guarda en la librería) |
| Vista | Marcas numeradas de color de los hotcues en ambas waveforms; loop activo sombreado |

## FX y grabación (etapa 7)

| Tema | Decisión |
|---|---|
| Unidad FX | Una por bandeja, un efecto a la vez: botón ON, selector de efecto, perilla Dry/Wet y perilla de parámetro |
| Posición | Post-fader: después del EQ, filtro y volumen del canal; al bajar el fader las colas de delay/reverb siguen sonando. El cue de auriculares sigue siendo pre-fader (sin FX) |
| Efectos | **Delay** (parámetro = división sincronizada al BPM: 1/8, 1/4, 1/2, 3/4, 1, 2 beats), **Echo** (3/4 de beat, parámetro = feedback, repeticiones que se oscurecen), **Reverb** (parámetro = tamaño), **Beatmasher** (repite un fragmento; parámetro = largo 1, 1/2, 1/4, 1/8 beat), **Gater** (corta en ritmo con la grilla; parámetro = 1/2, 1/4, 1/8, 1/16 beat) |
| Apagado | Delay, Echo y Reverb dejan sonar las colas; Beatmasher y Gater vuelven al seco al instante |
| Grabación | REC graba el Master (lo que sale por 1-2). Formato en Preferencias: WAV 24 bits o MP3 320 kbps (LAME). Carpeta por defecto Música/BatiFondo (cambiable), nombre con fecha y hora. Indicador con tiempo transcurrido |
| Teclas | F = FX ON, G = cambiar efecto, A / D = Dry/Wet − / +, Y / U = parámetro − / + (bandeja con foco); Ctrl+R = grabar. Todas editables |

## Importación y MIDI (etapa 8)

| Tema | Decisión |
|---|---|
| Fuentes | Archivos XML exportados: iTunes `Library.xml`, Traktor `collection.nml`, Rekordbox XML (File > Export Collection). Se eligen en Preferencias > Importar |
| Qué se importa | Los temas se agregan a la colección (aunque no estén en las carpetas escaneadas), con BPM, Key y grilla (primer beat). iTunes solo trae BPM. No se importan hotcues ni playlists |
| Conflictos | Completar lo que falte: nunca pisa BPM, Key ni grilla que ya existan en BatiFondo |
| Archivos faltantes | Los temas cuyo archivo no existe se omiten y se informa cuántos |
| MIDI learn | Botón LEARN arriba: se hace clic en cualquier perilla, fader o botón de la pantalla y se mueve el control físico. Con LEARN activo, clic derecho sobre un control borra su asignación; también se puede elegir una acción tocando su tecla. Controlador genérico, sin presets |
| Alcance | Todas las acciones del teclado más perillas y faders (EQ, filtro, gain, volumen, crossfader, tempo, FX, Dry/Wet, master, cue mix, auriculares) |
| Perillas | Se detecta en el learn si el control es absoluto (0-127, con toma suave para no saltar) o encoder relativo |
| LEDs | Se envía la misma nota/CC de vuelta encendida/apagada para Play, Cue, Sync, Master, Key Lock, hotcues, loop, FX y kills |
| Guardado | Asignaciones en un archivo `.batimidi` en la carpeta de datos; todos los dispositivos MIDI de entrada se abren al iniciar |

## Rediseño de la interfaz (etapa 9)

Problemas a resolver: controles chicos y apretados, aspecto plano, mala distribución del espacio.
Tiene que verse y usarse bien tanto en monitores grandes como en una notebook de 13" a 1366x768.

| Tema | Decisión |
|---|---|
| Estilo | Oscuro moderno: paneles tipo tarjeta redondeados, más contraste, botones con estado bien visible, colores azul/naranja de cada bandeja más presentes. Sin tema claro |
| Distribución | Como hasta ahora, mejorada: waveforms paralelas arriba, bandejas y mixer al medio, librería abajo |
| Pantalla chica | Modo compacto automático según el tamaño de la ventana, y además paneles plegables a mano |
| Filas de la bandeja | En compacto, pestañas CUES / LOOP / FX (una fila a la vez, botones más grandes; las teclas funcionan siempre). En pantalla grande se ven las tres juntas |
| Plegable a mano | Las filas de hotcues/loop/FX de cada bandeja (bandeja mínima: título, tiempo, BPM, Play y Cue) |
| Escala | Automática según la pantalla (sin opción manual) |
| Waveforms | Coloreadas por frecuencia, espectro clásico: graves rojo/naranja, medios verde, agudos azul/celeste. La bandeja se identifica por la letra y el borde de color |
| Botones | Íconos dibujados + texto donde ayude (Play, Cue, loop, saltos, candado de Key Lock, REC con ícono; SYNC, MASTER y nombres de FX con texto) |
| Ayuda | Se mantienen los globos (tooltips) actuales; sin barra de ayuda |
| Librería | Se agrega la columna de duración; el resto solo adopta el nuevo estilo |

## Librerías previstas

- **JUCE** (AGPLv3) — UI, audio I/O, decodificación.
- **TagLib** (LGPL) — etiquetas ID3/RIFF/AIFF/FLAC.
- **Rubber Band** (GPL) — time-stretch para Key Lock y Key Shift.
- **libKeyFinder** (GPLv3) — detección de tonalidad.
- **LAME** (LGPL) — grabación MP3.
- **SQLite** (dominio público) — base de datos de la colección.
- **Steinberg ASIO SDK** (GPLv3) — salida ASIO.

## Etapas

0. **Esqueleto** — CMake + JUCE, git, licencia, sistema de idiomas ES/EN, ventana con layout base.
1. **Motor de audio** — 2 bandejas, decodificación, salidas Master/Cue (4 canales), mixer completo.
2. **UI y control** — waveforms, bandejas, mixer; sistema de foco; controles con mouse; editor de atajos.
3. **Librería** — escaneo de carpetas, tags, búsqueda/orden, Key configurable, compatibilidad armónica, historial de sesión.
4. **Análisis** — BPM, beatgrid, Key; escritura opcional en tags.
5. **Sync y Key** — Master, Sync (tempo + fase), Key Lock, Key Shift, Key Sync.
6. **Cues y Loops** — 8 hotcues persistentes, loops, beatjump, edición de grid.
7. **FX y grabación** — unidad FX por bandeja, grabación WAV/MP3.
8. **Integraciones** — importar iTunes/Traktor/Rekordbox, MIDI learn.
9. **Rediseño de la interfaz** — estilo moderno, modo compacto, waveforms por frecuencia.

## Mapeo de teclado por defecto (US)

### Bandeja con foco

| Tecla | Acción |
|---|---|
| Espacio | Play / Pausa |
| C | Cue |
| 1–8 | Hotcues (Shift + n borra) |
| Q / W | Pitch − / + (Shift = fino) |
| E / R | Nudge − / + |
| S | Sync On/Off |
| T | Master |
| K | Key Lock |
| [ / ] | Key −/+ semitono |
| ' | Key Sync |
| L | Auto-loop On/Off |
| , / . | Loop ½ / ×2 |
| I / O | Loop In / Out |
| ← / → | Beatjump |
| B / N / M | Kill Low / Mid / High |
| F | FX On/Off |
| G | Cambiar efecto |
| A / D | FX Dry/Wet − / + |
| Y / U | FX parámetro − / + |
| H | Cue de auriculares |

### Global

| Tecla | Acción |
|---|---|
| Tab | Alternar bandeja con foco |
| Z / X | Crossfader ← / → |
| V | Centrar crossfader |
| F1 / F2 | Volumen A − / + |
| F3 / F4 | Volumen B − / + |
| ↑ / ↓ | Navegar librería |
| Enter | Cargar en bandeja con foco |
| Ctrl+F | Buscar |
| Ctrl+R | Grabar |
| Ctrl + / Ctrl − | Zoom de las waveforms |

## Waveforms

| Tema | Decisión |
|---|---|
| Disposición | Estilo Traktor: arriba 2 waveforms con zoom (A sobre B) con cabezal fijo al centro; en cada bandeja la waveform del tema completo |
| Color | Color de la bandeja; tono tenue = picos, tono pleno = volumen (RMS) |
| Zoom | Compartido por ambas, 1–64 s visibles: rueda del mouse, botones + / −, Ctrl + / Ctrl − |
| Mouse | Tema completo: clic/arrastre = saltar. Con zoom: arrastrar = scratch en pausa, nudge (±8 %) en Play |
| Ventana | Se ajusta a la pantalla, mínimo 900×560, recuerda posición y tamaño |
