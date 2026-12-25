# SonixWeb — Browser Music Player for Sonix Player

> **Base Firmware Version:** **Sonix Player `v1.3.4`** (upstream commit [`ca8793a`](https://github.com/Tartarus6/sonix-player/commit/ca8793a))
> **Related Upstream Issue:** [Tartarus6/sonix-player#236](https://github.com/Tartarus6/sonix-player/issues/236)
> **Tested Device:** HiBy R1 (MIPS32r2, glibc 2.22 ABI verified)

**SonixWeb** is a standalone, self-hosted browser music player and HTTP audio
streaming server for **Sonix Player** (HiBy R1 & HiBy R3 Pro II).

Browse, filter, search, read synced lyrics, manage favourites/queue, and stream
your player's microSD library in any phone or desktop browser (iOS Safari,
Android Chrome, macOS, Windows, Linux) over local Wi-Fi — **no companion app
required**.

---

## Features

- **Bit-exact HTTP audio streaming** (`/api/stream`) with full `Range` / `206 Partial Content` / `416` / `HEAD` support (works natively with iOS Safari seeking and large >2 GB files).
- **Modern, centered Adwaita-dark UI** matching Sonix Player's palette and dynamic accent color, with zero external CDNs or web fonts.
- **Dedicated `Formats` tab** with checkboxes and live track counts per file extension:
  - Most common: `.mp3`, `.flac`, `.wav`, `.m4a`, `.aac`, `.ogg`, `.opus`
  - Other & archive: `.aiff`, `.aif`, `.caf`, `.mp4`, `.m4b`, `.wv`, `.wvc`, `.ape`, `.dsf`, `.dff`
  - Includes *Browser playable*, *Clear*, and *View matching tracks* actions; preferences saved in `localStorage`.
  - Unsupported browser codecs (`.dsf`, `.dff`, `.ape`, `.wv`, `.wvc`) display a warning badge and offer one-click download (`&download=1`).
- **Player-style library filtering & sorting**: search, quality (`Hi-Res`, `Lossless`, `Lossy`), genre dropdown, sort by Title / Artist / Album / Year / Recently Added / Track # / Duration, plus Asc/Desc toggle.
- **Large-library performance**:
  - Server-side pagination + infinite scroll (`IntersectionObserver`)
  - Persistent read-only SQLite connection (`db_get_readonly()`, auto-reopens on scan/DB replace)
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
  - Separate **SonixWeb** tile in the **Wireless** menu with custom glassmorphism blue-cyan globe icons (`112×112` menu, `200×200` page, `46×46` Control Centre)
  - **Control Centre** round toggle button (`QP_BTN_SONIXWEB`: tap to toggle, long-press to open page)
  - **Live QR code** on the SonixWeb page (`lv_qrcode`) for instant phone access
  - Standalone **`sonixweb.local` mDNS responder** + optional **port `80`** listener (falls back to `:7808` when Wi-Fi Transfer uses port `80`)

---

## Architecture: Zero-Conflict Isolation

SonixWeb runs on its own port (`7808`, plus optional `80` when free), its own
config key (`[wireless] sonixweb`), and its own files — leaving `sonixlink.c`,
`sonixlink.h`, `wifitransfer.c`, `Makefile`, `FEATURES.md`, and language `.ini`
files untouched.

### Minimal upstream hook surface
1. `sonix-player/src/main.c` — `sonixweb_set_db_path(db_path)`, `sonixweb_init()`
2. `sonix-player/src/gui/shell/gui.c` — `sonixweb_screen`, `sonixweb_page_init(cfg)`, back-swipe list
3. `sonix-player/src/gui/wireless/wireless.c` — `SonixWeb` menu tile
4. `sonix-player/src/gui/shell/quickpanel.h` / `.c` — `QP_BTN_SONIXWEB` Control Centre button

### Standalone files
| File | Purpose |
|---|---|
| `sonix-player/src/system/remote/sonixweb.h` / `.c` | HTTP/1.1 server, Range streaming, mDNS, SQLite queries, lyrics, thumbnails, favourites |
| `sonix-player/src/gui/wireless/sonixweb.h` / `.c` | LVGL Wireless settings page (toggle, live QR code, URLs) |
| `sonix-player/src/gui/wireless/sonixweb_icons.c` | LVGL ARGB8888 icons (`menu` 112×112, `page` 200×200, `quick` 46×46) |
| `sonix-player/tools/gen_sonixweb_icons.py` | Procedural 4×-supersampled icon generator |
| `sonix-player/web/sonixweb.html` | Single-file responsive web player (English UI, zero CDN) |
| `sonix-player/tools/sonixweb_to_c.py` | Converts `web/sonixweb.html` into a C header |
| `sonix-player/src/system/remote/sonixweb_web.h` | Generated C header served directly from binary memory |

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

## Testing Safely on HiBy R1 (No Reflash!)

Requires **Sonix Player `v1.3.3+`** (tested on **`v1.3.4`**) and a **FAT32** microSD card:

1. Download **`sonix_player`** from the [Releases](../../releases/latest) page.
2. Copy `sonix_player` to the **root of your microSD card** (e.g. `E:\sonix_player`).
3. On your HiBy R1: **Settings → System → About** → tap **Build** repeatedly to unlock **Developer options**.
4. Go to **Settings → Developer options** → enable **SD dev boot**.
5. Reboot the player.
6. Connect to Wi-Fi (or your phone's Personal Hotspot — zero mobile data used), go to **Wireless → SonixWeb**, and toggle it **ON**.
7. Scan the **QR code** on screen, or open `http://sonixweb.local` / `http://<ip>` (port `:7808` if Wi-Fi Transfer is using port `80`).

> **Revert anytime:** turn off *SD dev boot* or delete/rename `sonix_player` on the microSD card and reboot.

### Building `r1.upt` (Optional Full Firmware)
Because the stock HiBy firmware cannot be redistributed here, download the official stock R1 `.upt` from HiBy as `sonix-packer/r1_original.upt`, copy the built `sonix_player` into `sonix-packer/`, and run:
```bash
cd sonix-packer
./sonix_firmware_packer.sh
```
> ⚠️ **Never** flash `r3proii.upt` on an R1 or vice versa.

---

## Applying to Upstream `Tartarus6/sonix-player`

Copy the standalone files (`assets/`, `src/`, `tools/`, `web/`) into `sonix-player/`
inside a clone of `Tartarus6/sonix-player` (`v1.3.4` or newer), then apply the
tiny hook patch:

```bash
git clone https://github.com/Tartarus6/sonix-player.git
cd sonix-player
# Copy assets/, src/, tools/, web/ into sonix-player/
git apply /path/to/sonixweb.patch
```

## Building from Source (Linux / WSL Ubuntu)

```bash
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

---

## Roadmap
See [SONIXWEB_TODO.md](SONIXWEB_TODO.md) (including planned **HiBy Hotspot / SoftAP** mode so no router is needed, and optional **File Upload/Manager** tab without modifying `wifitransfer.c`).

## License & Credits
Based on [Tartarus6/sonix-player](https://github.com/Tartarus6/sonix-player) `v1.3.4`, keeping its original [LICENSE](LICENSE).
