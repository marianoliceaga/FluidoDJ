# FluidoDJ Privacy Policy

*Last updated: December 1, 2026* · [Versión en español](#política-de-privacidad-de-fluidodj)

FluidoDJ is a DJ application for Windows. This policy explains what the app does
with your information. The short version: **FluidoDJ does not collect personal data and
has no accounts. Your music, library and settings stay on your computer. The app only goes
online when you browse or load tracks from a streaming source (Audius or the Internet
Archive), when AlbumWall uses those sources, and to look up the genre of tracks that have none (Discogs), which you can turn
off.**

## What FluidoDJ does not do

- It has no accounts, no sign-in and no update checks.
- It does not include analytics, telemetry, crash reporting or advertising.
- It does not send your music, your library, your settings or anything else to the developer.

## Streaming (Audius and the Internet Archive)

The library's "Streaming" section lets you browse, search and play tracks from
[Audius](https://audius.co) and from the [Internet Archive](https://archive.org). The app
only connects to one of them when you open its list, search, change the genre or load one of
its tracks. Then:

- Your computer contacts that service's servers, which see your IP address and the requests:
  what you search for, the genre you pick and the tracks you load. The app identifies itself
  as "FluidoDJ"; it sends no account, name or other personal data.
- A track you load is downloaded to a temporary folder on your PC so it can be mixed. That
  file is deleted when the track leaves the deck and when the app closes. Nothing is uploaded.
- AlbumWall, the auto-DJ, uses these services only if you tick "Audius" or "Internet
  Archive" among its sources. Then it searches them by the styles you chose, and downloads
  the tracks of the plan to a temporary folder on your PC to measure and mix them. Those
  files are deleted when they leave the plan and when the app closes.
- What each service receives is covered by its own terms: Audius'
  [privacy policy](https://audius.co/legal/privacy-policy) and
  [API terms](https://audius.co/legal/api-terms), and the Internet Archive's
  [terms of use and privacy policy](https://archive.org/about/terms).

## Genre lookup (Discogs)

When a track has no genre in its tags, FluidoDJ can look it up on
[Discogs](https://www.discogs.com). It sends Discogs the track's artist and title (from its
tags or, without them, from its file name), and Discogs sees your IP address. The app
identifies itself as "FluidoDJ"; it sends no account, name or other personal data, and
nothing about your other tracks. If Discogs is sure of the genre, the app writes it into the
file's tags and its library, with a link to the Discogs page it came from. What Discogs
receives is covered by its own terms and privacy policy, on its website.

You can turn this off in Preferences > General > "Look up missing genres online (Discogs)".

If you turn the genre lookup off, never use the Streaming section and leave Audius and the
Internet Archive off in AlbumWall, FluidoDJ does not connect to the internet.

## What FluidoDJ stores on your computer

To work, the app keeps these files on your PC. They are never uploaded anywhere:

| What | Where | Why |
|---|---|---|
| Settings (language, window position, audio device, preferences) | `%APPDATA%\FluidoDJ` | Remember your choices |
| Music library database (track names, artists, BPM, key, genre, beat grids, hotcues, play history) | `%APPDATA%\FluidoDJ\library.db` | Browse and search your collection |
| Keyboard shortcuts and MIDI mappings | `%APPDATA%\FluidoDJ` | Remember your controls |
| Recordings of your mixes | `Music\FluidoDJ`, or the folder you choose | Only when you press REC |
| Play history, including the artist, title and web page of streamed tracks you played | `%APPDATA%\FluidoDJ\library.db` | Show and export your sets |

If you install the Microsoft Store (MSIX) version, Windows keeps these files inside the app's
own storage instead of `%APPDATA%`.

The app reads the audio files in the folders you choose, including their tags (artist, title,
BPM, key, genre). When it analyzes a track (when you load it, or when you ask), it writes the
BPM, key and genre the file's tags lack; it never replaces a value the file already has,
except the BPM and key when you choose "Analyse BPM/Key". It only touches files you load or
point it to.

## Devices

The app uses your audio interface (including ASIO drivers) to play sound, and your MIDI
controllers to receive commands and light their LEDs. It does not use the microphone,
camera or location.

## Email links

The "About" window has a link that opens your email program to write to support. Nothing is
sent unless you send that email yourself; if you do, your message and email address are used
only to answer you.

## Where you get the app

- If you buy it from the developer, the store or payment service you use applies its own
  privacy policy to the purchase.
- If you get it from the **Microsoft Store**, Microsoft's privacy statement applies to the
  purchase and download. Microsoft may share purchase and usage information with the
  developer as described in its terms. The developer does not receive anything from the app
  itself.

## Children

FluidoDJ does not collect personal data from anyone, including children.

## Your rights and deleting your data

Because the developer holds no data about you from the app, there is nothing to request or
delete. For what Audius, the Internet Archive or Discogs receive, see their privacy
policies. To remove everything the app stored, uninstall FluidoDJ and delete the folder
`%APPDATA%\FluidoDJ` (and `Music\FluidoDJ` if you made recordings).

## Changes to this policy

If a future version changes how data is handled (for example, adding online features), this
policy will be updated first and the change will be mentioned in the release notes. The date
at the top shows the latest revision.

## Contact

Mariano Liceaga — support@ideapixel.com.ar

---

# Política de privacidad de FluidoDJ

*Última actualización: 1 de diciembre de 2026*

FluidoDJ es una aplicación para DJ para Windows. Esta política explica qué hace
la aplicación con tu información. En resumen: **FluidoDJ no recopila datos personales ni
tiene cuentas. Tu música, tu biblioteca y tu configuración quedan en tu computadora. La
aplicación solo se conecta a internet cuando explorás o cargás temas de una fuente de
streaming (Audius o Internet Archive), cuando AlbumWall usa esas fuentes, y para buscar el género de los temas que no lo tienen
(Discogs), algo que podés desactivar.**

## Lo que FluidoDJ no hace

- No tiene cuentas, ni inicio de sesión, ni búsqueda de actualizaciones.
- No incluye analíticas, telemetría, informes de errores ni publicidad.
- No envía tu música, tu biblioteca, tu configuración ni nada más al desarrollador.

## Streaming (Audius e Internet Archive)

La sección "Streaming" de la biblioteca permite explorar, buscar y pasar temas de
[Audius](https://audius.co) y de [Internet Archive](https://archive.org). La aplicación solo
se conecta a uno de ellos cuando abrís su lista, buscás, cambiás el género o cargás uno de
sus temas. En ese caso:

- Tu computadora se comunica con los servidores de ese servicio, que ven tu dirección IP y los
  pedidos: lo que buscás, el género que elegís y los temas que cargás. La aplicación se
  identifica como "FluidoDJ"; no envía cuentas, nombres ni otros datos personales.
- El tema que cargás se descarga a una carpeta temporal de tu PC para poder mezclarlo. Ese
  archivo se borra cuando el tema sale de la bandeja y al cerrar la aplicación. No se sube nada.
- AlbumWall, el auto-DJ, usa estos servicios solo si marcás "Audius" o "Internet Archive"
  entre sus fuentes. Entonces los busca por los estilos que elegiste y descarga los temas del
  plan a una carpeta temporal de tu PC para medirlos y mezclarlos. Esos archivos se borran
  cuando salen del plan y al cerrar la aplicación.
- A lo que recibe cada servicio se aplican sus propios términos: la
  [política de privacidad](https://audius.co/legal/privacy-policy) y los
  [términos de la API](https://audius.co/legal/api-terms) de Audius, y los
  [términos de uso y política de privacidad](https://archive.org/about/terms) de Internet Archive.

## Búsqueda de género (Discogs)

Cuando un tema no tiene género en sus etiquetas, FluidoDJ puede buscarlo en
[Discogs](https://www.discogs.com). Le envía a Discogs el artista y el título del tema (de
sus etiquetas o, si no las tiene, del nombre del archivo), y Discogs ve tu dirección IP. La
aplicación se identifica como "FluidoDJ"; no envía cuentas, nombres ni otros datos
personales, ni nada sobre tus otros temas. Si Discogs está seguro del género, la aplicación
lo escribe en las etiquetas del archivo y en la biblioteca, con un enlace a la página de
Discogs de donde salió. A lo que recibe Discogs se aplican sus propios términos y su política
de privacidad, publicados en su sitio.

Podés desactivarlo en Preferencias > General > "Buscar en internet los géneros que faltan
(Discogs)".

Si desactivás la búsqueda de género, nunca usás la sección Streaming y dejás Audius e Internet
Archive sin marcar en AlbumWall, FluidoDJ no se conecta a internet.

## Lo que FluidoDJ guarda en tu computadora

Para funcionar, la aplicación guarda estos archivos en tu PC. Nunca se suben a ningún lado:

| Qué | Dónde | Para qué |
|---|---|---|
| Configuración (idioma, posición de la ventana, dispositivo de audio, preferencias) | `%APPDATA%\FluidoDJ` | Recordar tus elecciones |
| Base de datos de la biblioteca (nombres de temas, artistas, BPM, tonalidad, género, grillas, hotcues, historial) | `%APPDATA%\FluidoDJ\library.db` | Explorar y buscar tu colección |
| Atajos de teclado y asignaciones MIDI | `%APPDATA%\FluidoDJ` | Recordar tus controles |
| Grabaciones de tus mezclas | `Música\FluidoDJ`, o la carpeta que elijas | Solo cuando apretás REC |
| Historial de temas pasados, incluidos artista, título y página web de los temas de streaming | `%APPDATA%\FluidoDJ\library.db` | Ver y exportar tus sets |

Si instalás la versión de Microsoft Store (MSIX), Windows guarda estos archivos en el
almacenamiento propio de la aplicación en lugar de `%APPDATA%`.

La aplicación lee los archivos de audio de las carpetas que elegís, incluidas sus etiquetas
(artista, título, BPM, tonalidad, género). Cuando analiza un tema (al cargarlo, o cuando se
lo pedís), escribe en sus etiquetas el BPM, la tonalidad y el género que le falten; nunca
reemplaza un dato que el archivo ya tiene, salvo el BPM y la tonalidad cuando elegís
"Analizar BPM/Key". Solo toca los archivos que cargás o le indicás.

## Dispositivos

La aplicación usa tu interfaz de audio (incluidos los drivers ASIO) para reproducir sonido y
tus controladores MIDI para recibir comandos y encender sus luces. No usa el micrófono, la
cámara ni la ubicación.

## Enlaces de correo

La ventana "Acerca de" tiene un enlace que abre tu programa de correo para escribir a
soporte. No se envía nada salvo que vos mandes ese correo; si lo hacés, tu mensaje y tu
dirección se usan sólo para responderte.

## Dónde obtenés la aplicación

- Si la comprás directamente al desarrollador, la tienda o el servicio de pago que uses
  aplica su propia política de privacidad a la compra.
- Si la obtenés en **Microsoft Store**, rige la declaración de privacidad de Microsoft para
  la compra y la descarga. Microsoft puede compartir información de compras y uso con el
  desarrollador según sus términos. El desarrollador no recibe nada de la aplicación en sí.

## Menores

FluidoDJ no recopila datos personales de nadie, tampoco de menores.

## Tus derechos y cómo borrar tus datos

Como el desarrollador no tiene datos tuyos provenientes de la aplicación, no hay nada que
pedirle ni que borrar. Sobre lo que reciben Audius, Internet Archive o Discogs, ver sus
políticas de privacidad. Para quitar todo lo que la aplicación guardó, desinstalá FluidoDJ y
borrá la carpeta `%APPDATA%\FluidoDJ` (y `Música\FluidoDJ` si hiciste grabaciones).

## Cambios en esta política

Si una versión futura cambia el tratamiento de datos (por ejemplo, al agregar funciones en
línea), se actualizará primero esta política y el cambio se mencionará en las notas de la
versión. La fecha de arriba indica la última revisión.

## Contacto

Mariano Liceaga — support@ideapixel.com.ar
