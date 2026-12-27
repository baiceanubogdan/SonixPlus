# SonixPlus

Custom feature builds for **Sonix Player** (**HiBy R1** — `MIPS32r2`, `glibc 2.22` ABI verified), bundling **SonixWeb** and **Plex Music** into one lightweight binary (`sonix_player`) and firmware image (`r1.upt`).

> [!IMPORTANT]
> **Builds available for BOTH HiBy R1 and HiBy R3 Pro II (`MIPS32r2`, `glibc 2.22` ABI verified):**
> - **HiBy R1 (`r1.upt`):** **Tested on real hardware.**
> - **HiBy R3 Pro II (`r3proii.upt`):** **NOT hardware-tested yet — testers welcome and feedback appreciated!**
> - **Never flash `r1.upt` on an R3 Pro II, `r3proii.upt` on an R1, or `r3proii.upt` on a regular (non-Pro) HiBy R3 II.** The recovery updater does not check which device it is given.
> - **Base firmware:** Sonix Player `v1.3.4` (upstream [`Tartarus6/sonix-player`](https://github.com/Tartarus6/sonix-player)).
> - **Streaming keys:** Like upstream source builds, `.upt` images do not bundle private `streaming-keys.bin`. **Plex Music** and **SonixWeb** work out of the box with zero keys. For **Podcasts / Last.fm** (free keys) or **Tidal / Qobuz**, place your own `streaming-keys.ini` on the microSD card and point `[streaming] keys_file` to it in `/usr/data/device_config.ini`.

---

## Included Features

| Feature | Where to find it | Summary | Credits / Docs |
| --- | --- | --- | --- |
| **Fix USB DAC Timings & `EBUSY`** | **USB DAC** mode (automatic) | Unbinds all configfs gadgets, adds `200 ms` settle delay, retries `EBUSY` (`5 × 200 ms`), lengthens `soft_disconnect` (`300 ms → 700 ms`), and retries re-enumeration once if `/dev/uac_sa` misses the first window. Tested on HiBy R1 + Windows — detects reliably every time. | [Wiki: USB DAC Fix](wiki/USB-DAC-Fix.md) ([`#249`](https://github.com/Tartarus6/sonix-player/pull/249)) |
| **USB DAC EQ / PEQ / MSEB** | **USB DAC** page (top-right buttons + toggle) | Applies Sonix's graphic EQ, PEQ, and MSEB processing (`eq_process_s32`) to PCM streams in **USB DAC mode** (`[usb] dac_dsp = true` by default; DSD skipped). Adds **Equaliser** toggle + direct **EQ** & **PEQ** buttons on the DAC page. | [Wiki: USB DAC EQ](wiki/USB-DAC-EQ.md) — **All credits to [@CookieCaptainD](https://github.com/CookieCaptainD)** ([`#141`](https://github.com/Tartarus6/sonix-player/pull/141)) |
| **Plex Music** | **Streaming → plex** | Lightweight Plexamp-inspired Plex Media Server client (free account, no Plex Pass needed): PIN login (`plex.tv/link`), server/library auto-fallback, *Recently Added*, *All Tracks (A–Z)*, *Library Radio*, *Most Played Mix*, *Genres*, *Moods*, *Offline Save*, search, favorites (★), quality badges, `.tags`/`.jpg` sidecars, and next-track prefetch. | [Wiki: Plex Music](wiki/Plex-Music.md) ([`#248`](https://github.com/Tartarus6/sonix-player/pull/248)) |
| **SonixWeb** | **Wireless → SonixWeb** (or Control Centre) | Self-hosted browser music player & HTTP audio streamer (`Range`/`206`), dedicated `Formats` filter tab, synced LRC lyrics, queue, favourites, live QR code, and `sonixweb.local` mDNS. | [Wiki: SonixWeb](wiki/SonixWeb.md) ([`#241`](https://github.com/Tartarus6/sonix-player/pull/241)) |

---

## Screenshots (HiBy R1)

### Plex Music
| Streaming menu | PIN Login (`plex.tv/link`) | Plex Hub | Mixes & Prefs | Album Detail (`Mau P`) |
| :---: | :---: | :---: | :---: | :---: |
| <img src="assets/screenshots/plex-streaming-grid.png" width="160" alt="Streaming grid with plex tile" /> | <img src="assets/screenshots/plex-pin-login.png" width="160" alt="Plex PIN login" /> | <img src="assets/screenshots/plex-hub-top.png" width="160" alt="Plex Hub" /> | <img src="assets/screenshots/plex-hub-prefs.png" width="160" alt="Plex Preferences" /> | <img src="assets/screenshots/plex-album-detail.png" width="160" alt="Plex Album Detail" /> |

### SonixWeb
| Wireless menu (HiBy R1) | SonixWeb QR page (HiBy R1) | Tracks view (Web) | Formats tab (Web) | Lyrics modal (Web) |
| :---: | :---: | :---: | :---: | :---: |
| <img src="assets/screenshots/r1-wireless-menu.png" width="160" alt="Wireless menu with SonixWeb tile" /> | <img src="assets/screenshots/r1-sonixweb-qr.png" width="160" alt="SonixWeb QR code page" /> | <img src="assets/screenshots/web-tracks.png" width="180" alt="SonixWeb Tracks" /> | <img src="assets/screenshots/web-formats.png" width="180" alt="SonixWeb Formats" /> | <img src="assets/screenshots/web-lyrics.png" width="180" alt="SonixWeb Lyrics" /> |

---

## Quick Install

### Option 1 — Safe Test Without Reflashing (Recommended)
1. Download **`sonix_player`** from the latest Release and copy it to the **root of your microSD card** (e.g. `E:\sonix_player`).
2. On HiBy R1: **Settings → System → About** → tap **Build** repeatedly to unlock **Developer options**.
3. Enable **Settings → Developer options → SD dev boot**.
4. Reboot the player.

> **Revert anytime:** disable *SD dev boot* or remove `sonix_player` from the microSD card and reboot.

### Option 2 — Full Firmware Flash (`r1.upt`, HiBy R1 ONLY)
1. Charge your HiBy R1 **above 30%**.
2. Download **`r1.upt`** from the latest Release and copy it to the **root of your microSD card**.
3. Go to **Settings → System → Update firmware → From SD card**.
4. Let the update finish and reboot automatically (repacked with Unix `LF` scripts to preserve device settings).

---

## Repository Structure

```text
SonixPlus/
├── README.md                  # Summary, screenshots & quick install (this file)
├── wiki/                      # Detailed documentation pages
│   ├── Home.md
│   ├── Plex-Music.md
│   └── SonixWeb.md
├── plex.patch                 # Minimal upstream hooks for Plex Music (5 files)
├── sonixweb.patch             # Minimal upstream hooks for SonixWeb (5 files)
├── src/
│   ├── system/streaming/      # plex.h/.c, plexcache.h/.c
│   ├── gui/streaming/         # plexpage.h/.c
│   ├── system/remote/         # sonixweb.h/.c, sonixweb_web.h
│   └── gui/wireless/          # sonixweb.h/.c, sonixweb_icons.c
├── web/                       # sonixweb.html
├── tools/                     # Icon & web header generators
└── assets/                    # Icons & HiBy R1 screenshots
```

---

## Documentation (Wiki)

- **[Wiki Home](wiki/Home.md)**
- **[Plex Music](wiki/Plex-Music.md)** — Setup guide, `[plex]` config keys, caching & isolation, measured RAM footprint, build instructions, and fixes.
- **[SonixWeb](wiki/SonixWeb.md)** — Full feature list, API endpoints, keyboard shortcuts, and technical notes.

---

## License

Inherits the original license from [`Tartarus6/sonix-player`](https://github.com/Tartarus6/sonix-player).
