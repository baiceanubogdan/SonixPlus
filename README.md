# SonixPlus

**YouTube Music integration** (+ Plex, SonixWeb, USB DAC fixes & EQ, Listening Stats, Jellyfin, Audiobookshelf & Tailscale) for **SONIX Player** on **HiBy R1** and **HiBy R3 Pro II** (`MIPS32r2`, `glibc 2.22`, LVGL 9.6.0).

> [!IMPORTANT]
> **HiBy R1:** Tested and verified daily on hardware (`r1.upt` & `sonix_player`).
> **HiBy R3 Pro II:** Built from official `r3proii_original.upt` (`r3proii.upt` & shared `sonix_player`) — **UNTESTED on physical R3 Pro II hardware (testers welcome!).**
>
> **R3 Pro II Hardware Validation Checklist:** boot from SD dev boot or `r3proii.upt` · display/touch & volume wheel · SD card playback · Bluetooth/Wi-Fi · USB DAC EQ/PEQ · YouTube Music (`Quick Picks`, `Radio`, `Offline Cache`, `Like`).

> [!TIP]
> **Everything you need for setup is in the Wiki!**
> Start here for **downloads, step-by-step hosting (Android Termux / Windows / Docker / HTTPS), `browser.json` & `oauth.json` setup, resource usage, architecture, and troubleshooting**:
> **[Read the Wiki → YouTube Music Setup Guide](wiki/YouTube-Music.md)** · **[All Wiki Pages](wiki/Home.md)**

---

## What's New in `v1.4.2` — YouTube Music!

Stream your personal **YouTube Music** recommendations, **Quick Picks**, **Liked Music**, **Playlists**, **Search**, **Endless Radio**, and **Offline Cache** right on your HiBy R1 using a tiny, free, self-hosted companion bridge (`sonix-ytm-bridge`) running on your **Android phone (Termux)**, **Windows PC**, or **Docker/Linux**.

- **Quick guide:** [Wiki → YouTube Music (Setup, Hosting, Auth & Technical Deep-Dive)](wiki/YouTube-Music.md)
- **Total static RAM on HiBy R1:** **`36.3 KB`** (`.data` + `.bss` — engineered for the 64 MB RAM budget!)
- **Bridge RAM on phone/PC:** **`< 30 MB` idle**, zero subscriptions, pure Python stdlib + `yt-dlp` + `ytmusicapi` + `ffmpeg`.

---

## Features (Tested on HiBy R1)

Ordered from most relevant to least relevant:

