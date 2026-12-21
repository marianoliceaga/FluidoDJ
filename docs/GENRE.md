# Género

Etapas 3 y 4 del plan (01/12/2026): el género con conexión (Discogs) y sin conexión (un
modelo propio dentro de la app).

## La lista de géneros

Son las familias de estilos de AlbumWall-DJ, con su tabla de estilos portada a C++
(`src/genre/StyleCatalog.*`, con los tests de AlbumWall-DJ portados en `tests/GenreTests.cpp`):

House · Minimal · Disco y afines · Techno · Trance · Breakbeats · Electro · UK Bass y Club ·
Drum & Bass · Hard Dance · EDM y Crossover · Latino y urbano · Afro y global · Hip-hop y R&B ·
Pop · Rock · Punk, Emo y Post-punk · Metal · Synth y Dark Wave · Soul y Funk · Jazz y Blues ·
Folk y Country · Ambient y Downtempo · IDM y Experimental · Cumbia y Cuarteto · Tropical y Caribe ·
Folklore y Tango · Regional mexicano · Brasil · Reggae y Ska · Tango Electrónico · Otros

Las 16 familias de Pop a Reggae y Ska se agregaron el 20/12/2026 con la lista de 412 géneros
de TekTek (`tools/genre/genres.csv`, un renglón por género con su familia), para que la app
reconozca música que no es de pista. Cambiaron de familia: Synth-pop, Electropop, Dance-pop,
Hyperpop y Afropop (a Pop), Cumbia villera y las cumbias digitales (a Cumbia y Cuarteto) y EBM,
Neo-EBM y Darkwave (a Synth y Dark Wave). Salsa, Bachata, Tango, Rock, Jazz y los demás que antes
caían en "Otros" ahora tienen familia.

Minimal, Breakbeats, Electro y Tango Electrónico se agregaron el 01/12/2026 (en los dos
programas) para los géneros de la biblioteca propia: "Breaks y Electro" se partió en dos, Nu Rave
pasó a Electro, y Minimal House, Deep Tech, Minimal Techno y Microhouse a Minimal. "House" y
"Techno" solos ahora son estilos de su familia. Dark Techno fue una familia aparte hasta el
03/12/2026: ahora es un estilo de Techno, como Industrial Techno, EBM y Darkwave, porque era la
mayor fuente de confusión del modelo (ver más abajo).

En el archivo se escribe el estilo tal como lo da la fuente ("Deep House", "Reggaetón"). La
familia se calcula a partir de él (`styles::genreFamily`):

1. Si es un estilo de la tabla, su familia ("Afro Tech" → House).
2. Si no, por palabras clave ("Progressive House" → House, "Cumbia Pop" → Cumbia y Cuarteto,
   "Hip-Hop/Rap" → Hip-hop y R&B, "Dance & EDM" → EDM y Crossover, "Alternative" → Rock).
3. Cualquier otro género va a "Otros" (Polka).
4. Los géneros demasiado amplios ("Electronic", "Various") quedan sin familia.

AlbumWall-DJ ponía Cumbia, Salsa, Bachata y Merengue en "Otros". Acá tienen familia propia,
porque la familia es la que se usa para elegir temas que combinen.

## De dónde sale

En este orden, y nunca se reemplaza un género que el archivo ya tiene:

| Fuente | Cuándo |
|---|---|
| La etiqueta del archivo (TCON / GENRE) | Siempre que la tenga |
| El servicio de streaming (Audius, Internet Archive) | Temas cargados desde ahí |
| Discogs | Temas sin género, si la búsqueda está activada (Preferencias > General) |
| Modelo propio sin conexión | Lo que todavía no tiene género, siempre que la app traiga un modelo entrenado con música real |

