# SonixPlus

Community firmware enhancements for **SONIX Player** on **HiBy R1** and **HiBy R3 Pro II** (`MIPS32r2`, `glibc 2.22`, LVGL 9.6.0).

> [!IMPORTANT]
> **HiBy R1:** Tested and verified daily on hardware (`r1.upt` & `sonix_player`).
> **HiBy R3 Pro II:** Built from the official `r3proii_original.upt` base (`r3proii.upt` & shared `sonix_player`), **UNTESTED on physical R3 Pro II hardware — testers welcome & feedback appreciated!**

> [!NOTE]
> Custom dev `.upt` images do not bundle the upstream private `streaming-keys.bin` file. Tidal, Qobuz, Podcasts, and Last.fm stay disabled unless you provide your own `streaming-keys.ini` via `[streaming] keys_file = /mnt/sd_0/streaming-keys.ini` in `/usr/data/device_config.ini`. **Plex, Jellyfin, Audiobookshelf, Tailscale, Radio, SonixWeb, USB DAC features, and Listening Stats require zero private keys.**

---

## Features (ordered by relevance)

### Tested on HiBy R1
1. **Fix USB DAC Timings & `EBUSY` Re-Enumeration** — Standalone upstream fix ([PR #249](https://github.com/Tartarus6/sonix-player/pull/249)) resolving `Device or resource busy` on `13500000.otg_new` and unreliable Windows USB DAC detection. Enumerates reliably on the first plug-in.
   - Wiki: [USB DAC Fix](wiki/USB-DAC-Fix.md)
2. **USB DAC EQ / PEQ / MSEB** — Full DSP processing (EQ, PEQ, MSEB) active in USB DAC mode by default (`[usb] dac_dsp = true`), DSD bypassed, with direct EQ/PEQ corner buttons.
   - Credits: **[@CookieCaptainD](https://github.com/Tartarus6/sonix-player/pull/141)** (upstream PR #141) · Wiki: [USB DAC EQ](wiki/USB-DAC-EQ.md)
3. **Plex Music Mini-App** — Native lightweight Plex client with free `plex.tv` PIN login (`HTTP/1.1`), Plex Gold Hub (*Recently Added*, *All Tracks (A-Z)*, *Recently Played*, *Albums*, *Artists*, *Playlists*, *Library Radio*, *Most Played Mix*, *Genres*, *Moods*), **direct `Change Library` button**, true `Previous`/`Next Page` pagination for 10,000+ track libraries, 80-track active-library shuffle, async non-blocking buffering, and fixed bidirectional **SD card ↔ Plex** playback switching.
   - Upstream: [PR #248](https://github.com/Tartarus6/sonix-player/pull/248) · Wiki: [Plex Music](wiki/Plex-Music.md)
4. **SonixWeb (Local Web Music Player & Manager)** — Built-in web interface served over Wi-Fi from your DAP (tracks, lyrics, formats, QR code pairing).
   - Wiki: [SonixWeb](wiki/SonixWeb.md)
5. **Listening Stats (`More → Stats`)** — On-device "Wrapped" style statistics: 2×2 KPI cards and Top 5 Artists / Albums / Tracks aggregated safely from local SQLite (`PLAY_COUNTS`, `MEDIA_TABLE`, `FAVOURITES`).
6. **Curated 24/7 House Radio List (`radio.txt`)** — Ready-to-use `radio.txt` stream list grouped by genre for `Streaming → Radio → Custom` (no account/keys needed).

### Ready for Testing (Untested / Testers Welcome!)
7. **Jellyfin Music (`Streaming → Jellyfin`)** — Live browsing, Quick Connect or password login, home + away/Tailnet addresses, and shared `msrv` playback/favorites sync.
   - Credits: **[@thwonp](https://github.com/thwonp/sonix-plorp)** · Wiki: [Jellyfin, Downloads, Audiobookshelf & Tailscale](wiki/Media-Servers-and-Tailscale.md)
8. **Offline Media Server Downloads (`msrvdl`)** — Background download queue saving Jellyfin/Plex tracks, albums, and playlists to `<SD>/Music/<Jellyfin|Plex>/<artist>/<album>/NN <title>.<ext>` with `.tags`, `cover.jpg`, and `.msrv-downloads.tsv`.
   - Credits: **[@thwonp](https://github.com/thwonp/sonix-plorp)** · Wiki: [Jellyfin, Downloads, Audiobookshelf & Tailscale](wiki/Media-Servers-and-Tailscale.md)
9. **Audiobookshelf (`Streaming → Audiobookshelf`)** — Live library browsing, downloads to `<SD>/Audiobooks`, two-way progress sync (`abs_sync.tsv`), and dual home/Tailnet server addresses. Single-line tile label formatted to fit cleanly.
   - Credits: **[@thwonp](https://github.com/thwonp/sonix-plorp)** · Wiki: [Jellyfin, Downloads, Audiobookshelf & Tailscale](wiki/Media-Servers-and-Tailscale.md)
10. **Tailscale (`Wireless → Tailscale`)** — Userspace networking + HTTP `CONNECT` proxy tunnel integrated into `http.c` so Plex, Jellyfin, and Audiobookshelf work remotely away from home. `tailscaled` (~18 MB) downloads on first enable into `/usr/data/tailscale` (SHA-256 verified) so firmware `.upt` size stays minimal.
    - Credits: **[@thwonp](https://github.com/thwonp/sonix-plorp)** · Wiki: [Jellyfin, Downloads, Audiobookshelf & Tailscale](wiki/Media-Servers-and-Tailscale.md)
11. **HiBy R3 Pro II Firmware (`r3proii.upt`)** — Packed from official `r3proii_original.upt`; **untested on physical R3 Pro II hardware.**

---

## Screenshots

### Plex Music (HiBy R1)
![Streaming Grid](assets/screenshots/plex-streaming-grid.png)
![PIN Login](assets/screenshots/plex-pin-login.png)
![Plex Hub](assets/screenshots/plex-hub-top.png)
![Album Detail](assets/screenshots/plex-album-detail.png)
![Preferences](assets/screenshots/plex-hub-prefs.png)

### SonixWeb (HiBy R1 + Browser)
![Wireless Menu](assets/screenshots/r1-wireless-menu.png)
![SonixWeb QR](assets/screenshots/r1-sonixweb-qr.png)
![Web Tracks](assets/screenshots/web-tracks.png)
![Web Lyrics](assets/screenshots/web-lyrics.png)
![Web Formats](assets/screenshots/web-formats.png)

---

## Installation

1. Download from the **[Latest Release](https://github.com/baiceanubogdan/SonixPlus/releases/latest)**:
   - **`r1.upt`** — Full firmware image for **HiBy R1** (preserves `/usr/data` settings)
   - **`r3proii.upt`** — Full firmware image for **HiBy R3 Pro II** *(untested — testers welcome!)*
   - **`sonix_player`** — Standalone binary for both devices (built-in English UI fallbacks included)
2. **Firmware update (`.upt`):**
   - Verify the MD5 checksum listed on the release page.
   - Copy `r1.upt` (or `r3proii.upt`) to the root of a FAT32/exFAT SD card.
   - Use **Safely Remove / Eject** on PC, insert into the player, and run the system update.
3. **Binary-only update:**
   - Replace `/usr/bin/sonix_player` via ADB/SSH, run `chmod +x /usr/bin/sonix_player`, and reboot.

---

## Credits & Upstream PRs

- **[@thwonp](https://github.com/thwonp/sonix-plorp)** — Jellyfin, `msrv`/`msrvdl` offline downloads, `msrvsync`, Audiobookshelf (`abs`/`abssync`), Tailscale userspace tunnel, and icons.
- **[@CookieCaptainD](https://github.com/Tartarus6/sonix-player/pull/141)** — USB DAC EQ / PEQ / MSEB (`#141`).
- **Upstream PRs on `Tartarus6/sonix-player`:**
  - [PR #249](https://github.com/Tartarus6/sonix-player/pull/249) — Fix USB DAC timings & `EBUSY` re-enumeration
  - [PR #248](https://github.com/Tartarus6/sonix-player/pull/248) — Plex Music mini-app, SD/Plex switching fix, pagination & direct `Change Library`
