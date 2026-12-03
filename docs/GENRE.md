# Género

Etapas 3 y 4 del plan (01/12/2026): el género con conexión (Discogs) y sin conexión (un
modelo propio dentro de la app).

## La lista de géneros

Son las familias de estilos de AlbumWall-DJ, con su tabla de estilos portada a C++
(`src/genre/StyleCatalog.*`, con los tests de AlbumWall-DJ portados en `tests/GenreTests.cpp`):

House · Minimal · Disco y afines · Techno · Dark Techno · Trance · Breakbeats · Electro ·
UK Bass y Club · Drum & Bass · Hard Dance · EDM y Crossover · Latino y urbano · Afro y global ·
Hip-hop y R&B · Tango Electrónico · Otros

Minimal, Dark Techno, Breakbeats, Electro y Tango Electrónico se agregaron el 01/12/2026 (en los
dos programas) para los géneros de la biblioteca propia: "Breaks y Electro" se partió en dos, Nu
Rave pasó a Electro, Minimal House, Deep Tech, Minimal Techno y Microhouse a Minimal, e
Industrial Techno, EBM y Darkwave a Dark Techno. "House" y "Techno" solos ahora son estilos de su
familia.

En el archivo se escribe el estilo tal como lo da la fuente ("Deep House", "Reggaetón"). La
familia se calcula a partir de él (`styles::genreFamily`):

1. Si es un estilo de la tabla, su familia ("Afro Tech" → House).
2. Si no, por palabras clave ("Progressive House" → House, "Cumbia" → Latino y urbano,
   "Hip-Hop/Rap" → Hip-hop y R&B, "Dance & EDM" → EDM y Crossover).
3. Cualquier otro género va a "Otros" (Rock, Jazz, Tango).
4. Los géneros demasiado amplios ("Electronic", "Various") quedan sin familia.

AlbumWall-DJ ponía Cumbia, Salsa, Bachata y Merengue en "Otros". Acá van a "Latino y urbano",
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
y su informe (`docs/genre-model-report.md`), no la lista de temas. Acierta el 37,6 % (antes,
30,6 %) y escribe el género en el 6 % de los temas, con 85 % de aciertos. El techo lo ponen los
114 números que escucha el modelo: para separar mejor Electro, Breakbeats o Techno de Dark Techno
hacen falta números más ricos.

La app usa el modelo solo si fue entrenado con música real (`--real`) y con la misma
versión de los números (`genre::featureVersion`). El que viene en el código hasta el primer
entrenamiento se entrenó con los temas sintéticos del banco de pruebas, solo para probar el
circuito, y la app no lo usa.

## Pendiente

- Mostrar el género en las bandejas.
