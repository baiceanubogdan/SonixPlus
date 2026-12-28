# SonixPlus

Community firmware enhancements for **SONIX Player** on **HiBy R1** and **HiBy R3 Pro II** (`MIPS32r2`, `glibc 2.22`, LVGL 9.6.0).

> [!IMPORTANT]
> **HiBy R1:** Tested and verified daily on hardware (`r1.upt` & `sonix_player`).
> **HiBy R3 Pro II:** Built from official `r3proii_original.upt` (`r3proii.upt` & shared `sonix_player`) — **UNTESTED on physical R3 Pro II hardware (testers welcome!).**

---

## Features (Tested on HiBy R1)

Ordered from most relevant to least relevant:

| Feature | Summary | Docs & PR |
|---|---|---|
| **Fix USB DAC Timings (`EBUSY`)** | Fixes `Device or resource busy` on `13500000.otg_new` and unreliable Windows USB DAC detection — connects reliably on first plug-in. | [Wiki](wiki/USB-DAC-Fix.md) · [PR #249](https://github.com/Tartarus6/sonix-player/pull/249) |
| **USB DAC EQ / PEQ / MSEB** | Full DSP active in USB DAC mode by default (`[usb] dac_dsp = true`, DSD bypassed) with direct EQ/PEQ buttons. Credits: **@CookieCaptainD**. | [Wiki](wiki/USB-DAC-EQ.md) · [PR #141](https://github.com/Tartarus6/sonix-player/pull/141) |
| **Plex Music Mini-App** | Free `plex.tv` PIN login (no `streaming-keys.ini`), Plex Gold Hub, direct **`Change Library`**, `Previous`/`Next Page` pagination (10,000+ tracks), 80-track `Library Radio`, async buffering, and fixed bidirectional **SD card ↔ Plex** playback. | [Wiki](wiki/Plex-Music.md) · [PR #248](https://github.com/Tartarus6/sonix-player/pull/248) |
| **SonixWeb** | Built-in Wi-Fi web music player & file manager with QR pairing, tracks, lyrics, and format info. | [Wiki](wiki/SonixWeb.md) |
| **Listening Stats** | Local on-device "Wrapped" stats in `More → Stats`: KPI cards and Top 5 Artists / Albums / Tracks from SQLite. | Included in `v1.3.0` |

## Ready for Testing (Untested — Testers Welcome!)

Ported from **[@thwonp/sonix-plorp](https://github.com/thwonp/sonix-plorp)** (with full attribution) and compiled/ABI-verified for live community testing:

| Feature | Summary | Docs |
|---|---|---|
| **Jellyfin** | Live browsing, Quick Connect or password login, LAN + away/Tailnet addresses, and favorites sync. | [Wiki](wiki/Media-Servers-and-Tailscale.md) |
| **Offline Downloads (`msrvdl`)** | Background download queue saving Jellyfin & Plex music into `<SD>/Music/<Jellyfin\|Plex>/...` with `.tags` and `cover.jpg`. | [Wiki](wiki/Media-Servers-and-Tailscale.md) |
| **Audiobookshelf** | Live browsing, downloads to `<SD>/Audiobooks`, two-way progress sync (`abs_sync.tsv`), and dual LAN/Tailnet addresses. | [Wiki](wiki/Media-Servers-and-Tailscale.md) |
| **Tailscale** | Userspace networking + HTTP `CONNECT` proxy tunnel (`Wireless → Tailscale`) for remote access to Plex, Jellyfin, and Audiobookshelf. Downloads `tailscaled` (~18 MB) only when enabled. | [Wiki](wiki/Media-Servers-and-Tailscale.md) |
| **HiBy R3 Pro II Firmware** | `r3proii.upt` packed from official `r3proii_original.upt` — awaiting physical device confirmation. | [Release v1.3.0](https://github.com/baiceanubogdan/SonixPlus/releases/tag/v1.3.0) |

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

## Installation

Download from **[Latest Release (`v1.3.0`)](https://github.com/baiceanubogdan/SonixPlus/releases/latest)**:

- **`r1.upt`** — Full **HiBy R1** firmware (preserves `/usr/data` settings)
- **`r3proii.upt`** — Full **HiBy R3 Pro II** firmware *(untested — testers welcome!)*
- **`sonix_player`** — Shared standalone binary (includes built-in English UI fallbacks)

1. **Firmware (`.upt`):** Verify MD5 → copy to SD card root → **Safely Remove / Eject** → run system update.
2. **Binary only:** Replace `/usr/bin/sonix_player` via ADB/SSH → `chmod +x /usr/bin/sonix_player` → reboot.

> [!NOTE]
> Custom dev `.upt` images do not bundle the upstream private `streaming-keys.bin`. Tidal, Qobuz, Podcasts, and Last.fm remain off unless you provide your own `streaming-keys.ini` via `[streaming] keys_file = /mnt/sd_0/streaming-keys.ini` in `/usr/data/device_config.ini`.

---

## Credits

- **[@thwonp](https://github.com/thwonp/sonix-plorp)** — Jellyfin, `msrv`/`msrvdl`, Audiobookshelf (`abs`/`abssync`), Tailscale tunnel, and icons.
- **[@CookieCaptainD](https://github.com/Tartarus6/sonix-player/pull/141)** — USB DAC EQ / PEQ / MSEB (`#141`).