| Feature | Summary | Docs & PR |
|---|---|---|
| **YouTube Music (`Streaming → YT Music`)** | Personal **Quick Picks**, **Liked Music**, **Playlists**, **Search**, **Endless Radio**, **Offline Cache** & **Sync Daily Mix** (AAC 128 M4A or Opus 160 Ogg), 1-tap Saved IP / Hotspot `.43.1` presets, auto `http://` & `:8765`, and instant SD playback via free companion bridge (`sonix-ytm-bridge`). | [Wiki](wiki/YouTube-Music.md) |
| **Fix USB DAC Timings (`EBUSY`)** | Fixes `Device or resource busy` on `13500000.otg_new` and unreliable Windows USB DAC detection — connects reliably on first plug-in. | [Wiki](wiki/USB-DAC-Fix.md) · [PR #249](https://github.com/Tartarus6/sonix-player/pull/249) |
| **USB DAC EQ / PEQ / MSEB** | Full DSP active in USB DAC mode by default (`[usb] dac_dsp = true`, DSD bypassed) with direct EQ/PEQ buttons. Credits: **@CookieCaptainD**. | [Wiki](wiki/USB-DAC-EQ.md) · [PR #141](https://github.com/Tartarus6/sonix-player/pull/141) |
| **Plex Music Mini-App** | Free `plex.tv` PIN login (no `streaming-keys.ini`), Plex Gold Hub, direct **`Change Library`**, `Previous`/`Next Page` pagination (10,000+ tracks), 80-track `Library Radio`, async buffering, and fixed bidirectional **SD card ↔ Plex** playback. | [Wiki](wiki/Plex-Music.md) · [PR #248](https://github.com/Tartarus6/sonix-player/pull/248) |
| **SonixWeb** | Built-in Wi-Fi web music player & file manager with QR pairing, tracks, lyrics, and format info. | [Wiki](wiki/SonixWeb.md) |
| **Listening Stats** | Local on-device "Wrapped" stats in `More → Stats`: KPI cards and Top 5 Artists / Albums / Tracks from SQLite. | Included in `v1.3.0+` |

## Ready for Testing (Untested — Testers Welcome!)

Ported from **[@thwonp/sonix-plorp](https://github.com/thwonp/sonix-plorp)** (with full attribution) and compiled/ABI-verified for live community testing:

| Feature | Summary | Docs |
|---|---|---|
| **Jellyfin** | Live browsing, Quick Connect or password login, LAN + away/Tailnet addresses, and favorites sync. | [Wiki](wiki/Media-Servers-and-Tailscale.md) |
| **Offline Downloads (`msrvdl`)** | Background download queue saving Jellyfin & Plex music into `<SD>/Music/<Jellyfin\|Plex>/...` with `.tags` and `cover.jpg`. | [Wiki](wiki/Media-Servers-and-Tailscale.md) |
| **Audiobookshelf** | Live browsing, downloads to `<SD>/Audiobooks`, two-way progress sync (`abs_sync.tsv`), and dual LAN/Tailnet addresses. | [Wiki](wiki/Media-Servers-and-Tailscale.md) |
| **Tailscale** | Userspace networking + HTTP `CONNECT` proxy tunnel (`Wireless → Tailscale`) for remote access to Plex, Jellyfin, and Audiobookshelf. Downloads `tailscaled` (~18 MB) only when enabled. | [Wiki](wiki/Media-Servers-and-Tailscale.md) |
| **HiBy R3 Pro II Firmware** | `r3proii.upt` packed from official `r3proii_original.upt` — awaiting physical device confirmation. | [Release v1.4.2](https://github.com/baiceanubogdan/SonixPlus/releases/tag/v1.4.2) |

---

## Quick Start — What to Download

Download from **[Latest Release (`v1.4.2`)](https://github.com/baiceanubogdan/SonixPlus/releases/latest)**:

| File | Needed for | Notes |
|---|---|---|
| **`r1.upt`** | **HiBy R1** full firmware | Preserves `/usr/data` settings. Tested on hardware. |
| **`r3proii.upt`** | **HiBy R3 Pro II** full firmware | *Untested — testers welcome!* |
| **`sonix_player`** | Binary-only / SD dev boot | Shared R1 & R3 Pro II binary (`check-abi: no symbol beyond glibc 2.22.`). |
| **`sonix-ytm-bridge.zip`** | **YouTube Music** companion bridge | Clean, secret-free Python bridge + Termux, Windows watchdog & Docker scripts. |

### Install on Player
1. **Firmware (`.upt`):** Verify MD5 → copy to SD card root → **Safely Remove / Eject** → **Settings → System → Update firmware → From SD card**.
2. **Binary only (safe test, no flash):** Copy `sonix_player` to SD root → enable **Settings → Developer options → SD dev boot** → reboot *(or replace `/usr/bin/sonix_player` via ADB/SSH + `chmod +x`)*.

### Run YouTube Music in 3 Steps
1. Extract `sonix-ytm-bridge.zip` on your **Android phone (Termux)**, **Windows PC**, or **Docker host** and run the setup script ([full guide in Wiki](wiki/YouTube-Music.md#hosting-methods)).
2. Create `browser.json` using the Incognito method ([step-by-step in Wiki](wiki/YouTube-Music.md#authentication-browserjson--oauthjson)) and start the bridge.
3. On HiBy R1: **Streaming → YT Music → Connect Bridge** → enter your phone/PC **IP only** (`http://` and `:8765` are added automatically) + Token (if enabled) → tap **OK** and press play!

> [!NOTE]
> Custom dev `.upt` images do not bundle the upstream private `streaming-keys.bin`. Tidal, Qobuz, Podcasts, and Last.fm remain off unless you provide your own `streaming-keys.ini` via `[streaming] keys_file = /mnt/sd_0/streaming-keys.ini` in `/usr/data/device_config.ini`.

---

## Screenshots

### Plex Music (HiBy R1)
<table>
  <tr>
    <td><img src="assets/screenshots/plex-streaming-grid.png" width="160" alt="Streaming Grid"/></td>
    <td><img src="assets/screenshots/plex-pin-login.png" width="160" alt="PIN Login"/></td>
    <td><img src="assets/screenshots/plex-hub-top.png" width="160" alt="Plex Hub"/></td>
    <td><img src="assets/screenshots/plex-album-detail.png" width="160" alt="Album Detail"/></td>
    <td><img src="assets/screenshots/plex-hub-prefs.png" width="160" alt="Preferences"/></td>
  </tr>
</table>

### SonixWeb (HiBy R1 + Browser)
<table>
  <tr>
    <td><img src="assets/screenshots/r1-wireless-menu.png" width="160" alt="Wireless Menu"/></td>
    <td><img src="assets/screenshots/r1-sonixweb-qr.png" width="160" alt="SonixWeb QR"/></td>
    <td><img src="assets/screenshots/web-tracks.png" width="180" alt="Web Tracks"/></td>
    <td><img src="assets/screenshots/web-lyrics.png" width="180" alt="Web Lyrics"/></td>
    <td><img src="assets/screenshots/web-formats.png" width="180" alt="Web Formats"/></td>
  </tr>
</table>

---

## Documentation (Wiki)

- **[Home](wiki/Home.md)** — Overview and release summary.
- **[YouTube Music](wiki/YouTube-Music.md)** — Quick start, resource usage, all hosting methods (Termux, Windows watchdog, Docker, HTTPS tunnels), `browser.json` & `oauth.json` guides, architecture, 64 MB RAM budget, and **every bug caught & fixed**.
- **[USB DAC Fix](wiki/USB-DAC-Fix.md)** — `EBUSY` & Windows enumeration fix.
- **[USB DAC EQ / PEQ / MSEB](wiki/USB-DAC-EQ.md)** — DSP in USB DAC mode.
- **[Plex Music](wiki/Plex-Music.md)** — Setup, pagination, caching, and RAM footprint.
- **[SonixWeb](wiki/SonixWeb.md)** — Browser player & HTTP streaming server.
- **[Jellyfin, Offline Downloads, Audiobookshelf & Tailscale](wiki/Media-Servers-and-Tailscale.md)** — Self-hosted media & remote access.

---

## Credits

- **[Tartarus6/sonix-player](https://github.com/Tartarus6/sonix-player)** — Base SONIX Player firmware (`v1.3.4`).
- **[@thwonp](https://github.com/thwonp/sonix-plorp)** — Jellyfin, `msrv`/`msrvdl`, Audiobookshelf (`abs`/`abssync`), Tailscale tunnel, and icons.
- **[@CookieCaptainD](https://github.com/Tartarus6/sonix-player/pull/141)** — USB DAC EQ / PEQ / MSEB (`#141`).
- **`ytmusicapi` & `yt-dlp`** — Powering the free `sonix-ytm-bridge` companion server.