La búsqueda en Discogs se hace al cargar un tema sin género en una bandeja (aunque ya tenga
grilla), y en "Analizar todos los temas sin BPM/Key/Género" y "Analizar una carpeta y sus
subcarpetas...", incluso para archivos que ya tienen BPM y tonalidad. "Analizar
BPM/Key/Género" sobre temas elegidos vuelve a buscar el género aunque ya tengan uno, y lo
reemplaza (si no encuentra nada, deja el que había). Usa el artista y el
título de las etiquetas o, si faltan, el nombre del archivo ("Artista - Título.mp3"). Cada
tema se busca una sola vez por sesión.

**Cuándo se escribe.** Discogs devuelve los lanzamientos que tienen ese tema. Se cuentan solo
los del mismo artista (no los compilados), y gana el estilo que comparten más de ellos. Se
escribe en el archivo y en la biblioteca si lo comparte al menos la mitad y tiene familia.
Si no, no se guarda nada. Los géneros amplios ("Electronic") solo ganan cuando no hay otro.

## BPM con el género

Con el género, el rango típico del estilo corrige las lecturas al doble o a la mitad (como
hacía AlbumWall-DJ), antes de calcular el tempo exacto y la grilla. En el banco de pruebas,
con el estilo como género:

| | BPM ±0,01 | BPM ±0,1 | Hip-hop ±0,1 |
|---|---|---|---|
| Sin género | 91,7 % | 93,8 % | 58,3 % |
| Con género | **97,9 %** | **100 %** | **100 %** |

`FluidoDJAnalysisBench score truth.csv --genre` lo mide. Solo corrige cuando el doble o la
mitad cae en el rango y el valor leído no. Un tema fuera del rango de su estilo por otro
motivo (un house a 132) queda como está.

## Discogs

- **Licencia.** Los términos de la API (actualizados el 27/05/2025) permiten en general el
  uso comercial, pero Discogs puede negarlo. Piden dos cosas:
  - Mostrar "Data provided by Discogs." junto al dato, con un enlace a la página. La
    biblioteca lo muestra debajo de la lista cuando el tema elegido tiene un género de
    Discogs.
  - Declarar que la app no está afiliada a Discogs. Está en la ventana "Acerca de".
- **Punto a confirmar con Discogs.** Los términos piden no guardar los datos más de lo
  necesario. Escribir el género en las etiquetas del archivo, que es lo que se pidió, es una
  zona gris. Conviene preguntarlo al registrar la app.
- **Credenciales.** Hacen falta una "Consumer Key" y un "Consumer Secret"
  (discogs.com/settings/developers). Se pasan al compilar (`-DFLUIDODJ_DISCOGS_KEY=...`
  `-DFLUIDODJ_DISCOGS_SECRET=...`), y el workflow de release los toma de los secretos del
  repositorio `DISCOGS_KEY` y `DISCOGS_SECRET`. Nunca se suben al código. Sin ellos la app
  funciona, con la búsqueda apagada.
- **Límite de uso.** Una búsqueda por segundo como máximo. Si Discogs responde 429, se espera
  un minuto.
- **Sin probar en vivo.** La nube no llega a api.discogs.com. La lógica se probó con
  respuestas armadas con el formato de la API. La primera prueba real se hace con un build
  que tenga las credenciales.
- **Privacidad.** `PRIVACY.md` explica qué se envía (artista y título) y cómo apagarlo.

## Biblioteca

- Columna "Género" en la colección, que se puede ordenar y buscar.
- La base de datos guarda el género, su fuente y el enlace.
- Al abrir una biblioteca existente se releen una vez las etiquetas de todos los archivos,
  para llenar el género.
- Un archivo releído conserva lo que la biblioteca ya sabía y sus etiquetas no tienen: BPM y
  tonalidad importados de otros programas, y la grilla mientras no cambie el BPM.

## Modelo sin conexión

Para las fiestas sin internet. Es una red neuronal chica (una capa oculta) que escucha los
30 segundos del medio del tema y elige una familia. Corre en milisegundos y no necesita nada
de afuera.

**Qué escucha** (`src/genre/GenreFeatures.*`, 114 números):

