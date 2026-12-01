# Género

Etapa 3 del plan (01/12/2026): el género con conexión. La etapa 4 suma el modelo sin conexión.

## La lista de géneros

Son las familias de estilos de AlbumWall-DJ, con su tabla de estilos portada a C++
(`src/genre/StyleCatalog.*`, con los tests de AlbumWall-DJ portados en `tests/GenreTests.cpp`):

House · Disco y afines · Techno · Trance · Breaks y Electro · UK Bass y Club · Drum & Bass ·
Hard Dance · EDM y Crossover · Latino y urbano · Afro y global · Hip-hop y R&B · Otros

En el archivo se escribe el estilo tal como lo da la fuente ("Deep House", "Reggaetón"). La
familia se calcula a partir de él (`styles::genreFamily`):

1. Si es un estilo de la tabla, su familia ("Afro Tech" → House).
2. Si no, por palabras clave ("Progressive House" → House, "Cumbia" → Latino y urbano,
   "Hip-Hop/Rap" → Hip-hop y R&B, "Dance & EDM" → EDM y Crossover).
3. Cualquier otro género va a "Otros" (Rock, Jazz, Tango).
4. Los géneros demasiado amplios ("Electronic", "Various") quedan sin familia, para que más
   adelante los complete el modelo sin conexión.

AlbumWall-DJ ponía Cumbia, Salsa, Bachata y Merengue en "Otros". Acá van a "Latino y urbano",
porque la familia es la que se usa para elegir temas que combinen.

## De dónde sale

En este orden, y nunca se reemplaza un género que el archivo ya tiene:

| Fuente | Cuándo |
|---|---|
| La etiqueta del archivo (TCON / GENRE) | Siempre que la tenga |
| El servicio de streaming (Audius, Internet Archive) | Temas cargados desde ahí |
| Discogs | Temas sin género, si la búsqueda está activada (Preferencias > General) |
| Modelo propio sin conexión | Etapa 4 |

La búsqueda en Discogs se hace al cargar un tema sin género en una bandeja (aunque ya tenga
grilla), y en "Analizar todos los temas sin BPM/Key" y "Analizar una carpeta y sus
subcarpetas...", incluso para archivos que ya tienen BPM y tonalidad. Usa el artista y el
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

## Pendiente

- Temas con un género dudoso: el plan dice mostrarlo con "?" en la biblioteca. Hoy no se
  guarda. Se suma con el modelo de la etapa 4, que da su propia confianza.
- Mostrar el género en las bandejas.
