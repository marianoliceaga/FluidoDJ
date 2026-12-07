# Streaming: acuerdos que hay que pedir

Estado al 15/11/2026. Qué servicio pide qué para que FluidoDJ pueda cargar sus temas en un
deck, por dónde entrar y el texto de cada pedido listo para enviar. El código de cada servicio
se escribe cuando haya acuerdo y credenciales: la arquitectura (`StreamingProvider`) ya lo
permite sin tocar el resto.

Beatport: pedido enviado el 1/12/2026 y seguimiento el 7/12/2026. El código que no depende del
acuerdo ya está (inicio de sesión, catálogo, biblioteca offline), apagado en las versiones
publicadas: ver `BEATPORT.md`.

Ningún servicio pago publica un formulario de alta para apps de DJ. Todos trabajan con
integraciones negociadas una por una, así que la entrada es un contacto comercial. Lo que no
pude confirmar en una fuente oficial está marcado como "sin confirmar".

## Resumen

| Servicio | Qué exige | Por dónde entrar |
|---|---|---|
| Beatport Streaming (y Beatsource, que se está uniendo a Beatport) | API v4 solo para partners aprobados | Pedido de acceso en `api.beatport.com/v4/docs/` y contacto con desarrollo de negocios de Beatport. Hay reportes de pedidos sin respuesta |
| TIDAL | Catálogo abierto en la Developer Platform; el audio completo para DJ solo en apps partner (los usuarios además pagan el DJ Extension) | Registrar la app en `developer.tidal.com` y pedir la integración DJ por el contacto de partners. Página de referencia: `tidal.com/djs` |
| Apple Music | Programa "DJ with Apple Music" con apps elegidas; MusicKit normal no da audio para mezclar (DRM) | Cuenta de Apple Developer y consulta a Apple Music por la integración DJ. No encontré un formulario público (sin confirmar si aceptan apps nuevas) |
| Spotify | Volvió a apps de DJ en 2025 como acuerdo con apps puntuales | `developer.spotify.com` (soporte para desarrolladores). Sin confirmar si aceptan apps nuevas |
| SoundCloud | La API pública prohíbe uso comercial y modificar el audio; las apps de DJ usan un acuerdo aparte | Pedido de API en `developers.soundcloud.com` (lo revisan caso por caso), aclarando que es una integración DJ |
| Deezer | Audio completo solo para partners | Formulario de partners enlazado desde `developers.deezer.com` |
| Amazon Music | Integrado en algunas apps de DJ por acuerdo | No encontré una vía pública |
| Jamendo | Licencia comercial para usar la API en una app paga | `licensing@jamendo.com` (lo indican sus términos de API) |
| hearthis.at | No publica términos; la API ya no entrega el audio completo | Formulario de contacto de hearthis.at |

Qué suelen pedir estos programas: empresa o persona responsable, descripción de la app y su
público, cantidad de usuarios, cómo se protege el audio (sin grabar ni exportar los temas del
servicio, caché cifrada o solo en memoria, verificación de la suscripción) y una versión para
probar. Dos cosas a tener en cuenta:

- **Grabación:** casi todos exigen que el botón REC quede bloqueado mientras suena un tema de
  su catálogo. Habrá que implementarlo junto con la integración.
- **Tamaño:** una app nueva y sin usuarios puede recibir un "no" o ninguna respuesta. Conviene
  escribir después de publicar en la Store, con números reales para mostrar.

Antes de enviar cada pedido, agregale lo que solo vos sabés: la fecha de publicación, el link
de la Store o de la web, y la cantidad de usuarios o descargas si ya los hay.

## Pedido para los servicios pagos

Mismo texto para Beatport, TIDAL, Apple Music, Spotify, SoundCloud, Deezer y Amazon Music;
cambia el nombre del servicio y el párrafo marcado.