- el timbre: 32 bandas mel y 12 MFCC, con su promedio y cuánto varían;
- el brillo, el ruido y los ataques (centroide, rolloff, planitud y flujo espectral);
- cuánto pesan los graves, el volumen y su dinámica;
- el tempo y qué tan marcado es el pulso entre 60 y 200 BPM.

El mismo código calcula esos números para entrenar y dentro de la app, así el modelo ve lo
mismo en los dos lados.

**Qué hace con lo que adivina:**

| Confianza | Archivo | Biblioteca |
|---|---|---|
| Alta (desde el umbral del entrenamiento) | Se escribe el género de la familia ("Techno", "Latin", "Hip-Hop") | Igual |
| Baja | También se escribe | Se muestra con "?" ("House?"), en gris |
| "Otros" | No se toca (no es un género) | Nada |

El umbral sale del entrenamiento: es la confianza desde la cual, en temas que el modelo no
vio, acierta al menos el 85 %. Una adivinanza con "?" no se usa para corregir el BPM. Como
queda escrita en el archivo, para cambiarla hay que usar "Analizar BPM/Key/Género" sobre el
tema (que busca de nuevo, también en Discogs).

**Con qué se entrena.** Con clips de 30 segundos del
[Free Music Archive](https://github.com/mdeff/fma) (FMA), y solo con los que tienen licencia
CC BY, CC BY-SA, CC0 o dominio público. Los NonCommercial y NoDerivatives quedan afuera.

- Cada clip lleva como etiqueta la familia de sus géneros en FMA, con el mismo mapeo que usa
  la app.
- Se dejan afuera los clips cuyos géneros apuntan a dos familias o son demasiado amplios
  ("Electronic" a secas).
- Hay un máximo por familia (900) y por artista (4 por familia).
- Los temas de un mismo artista quedan todos del mismo lado (entrenamiento o validación),
  para que el puntaje no se infle.

**Cómo se entrena.** En GitHub Actions: workflow "Train genre model", a mano desde la
pestaña Actions.

1. Compila `FluidoDJGenreTool`.
2. Elige los temas (`tools/genre/fma_select.py`).
3. Baja solo esos clips del archivo de FMA (`tools/genre/fma_fetch.py`, con pedidos por
   rango, sin bajar los 93 GB) y calcula sus números en tandas, borrando el audio de cada
   tanda.
4. Entrena (`tools/genre/train.py`, solo numpy).
5. Sube a una rama nueva, `genre-model-<número>`, el modelo (`src/genre/GenreModelData.cpp`)
   y su informe (`docs/genre-model-report.md`, con aciertos por familia y confusiones).
6. Para usarlo, esa rama entra con un pull request.

También se puede entrenar en una PC con Python:

```
FluidoDJGenreTool features lista.csv numeros.csv   # lista.csv: file,label,group
python tools/genre/train.py numeros.csv --real --out src/genre/GenreModelData.cpp --report informe.md
```

**Con la biblioteca propia (01/12/2026).** El modelo actual se entrenó en la PC, con 2.168
temas de la música propia etiquetados por carpeta (House, Electro, Hip Hop, Tango Electrónico,
Breakbeats, Techno y Dark Techno; Minimal quedó afuera por tener 11 temas), más los clips libres
de las familias que la biblioteca no tiene, y House y Hip-hop. Se dejaron afuera los clips libres
de Techno y de "Breaks y Electro". La música no sale de la PC: solo se suben los pesos del modelo
y su informe (`docs/genre-model-report.md`), no la lista de temas. Con Dark Techno como familia
propia acertaba el 37,6 % (el primero, solo con clips libres, 30,6 %). Desde el 03/12/2026, con
Techno y Dark Techno como una familia, acierta el 43,7 % y escribe el género en el 18 % de los
temas, con 85 % de aciertos.

**Huellas de modelos preentrenados (prueba del 03/12/2026).** Con los 7 géneros de la biblioteca
y validación por artista (5 tandas), el acierto fue: los 114 números, 48-53 %; PANNs (AudioSet),
52-56 %; CLAP (`laion/clap-htsat-unfused`), 57-59 %; los dos juntos, 60 %. Con Techno y Dark
Techno unidos, CLAP llega a 72-74 %. La mayor parte del error viene de géneros que se pisan, más
que de lo que escucha el modelo.

## Modelo con CLAP (desde el 03/12/2026)

Por esa prueba, la app ahora usa CLAP cuando lo tiene, y el modelo de los 114 números queda de
respaldo.

- **Qué es.** El codificador de audio de CLAP (LAION, `laion/clap-htsat-unfused`, licencia
  Apache 2.0, que permite el uso comercial) convierte cada ventana de 10 segundos en una huella
  de 512 números. Una red chica entrenada por nosotros (`src/genre/ClapModelData.cpp`) elige la
  familia a partir de la huella. La app toma hasta tres ventanas de los 30 segundos del medio,
  a 48 kHz, y promedia las huellas. Desde el 21/12/2026 toma además seis ventanas repartidas
  entre el 20 % y el 80 % del tema, que usa solo la Colección (ver más abajo).
- **Cómo corre.** Con ONNX Runtime 1.32 (Microsoft, MIT), que se baja al compilar desde su
  paquete oficial de NuGet. `onnxruntime.dll` se carga recién cuando hace falta: si falta ella,
  el runtime de Visual C++ o el modelo, la app arranca igual y usa el modelo anterior. Corre en
  un solo hilo, el del análisis (prioridad baja), para no competir con el audio en vivo:
  unos 2,7 segundos por tema con las tres ventanas del medio, unos 8 con las nueve.
- **El archivo del modelo.** `clap_audio.onnx` (69 MB) va al lado de `FluidoDJ.exe`. No se sube
  al repositorio: lo generan `tools/genre/clap_export.py` (exporta el codificador con su etapa
  de espectrograma, comprobando que da lo mismo que el original) y `tools/genre/clap_fp16.py`
  (guarda los pesos en 16 bits, sin cambiar el resultado: coseno 0,9999998). El workflow de
  release lo genera con versiones fijas, lo guarda en caché y lo incluye en el zip portable, el
  instalador y el MSIX, junto con `onnxruntime.dll` y el runtime de Visual C++. Para compilar
  en la PC con el modelo: `-DFLUIDODJ_CLAP_MODEL=ruta\clap_audio.onnx`.
- **Las mismas huellas.** Las huellas que calcula la app y las de Python (`clap_features.py`,
  con las que se entrena) coinciden en 99,4-99,9 % (coseno), medido en temas de la biblioteca.
- **Resultado (03/12/2026).** Con la biblioteca (2.157 temas) y los clips libres (2.550), las
  mismas 13 familias y la misma validación por artista: acierta el 49,0 % (balanceado 41,3 %) y
  escribe el género en el 25,5 % de los temas con 85 % de aciertos. El modelo de 114 números,
  43,7 % y 17,9 %. Informe: `docs/genre-model-clap-report.md`.
- **Entrenar.** `python tools/genre/clap_features.py features lista.csv huellas.csv --model
  clap_audio.onnx` y luego `python tools/genre/train.py huellas.csv --clap --real --out
  src/genre/ClapModelData.cpp`. `FluidoDJGenreTool clap` calcula lo mismo con el código de la
  app, más lento.

La app usa el modelo solo si fue entrenado con música real (`--real`) y con la misma
versión de los números (`genre::featureVersion`). El que viene en el código hasta el primer
entrenamiento se entrenó con los temas sintéticos del banco de pruebas, solo para probar el
circuito, y la app no lo usa.

## Más géneros y lo que aprende de la Colección (desde el 20/12/2026)

La detección sin conexión ahora junta tres opiniones sobre la huella CLAP del tema
(`genre::predictWithBestModel` con la memoria, `src/genre/ClapGenre.cpp`):

1. **El clasificador de fábrica** (`ClapModelData.cpp`, 13 familias). Su parte de "Otros" se
   reparte entre las familias que no conoce (Pop, Rock, Metal...) según lo que dice el punto 2.
2. **Por texto (zero-shot).** CLAP pone audio y texto en el mismo espacio. `tools/genre/clap_text.py`
   calcula una vez la huella del texto de cada uno de los 412 géneros ("Synth-pop music", "This is
   a sound of Cumbia villera music", ...) y la guarda en `src/genre/ClapTextData.cpp` (int8, 0,7 MB
   de código). La app compara la huella del tema con todas y suma las de cada familia
   (`genre/ClapText.h`). Así reconoce géneros sin un solo tema de ejemplo. Con géneros de nombre
   raro (Midwest emo, Tweepop) el texto ayuda poco: el modelo no los conoce.
3. **La Colección del usuario** (`genre/GenreMemory.h`). Aprende de las seis ventanas repartidas
   (el promedio de sus huellas y cuánto varían, `clap::collectionView`); el clasificador de
   fábrica y el texto siguen escuchando el medio. Cada ejemplo se guarda en la biblioteca (tabla
   `genre_embeddings`, 1 KB por tema; los de la versión anterior, solo con el medio, se ignoran y
   se vuelven a calcular). Los temas cuyo género
   vino con el archivo o se puso a mano votan, con sus 15 vecinos más parecidos, por la familia de
   un tema nuevo. Las adivinanzas de la app y los géneros de Discogs no cuentan. Mientras la cola
   de análisis está quieta, la app calcula la huella de hasta 400 temas con género propio por
   familia (repartidos entre artistas), unos 8 segundos cada uno, para tener ejemplos. Con menos
   de 30 ejemplos la Colección no vota.

**Cómo se juntan** (elegido por la medición de abajo). Con la Colección entrenada, ella decide
cuánto va a las familias del clasificador de fábrica, y el clasificador reparte esa parte entre
ellas (las conoce mejor); las demás familias quedan con lo que dice la Colección. Sin Colección,
el clasificador de fábrica con su "Otros" repartido por el texto. El texto solo nunca se escribe.
La Colección es un clasificador chico (regresión softmax, todas las familias pesan igual) que la
app entrena en la PC cuando la cola está quieta, como mucho cada diez minutos; hasta que entrena
votan los 15 vecinos más parecidos. El género se escribe en el archivo desde una confianza de 0,80
(`genre::blend()`; era 0,65 hasta la medición del 21/12/2026, ver más abajo).

**Medición en la biblioteca de TekTek (20/12/2026).** 3.305 temas con género propio, 26 familias
(20 con 20 temas o más), artistas que nunca están de los dos lados (5 tandas):

| Método | Acierto | Balanceado (familias con 20+) | Se escribe con 85 % de aciertos |
|---|---|---|---|
| Clasificador de fábrica (lo de antes) | 42,5 % | 42,3 % | 4,7 % de los temas |
| Solo texto (zero-shot) | 19,7 % | 13,6 % | 0 % |
| 15 vecinos de la Colección | 41,2 % | 30,2 % | 9,1 % |
| Clasificador entrenado en la PC | 40,4 % | 39,4 % | 6,7 % |
| **Colección decide, fábrica reparte (la app)** | **50,5 %** | **47,5 %** | **15,2 % (desde 0,65)** |
| Lo mismo con un poco de texto | 48,0-49,6 % | 41,2-43,6 % | 9,9-13,4 % |

Ojo: el clasificador de fábrica se entrenó con parte de estos mismos temas (las carpetas de
música electrónica), así que en esas familias rinde mejor acá que con música nueva. Por familia
(la app): Drum & Bass 87 %, Tango Electrónico 81 %, House 74 %, Techno 72 %, Trance 72 %,
Reggae y Ska 71 %, Disco 69 %, Hard Dance 65 %, Breakbeats 64 %, Electro 56 %, Hip-hop 49 %,
Jazz y Blues 40 %, Punk y Emo 36 %, Pop 34 %, Minimal 29 %, Rock 18 %, UK Bass 18 %, Soul 9 %,
Ambient 3 %. Metal da 0 % porque sus 58 temas son de 2 artistas: al dejar afuera a uno no queda
de dónde aprender (el texto solo acierta el 81 % de Metal, pero sumarlo empeora el resto). Con la
Colección entera en la app, esos artistas sí son ejemplos.

El texto sirve poco en esta biblioteca: acierta Metal, Rock y Hip-hop, pero confunde la música
de pista. Queda para repartir el "Otros" del clasificador de fábrica cuando todavía no hay
Colección.

`laion/larger_clap_music` no sirve tal como está publicado en Hugging Face: da casi la misma
huella para cualquier audio (coseno medio 0,96; un tono y un ruido, 0,95) y su escala de texto
no está entrenada (1,03). `laion/larger_clap_general` sí funciona, pero cambiar de codificador
obliga a entrenar de nuevo el clasificador de fábrica y duplica el tamaño del modelo y el tiempo
de análisis; queda para más adelante.

**Género a mano.** Clic derecho en la Colección > Poner género: una familia y uno de sus estilos,
u "Otro género..." para escribirlo. Se escribe en los archivos y la biblioteca lo toma como propio,
así que también le enseña a la detección.

**Medir.** `tools/genre/eval_genre.py` corre en la PC con la biblioteca de la app: toma los temas
con género propio (hasta 400 por familia, repartidos entre artistas), calcula sus huellas con
CLAP y con `laion/larger_clap_music`, y mide por familia el clasificador, el texto, los vecinos y
la mezcla, con artistas que nunca están de los dos lados. El informe solo tiene números.

## Medición con un grupo de prueba fijo (21/12/2026)

`tools/genre/improve_genre.py` separa una vez un grupo de prueba: un artista de cada cinco (por
un hash del nombre), sin ninguno de los 818 temas con que se entrenó el clasificador de fábrica.
Todo se entrena con los demás artistas y se mide contra ese grupo (477 temas, 88 artistas). La
medición del 20/12 estaba inflada por esos temas: la app acierta el **45,7 %** (balanceado
47,6 %), no el 50,5 %, y desde 0,65 escribía el 14 % de los temas con solo 79 % de aciertos. Por
eso el umbral pasó a 0,80 (2,5 % de los temas, 92 % de aciertos en el grupo de prueba).

| Qué se probó | Acierto | Resultado |
|---|---|---|
| La app (30 s del medio) | 45,7 % | Base |
| La Colección escucha 6 tramos del 20 % al 80 % (promedio y variación); la fábrica, el medio | **48,6 %** | Rock pasa de 19 % a 40 %; el análisis tarda 3 veces más (9 tramos). **Es lo que hace la app desde el 21/12/2026** |
| Lo mismo con 3 del medio + 3 repartidos (2 veces más lento) | 46,5 % | No alcanza |
| Todo con 6 tramos repartidos (la fábrica con los 2 centrales) | 42,1 % | La fábrica necesita el medio, como se entrenó |
| Sumar tempo, pulso, graves y dinámica | 46,8 % | Diferencia chica, dentro del ruido |
| Un umbral por familia | | Escribe más, pero con 71 % de aciertos |
| Compartir la adivinanza dentro del disco | 45,7 % | No mejora el acierto |

`improve_genre.py suspects` arma una lista de temas cuya etiqueta parece equivocada (un
clasificador que no vio al artista está seguro de otra familia) para que el usuario la revise: en
esta biblioteca, 245 de 3.157, sobre todo Metal, Punk y Rock mezclados.

## Pendiente

- Mostrar el género en las bandejas.
