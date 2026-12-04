# Análisis de BPM y tonalidad

Etapa 2 del plan (01/12/2026). FluidoDJ tiene un solo analizador en C++
(`src/analysis/TrackAnalyzer.cpp`), armado con lo que mejor anduvo de los tres que había:
el de BatidoMix, el de AlbumWall-DJ (TypeScript) y el de bpm-key-tagger (Python, librosa).

## Banco de pruebas

`tests/bench` genera canciones sintéticas con BPM y tonalidad conocidos y mide cuánto
acierta el analizador. Hay 108 temas: 9 estilos (house, techno, trance, drum & bass, hip-hop
con swing, reggaetón, dubstep, disco y ambient sin batería), las 24 tonalidades, cuatro
progresiones de acordes por modo, tempos enteros y con decimales, desafinaciones de hasta
±12 cents, y una estructura real (intro solo de batería, tema, break sin batería, tema).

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

## Resultados (108 temas sintéticos)

| Analizador | BPM ±0,01 | BPM ±0,1 | BPM 4 % | x2/x3 | Tonalidad exacta | MIREX |
|---|---|---|---|---|---|---|
| **FluidoDJ** | **91,7 %** | **93,8 %** | 93,8 % | 100 % | **60,2 %** | **71,0 %** |
| BatidoMix (antes) | — | 62,5 % | 93,8 % | 100 % | 49,1 % | 56,2 % |
| AlbumWall-DJ (sin rango por estilo) | — | 61,5 % | 61,5 % | 95,8 % | 53,7 % | 59,6 % |
| bpm-key-tagger (BPM sin redondear) | — | 71,9 % | 71,9 % | 87,5 % | 31,5 % | 47,2 % |
| bpm-key-tagger (BPM entero, como lo graba) | — | 53,1 % | 71,9 % | 87,5 % | 31,5 % | 47,2 % |

Tarda unos 0,75 s por tema en una CPU de la nube (todo el tema, no solo 90 segundos).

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

## Límites conocidos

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

## Cuándo se analiza y qué se escribe

| Cuándo | Qué hace |
|---|---|
| Se carga un tema en una bandeja (sin grilla todavía) | Analiza en segundo plano. Si es un archivo local, escribe en las etiquetas el BPM y la tonalidad que les falten. Los temas de streaming solo lo muestran en la bandeja |
| "Analizar todos los temas sin BPM/Key/Género" | Completa solo lo que falta. Incluye los temas que ya tienen BPM y tonalidad pero no género (a esos solo se les busca el género) |
| "Analizar una carpeta y sus subcarpetas..." (nuevo) | Recorre la carpeta y completa solo lo que falta; los archivos que ya tienen BPM y tonalidad se saltean sin decodificarlos. No hace falta que la carpeta esté en la biblioteca |
| "Analizar BPM/Key/Género" sobre temas elegidos | Es el pedido explícito: reemplaza BPM, tonalidad y género. Si no encuentra género, deja el que tenía |

Un BPM de las etiquetas que difiere más de 0,5 del analizado (mitad, doble, o puesto a mano
en otro programa) se respeta, y ese tema queda sin grilla.