> Subject: DJ software integration request: FluidoDJ
>
> Hello,
>
> I am the developer of FluidoDJ, a two-deck DJ mixing application for Windows, sold through
> the Microsoft Store and directly. It offers beat sync, key lock and key shift, harmonic
> mixing, effects, hotcues and loops, MIDI controller support and ASIO/WASAPI output.
>
> I would like to offer SERVICE to its subscribers inside FluidoDJ: sign-in with their own
> account, search, playlists and charts, and loading full tracks on the decks for live mixing.
> FluidoDJ already has a streaming layer in production (catalogue browsing, download to a
> session-only cache that is deleted when the track leaves the deck and when the app closes,
> attribution and links back to the source), so the integration work on my side is ready to
> start.
>
> I understand DJ playback requires an agreement, and I am ready to meet your requirements,
> including: checking the user's subscription tier before playback, disabling recording while
> your content is playing, keeping no audio beyond the session, your branding and attribution
> guidelines, and usage reporting.
>
> Could you tell me how to apply for a DJ integration, what the technical and commercial
> requirements are, and who I should talk to? I can provide a build of the application for
> evaluation.
>
> Thank you,
> Mariano Liceaga
> FluidoDJ
> support@ideapixel.com.ar

Párrafo propio de cada servicio (reemplaza al segundo párrafo donde haga falta):

- **Beatport:** pedir acceso a la API v4 y a Beatport Streaming (planes Advanced y
  Professional) como partner, y preguntar si el pedido cubre también el catálogo de Beatsource.
- **TIDAL:** aclarar que la app ya se puede registrar en la Developer Platform y que lo que
  falta es el acceso de reproducción para DJ, para usuarios con el DJ Extension.
- **Apple Music:** preguntar si el programa "DJ with Apple Music" admite apps nuevas para
  Windows y qué SDK o permiso hace falta, ya que MusicKit no entrega audio para mezclar.
- **Spotify:** preguntar si la integración DJ para usuarios Premium está abierta a nuevas apps.
- **SoundCloud:** aclarar que no se pide la API pública (cuyos términos no permiten este uso)
  sino el acuerdo de integración DJ, para suscriptores de Go+ y DJ.

## Consulta a Jamendo

Para `licensing@jamendo.com`.

> Subject: Commercial licence for the Jamendo API in a DJ application (FluidoDJ)
>
> Hello,
>
> I am the developer of FluidoDJ, a paid two-deck DJ mixing application for Windows. I would
> like to let its users browse Jamendo's catalogue inside the app and load tracks on the decks
> to mix them live (tempo and key changes, effects, transitions).
>
> Your API terms state that the API is free for non-commercial use only, so I am writing to
> ask for a commercial licence. The intended use is:
>
> - search, charts and genres through the API, with artist credit and a link to each track's
>   page on Jamendo;
> - full-track streaming to a session-only cache: the file is deleted when the track leaves
>   the deck and when the app closes, and is never offered as a download;
> - only tracks whose licence allows it, as you indicate.
>
> Could you tell me whether this use can be licensed, under what conditions and at what cost,
> and whether public performance or recorded mixes by the app's users need anything further?
>
> Thank you,
> Mariano Liceaga
> FluidoDJ
> support@ideapixel.com.ar

## Consulta a hearthis.at

Por el formulario de contacto del sitio.

> Subject: API access for a DJ application (FluidoDJ)
>
> Hello,
>
> I am the developer of FluidoDJ, a paid two-deck DJ mixing application for Windows. I would
> like to let its users browse hearthis.at inside the app (search, genres, popular) and load
> tracks on the decks to mix them live.
>
> Your API returns the track details, BPM, key and waveform, but the stream URL now points to
> a web page and only a short preview is available as audio. I could not find terms of use
> for the API, so I would like to ask:
>
> - Is this use allowed in a commercial application, and under what conditions?
> - Is there a way to obtain the full-length stream for playback inside the app, for example
>   with an API key or a partner agreement?
> - What attribution do you require? The app credits each uploader and links to the track's
>   page.
>
> Audio would be kept only for the session (deleted when the track leaves the deck and when
> the app closes) and never offered as a download.
>
> Thank you,
> Mariano Liceaga
> FluidoDJ
> support@ideapixel.com.ar
