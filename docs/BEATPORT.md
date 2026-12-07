# Beatport Streaming

Status on 2026-12-07: **waiting for the partner agreement.** Beatport only opens its API (v4)
and full-track streaming to approved DJ software partners. FluidoDJ asked on 2026-12-01 and
followed up on 2026-12-07 (see `STREAMING-PARTNERS.md`). Until then the published app has no
Beatport entry: the code is built only with `-DFLUIDODJ_BEATPORT=ON`.

## What the plans allow (beatport.com, 2026-12)

| Plan | DJ software | Offline library | Lossless |
|---|---|---|---|
| Essential | No | No | No |
| Advanced | Yes | No (Beatport's site) | No |
| Professional / Professional+ | Yes | 1000 tracks | FLAC |

Native Instruments advertises "2 months free of Advanced, with offline use" for new Beatport
accounts with Traktor Play. That offer is NI's; FluidoDJ cannot grant it, but uses whatever plan
the user's account has. The offline column for Advanced is asked in the follow-up; the app reads
the allowance from the account, so nothing changes in the code either way.

## What is ready

- **Sign-in** (`streaming/OAuth.*`): OAuth 2.0 authorization code with PKCE and a loopback
  redirect to `http://127.0.0.1:47615/callback`. The user signs in on Beatport's page in their
  browser. Tokens are kept in `%APPDATA%\FluidoDJ\beatport.token`, encrypted with DPAPI for the
  Windows user (`streaming/SecretStore.*`), and refreshed when they expire.
- **Catalogue** (`streaming/BeatportProvider.*`): search, Top 100 per genre, track details
  (artists, mix name, BPM, key, genre, length, artwork, page link).
- **Account**: user name and plan; DJ streaming from Advanced up, offline allowance from
  Professional up (or what the partner API reports).
- **Offline library** (`streaming/OfflineLocker.*`, `%APPDATA%\FluidoDJ\Offline`): Save for
  offline / Remove from offline in the results menu, an "Offline" list in the sidebar, the
  plan's limit, and a subscription check: tracks are usable for 30 days after the last online
  confirmation, and are deleted on sign-out or when the plan stops allowing offline. A deck
  always plays a session copy (deleted as usual), never the locker file itself.
- **Library sidebar**: "Beatport · Iniciar sesión" (or the account and plan), Tendencias,
  Buscar and Offline. Signing out from the account row also deletes the offline tracks.

## What needs Beatport's partner documentation

Marked "unverified" in the code:

1. The client id and the redirect URI they register for us.
2. Endpoint paths and fields: `/catalog/search/`, `/catalog/genres/{id}/top/100/`,
   `/catalog/tracks/top/100/`, `/my/account/` and where the subscription plan is reported.
3. **The full-track stream** (`BeatportProvider::getStreamUrls`, empty for now, so every track
   shows as not streamable) and its protection: how the audio is delivered (likely encrypted
   HLS), how offline files must be stored, and how they are decrypted for the deck.
4. Their other rules, e.g. blocking REC while a Beatport track plays, branding, device limits
   and usage reports.

## Building with Beatport

```
cmake -S . -B build -DFLUIDODJ_BEATPORT=ON -DFLUIDODJ_BEATPORT_CLIENT_ID=<id from Beatport>
```

Without the client id CMake stops with an error. The tests (`OAuth sign-in`, `Beatport parsing`,
`Offline library`) run in every build.
