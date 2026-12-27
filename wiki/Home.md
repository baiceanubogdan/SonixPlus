# Sonix Plus Wiki

Welcome to the **Sonix Plus** documentation — detailed guides for every feature bundled into this custom **Sonix Player** build for **HiBy R1**.

## Pages

- **[Fix USB DAC Timings & EBUSY](USB-DAC-Fix.md)** — Fixes missed Windows USB DAC enumeration & `13500000.otg_new: Device or resource busy` (`Tartarus6/sonix-player#249`, verified on HiBy R1).
- **[USB DAC EQ / PEQ / MSEB](USB-DAC-EQ.md)** — Graphic EQ, PEQ, and MSEB in USB DAC mode (all credits to `@CookieCaptainD`, `Tartarus6/sonix-player#141`).
- **[Plex Music](Plex-Music.md)** — Lightweight Plex Media Server client (`Streaming → plex`, PIN auth, free account support, smart mixes/radio, offline album save, automatic server fallback, sidecars, RAM footprint).
- **[SonixWeb](SonixWeb.md)** — Standalone browser music player & HTTP audio streaming server (`http://sonixweb.local`, `Range`/206 streaming, synced lyrics, Formats filter tab, queue, favourites).

## Build & Deployment

- Both features are compiled together into a single `MIPS32r2` binary (`sonix_player`, `glibc 2.22` ABI verified) and packed into `r1.upt` with Unix `LF` scripts so device settings are preserved on update.
- Individual features are kept isolated in their own modules so they can be submitted cleanly as separate Pull Requests to [`Tartarus6/sonix-player`](https://github.com/Tartarus6/sonix-player).
