# SonixWeb

A standalone, self-hosted **browser music player & HTTP audio streaming server**
for **Sonix Player** — browse, filter, search, read synced lyrics, manage
favourites/queue, and stream your microSD library in any phone or desktop
browser over local Wi-Fi, with **no companion app required**.

> [!IMPORTANT]
> - **Tested ONLY on: HiBy R1** (`MIPS32r2`, `glibc 2.22` ABI verified). Not yet tested on HiBy R3 Pro II.
> - **Base firmware version:** **Sonix Player `v1.3.4`** (upstream commit [`ca8793a`](https://github.com/Tartarus6/sonix-player/commit/ca8793a)).
> - **Related issue:** [Tartarus6/sonix-player#236](https://github.com/Tartarus6/sonix-player/issues/236).

---

## Screenshots

### On HiBy R1
| Wireless menu (`SonixWeb` tile) | SonixWeb page (live QR code & URLs) |
|---|---|
| <img src="assets/screenshots/r1-wireless-menu.png" width="240" alt="Wireless menu with SonixWeb tile" /> | <img src="assets/screenshots/r1-sonixweb-qr.png" width="240" alt="SonixWeb page with QR code" /> |

### Browser Player (Web UI)
| Tracks view | Formats filter tab | Lyrics modal |
|---|---|---|
| <img src="assets/screenshots/web-tracks.png" width="280" alt="SonixWeb Tracks view" /> | <img src="assets/screenshots/web-formats.png" width="280" alt="SonixWeb Formats tab" /> | <img src="assets/screenshots/web-lyrics.png" width="280" alt="SonixWeb Lyrics modal" /> |

---

## Downloads & What's Included

All prebuilt files are available on the **[v1.0.0 Release](https://github.com/baiceanubogdan/sonixweb/releases/tag/v1.0.0)**:

| File | Size | What it is |
|---|---|---|
| **`sonix_player`** | `10.5 MB` | Ready-to-test MIPS32r2 binary (**no reflash required**, recommended for testing). |
| **`r1.upt`** | `44 MB` | Full custom firmware image for **HiBy R1 ONLY** (built from `v1.3.4` + SonixWeb + Wireless scroll fix). |
| **`sonixweb-source.zip`** | `~198 KB` | Complete standalone source package (C backend/GUI, web UI, icons, generator scripts, `sonixweb.patch`, docs). |

> [!WARNING]
> **`r1.upt` is for HiBy R1 ONLY.** Never flash it on a HiBy R3 Pro II — the recovery updater does not check which device it is given.
> - Verified on HiBy R1: `r1.upt` preserves device settings (repacked with Unix `LF` line endings across all init/Wi-Fi scripts). If you repack firmware from a Windows checkout yourself, strip CRLF from **all** scripts (not only `*.sh`), especially `assets/R1/etc/init.d/S21mount_ubifs` and `assets/R1/usr/bin/wlbt-wifi`.
> - `r1.upt` does **not** bundle `streaming-keys.bin`, so Tidal, Qobuz, Podcasts, and Last.fm are disabled in this custom dev image.

---

## How to Install

### Option 1 — Safe Test Without Reflashing (Recommended)
Requires **Sonix Player `v1.3.3+`** (tested on **`v1.3.4`**) and a **FAT32** microSD card:

1. Download **`sonix_player`** from the [v1.0.0 Release](https://github.com/baiceanubogdan/sonixweb/releases/tag/v1.0.0).
2. Copy `sonix_player` to the **root of your microSD card** (e.g. `E:\sonix_player`, not inside a subfolder).
3. On your HiBy R1: **Settings → System → About** → tap **Build** repeatedly to unlock **Developer options**.
4. Go to **Settings → Developer options** → enable **SD dev boot**.
5. Reboot the player.
6. Connect to Wi-Fi (or your phone's Personal Hotspot — zero mobile data is used), go to **Wireless → SonixWeb** (or use the **Control Centre** button), and toggle it **ON**.
7. Scan the **QR code** on screen, or open:
   - `http://sonixweb.local` (iOS, macOS, Windows 10/11)
   - `http://<player-ip>` (works on Android too; append `:7808` if Wi-Fi Transfer is using port `80`).

> **Revert anytime:** disable *SD dev boot* or delete/rename `sonix_player` on the microSD card and reboot.

### Option 2 — Full Firmware Flash (`r1.upt`, HiBy R1 ONLY)
1. Charge your HiBy R1 **above 30%**.
2. Download **`r1.upt`** from the [v1.0.0 Release](https://github.com/baiceanubogdan/sonixweb/releases/tag/v1.0.0).
3. Copy `r1.upt` to the **root of your microSD card**.
4. On your HiBy R1: **Settings → System → Update firmware → From SD card**.
5. Let the update finish and reboot automatically.

---

## What's Inside This Repository

```text
sonixweb/
├── README.md                  # Documentation (this file)
├── TODO.md                    # Planned features & roadmap
├── LICENSE                    # Original license (from Tartarus6/sonix-player)
├── sonixweb.patch             # Minimal hook patch for upstream v1.3.4 (5 files)
├── assets/icons/
│   ├── sonixweb.png           # Wireless menu tile icon (112x112)
│   └── sonixweb-icon-page.png # SonixWeb settings page icon (200x200)
├── src/
│   ├── system/remote/
│   │   ├── sonixweb.h / .c    # HTTP/1.1 server, Range streaming, mDNS, SQLite, lyrics, thumbs
│   │   └── sonixweb_web.h     # Generated single-file web UI header
│   └── gui/wireless/
│       ├── sonixweb.h / .c    # LVGL settings page (toggle, live QR code, URLs)
│       └── sonixweb_icons.c   # LVGL ARGB8888 icons (menu 112x112, page 200x200, quick 46x46)
├── tools/
│   ├── gen_sonixweb_icons.py  # 4x-supersampled procedural icon generator
│   └── sonixweb_to_c.py       # Converts web/sonixweb.html -> sonixweb_web.h
└── web/
    └── sonixweb.html          # Single-file responsive web player (English, zero CDN)
```

---

## Features

- **Bit-exact HTTP audio streaming** (`/api/stream`) with full `Range` / `206 Partial Content` / `416` / `HEAD` support (native iOS Safari seeking and >2 GB file support).
- **Modern, centered Adwaita-dark UI** matching Sonix Player's palette and dynamic accent color, with zero external CDNs or web fonts.
- **Dedicated `Formats` tab** with checkboxes and live track counts per file extension:
  - Most common: `.mp3`, `.flac`, `.wav`, `.m4a`, `.aac`, `.ogg`, `.opus`
  - Other & archive: `.aiff`, `.aif`, `.caf`, `.mp4`, `.m4b`, `.wv`, `.wvc`, `.ape`, `.dsf`, `.dff`
  - Includes *Browser playable*, *Clear*, and *View matching tracks* buttons; saved in `localStorage`.
  - Unsupported browser codecs (`.dsf`, `.dff`, `.ape`, `.wv`, `.wvc`) are flagged and offer one-click download (`&download=1`).
- **Library filters & sorting**: search, quality (`Hi-Res`, `Lossless`, `Lossy`), genre dropdown, sort by Title / Artist / Album / Year / Recently Added / Track # / Duration, plus Asc/Desc toggle.
- **Fast on large libraries (100+ GB)**:
  - Server-side pagination + infinite scroll (`IntersectionObserver`)
  - Persistent read-only SQLite handle (`db_get_readonly()`, auto-reopens when `library.db` changes)
  - Cached `/api/formats` counts
  - On-the-fly JPEG thumbnail resizing (`&max=140` / `&max=280`) via `art_shrink_to_jpeg()` with `ETag` / `304 Not Modified` / `Cache-Control: max-age=86400`
- **Synced LRC & plain lyrics** (`/api/lyrics`) via `lyrics_load()` with real-time highlight, auto-scroll, and click-to-seek.
- **Full-screen Now Playing modal** + `MediaSession` lock-screen metadata & scrubbing (`seekto` + `setPositionState`).
- **Queue management**: `Play next` button on tracks, queue reordering (`↑`/`↓` + drag-and-drop), next-track preload, persistent queue/shuffle/repeat (`localStorage`).
- **Sleep timer** (`Off`, `15 / 30 / 45 / 60 min`, `End of track`) with live countdown badge.
- **Favourites toggle** (`POST /api/favourite`) persisted directly in the player's `FAVOURITES` SQLite table.
- **PWA / Add to Home Screen** (`/manifest.json` + `/icon.svg`).
- **Desktop keyboard shortcuts**: `Space` (play/pause), `←`/`→` (seek ±5s), `Shift+←`/`Shift+→` (prev/next), `/` (search), `L` (lyrics), `M` (mute), `Esc` (close modal).
- **Quick `Scan` & `Transfer` buttons** in the topbar (`Scan` triggers `library_scan_start()`; `Transfer` opens Wi-Fi Transfer on port `4399`).
- **On-device integration**:
  - Dedicated **SonixWeb** tile in **Wireless** with scrolling enabled so all 7 tiles (including **DLNA**) remain accessible
  - Custom glassmorphism cyan-blue globe icons (`menu`, `page`, and Control Centre)
  - **Control Centre** toggle button (`QP_BTN_SONIXWEB`: tap to toggle, long-press to open page)
  - **Live QR code** on the SonixWeb page (`lv_qrcode`)
  - Standalone **`sonixweb.local` mDNS responder** bound to the `wlan0` IP + optional **port `80`** listener (falls back to `:7808` when Wi-Fi Transfer uses port `80`)

---

## Architecture: Zero-Conflict Isolation

SonixWeb runs on its own port (`7808`, plus optional `80` when free), its own
config key (`[wireless] sonixweb`), and its own files — leaving `sonixlink.c`,
`sonixlink.h`, `wifitransfer.c`, `Makefile`, `FEATURES.md`, and language `.ini`
files untouched.

### Minimal upstream hooks (in `sonixweb.patch`)
1. `sonix-player/src/main.c` — `sonixweb_set_db_path(db_path)`, `sonixweb_init()`
2. `sonix-player/src/gui/shell/gui.c` — `sonixweb_screen`, `sonixweb_page_init(cfg)`, back-swipe list
3. `sonix-player/src/gui/wireless/wireless.c` — `SonixWeb` menu tile + `gridpage_set_scrolling(grid)`
4. `sonix-player/src/gui/shell/quickpanel.h` / `.c` — `QP_BTN_SONIXWEB` Control Centre button

---

## HTTP API Reference

All endpoints include `Access-Control-Allow-Origin: *`.

| Method | Endpoint | Description |
|---|---|---|
| `GET`/`HEAD` | `/` or `/index.html` | Single-file SonixWeb browser player |
| `GET` | `/manifest.json` | PWA web app manifest |
| `GET` | `/icon.svg` | Vector app icon / favicon |
| `GET` | `/api/info` | Device name, accent hex, indexed track count, port |
| `GET` | `/api/ping` | Health check (`ok`) |
| `GET` | `/api/tracks` | Paginated `MEDIA_TABLE` query (`offset`, `limit`, `q`, `album`, `artist`, `genre`, `ext`, `quality`, `sort`, `dir`) |
| `GET` | `/api/albums` | Paginated album summary (`offset`, `limit`, `q`) |
| `GET` | `/api/artists` | Paginated artist summary (`offset`, `limit`, `q`) |
| `GET` | `/api/genres` | Paginated genre summary (`offset`, `limit`, `q`) |
| `GET` | `/api/formats` | Track counts per audio extension (cached) |
| `GET` | `/api/favourites` | Starred tracks from `FAVOURITES` |
| `POST` | `/api/favourite?path=...&name=...&artist=...` | Toggle a track in `FAVOURITES` |
| `GET` | `/api/playlists` | All `M3U_*` playlists with track counts |
| `GET` | `/api/playlist?name=...` | Tracks inside one playlist |
| `GET` | `/api/browse?path=...` | Directory browser confined under `card_root` |
| `GET`/`HEAD` | `/api/cover?path=...&max=N` | Sidecar cover image (optional JPEG resize + `ETag`) |
| `GET`/`HEAD` | `/api/art?path=...&max=N` | Embedded/sidecar artwork (optional JPEG resize + `ETag`) |
| `GET` | `/api/lyrics?path=...&title=...` | Synced LRC or plain lyrics (`.lrc`, embedded, `.txt`) |
| `GET`/`HEAD` | `/api/stream?path=...` | Audio stream with `Range` / `206` / `416` / `Accept-Ranges: bytes` (`&download=1` for attachment) |
| `GET` | `/api/scan` | Starts a background library scan |

---

## Applying to Upstream & Building from Source

```bash
git clone https://github.com/Tartarus6/sonix-player.git
cd sonix-player
# Copy assets/, src/, tools/, web/ from this repo into sonix-player/
git apply /path/to/sonixweb.patch

# Host simulator (PC preview; SonixWeb auto-starts ON in HOST_BUILD)
cd sonix-player
make host -j$(nproc)
SONIX_SD_ROOT=/path/to/music ./sonix_player_host

# Target binary (HiBy R1 / R3 Pro II MIPS32r2)
make target -j$(nproc)

# Regenerate web header after editing web/sonixweb.html
python3 tools/sonixweb_to_c.py

# Regenerate LVGL icons after editing tools/gen_sonixweb_icons.py
python3 tools/gen_sonixweb_icons.py
```

---

## Audio Quality Note
`/api/stream` serves the **exact raw bytes** of each file from the microSD card — zero transcoding, zero compression. Playback quality is limited only by the client browser/OS audio mixer (e.g. resampling or Bluetooth codec).

## Roadmap
See [TODO.md](TODO.md) (including planned **HiBy Hotspot / SoftAP** mode so no router is needed, and optional **File Upload/Manager** tab without modifying `wifitransfer.c`).

## Credits & License
Based on **[Tartarus6/sonix-player](https://github.com/Tartarus6/sonix-player)** `v1.3.4` (commit `ca8793a`), keeping its original [LICENSE](LICENSE).
