# Sonix Plus

Custom feature builds for **Sonix Player** (HiBy R1 — `MIPS32r2`, `glibc 2.22` ABI verified), bundling community-built add-ons into one ready-to-test firmware and binary.

> [!IMPORTANT]
> - **Tested ONLY on: HiBy R1.** Never flash `r1.upt` onto a HiBy R3 Pro II — the recovery updater does not check which device it is given.
> - **Base firmware:** Sonix Player `v1.3.4` (upstream [`Tartarus6/sonix-player`](https://github.com/Tartarus6/sonix-player)).
> - **Note:** Dev images do not bundle `streaming-keys.bin`, so Tidal, Qobuz, Podcasts, and Last.fm are disabled in `r1.upt`.

---

## Included Features

| Feature | Where to find it | Summary | Detailed docs |
| --- | --- | --- | --- |
| **SonixWeb** | **Wireless → SonixWeb** (or Control Centre) | Self-hosted browser music player & HTTP audio streamer (`Range`/`206`), formats tab, synced LRC lyrics, queue, favourites, QR code, `sonixweb.local` mDNS. | [Wiki: SonixWeb](wiki/SonixWeb.md) |
| **Plex Music** | **Streaming → plex** | Lightweight Plexamp-inspired Plex Media Server client (free account, no Plex Pass needed): PIN login, server/library auto-fallback, *Recently Added*, *Library Radio*, *Genres*, *Moods*, *Offline Save*, search, favorites (★), quality badges, and next-track prefetch. | [Wiki: Plex Music](wiki/Plex-Music.md) |

---

## Screenshots (HiBy R1)

### Plex Music
| Streaming menu | PIN Login | Plex Hub | Album Detail |
| :---: | :---: | :---: | :---: |
| <img src="../screenshots/plex-streaming-grid.png" width="180" alt="Streaming grid with plex tile" /> | <img src="../screenshots/plex-pin-login.png" width="180" alt="Plex PIN login" /> | <img src="../screenshots/plex-hub-top.png" width="180" alt="Plex Hub" /> | <img src="../screenshots/plex-album-detail.png" width="180" alt="Plex Album Detail" /> |

### SonixWeb
| Tracks view | Formats tab | Lyrics modal |
| :---: | :---: | :---: |
| <img src="../screenshots/sonixweb-tracks.png" width="240" alt="SonixWeb Tracks" /> | <img src="../screenshots/sonixweb-formats.png" width="240" alt="SonixWeb Formats" /> | <img src="../screenshots/sonixweb-lyrics.png" width="240" alt="SonixWeb Lyrics" /> |

---

## Quick Install

### Option 1 — Safe Test Without Reflashing (Recommended)
1. Copy **`sonix_player`** from the latest Release to the **root of your microSD card** (e.g. `E:\sonix_player`).
2. On HiBy R1: **Settings → System → About** → tap **Build** repeatedly to unlock **Developer options**.
3. Enable **Settings → Developer options → SD dev boot**.
4. Reboot the player.

> **Revert anytime:** disable *SD dev boot* or remove `sonix_player` from the microSD card and reboot.

### Option 2 — Full Firmware Flash (`r1.upt`, HiBy R1 ONLY)
1. Charge your HiBy R1 **above 30%**.
2. Copy **`r1.upt`** to the **root of your microSD card**.
3. Go to **Settings → System → Update firmware → From SD card**.
4. Let the update finish and reboot automatically.

---

## Documentation (Wiki)

- **[Home](wiki/Home.md)** — Overview, architecture, and roadmap.
- **[SonixWeb](wiki/SonixWeb.md)** — Full feature list, API endpoints, keyboard shortcuts, and technical notes.
- **[Plex Music](wiki/Plex-Music.md)** — Setup guide, `[plex]` config keys, caching & isolation, RAM footprint, build steps, and troubleshooting.

---

## License

Inherits the original license from [`Tartarus6/sonix-player`](https://github.com/Tartarus6/sonix-player).
