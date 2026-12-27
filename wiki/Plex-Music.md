# Plex Music Integration for SONIX Player

A standalone, **Plexamp-inspired mini-Plex music client** integrated directly into **SONIX Player** (`Streaming → plex`) — browse your own Plex Media Server music library, run local smart mixes/radio, save albums offline, search, favorite tracks, and stream bit-exact audio over Wi-Fi with **no Plex Pass and no `streamkeys.ini` required**.

> [!IMPORTANT]
> - **Tested on:** **HiBy R1** (`MIPS32r2`, `glibc 2.22` ABI verified).
> - **Artifacts:** `sonix_player` (~11 MB stripped, *SD dev boot*) and `r1.upt` (~44 MB, HiBy R1 only, repacked with Unix `LF` scripts to preserve device settings).
> - **Base:** Built on top of the existing `sonix-player` streaming infrastructure (`http.c`, `tls.c`, `json.c`, `streamturn.c`, `qobuzart.c`, `device_state.c`).

---

## Screenshots (HiBy R1)

| Streaming menu (`plex` tile) | PIN Link (`plex.tv/link`) | Plex Hub (Server & Library) |
| :---: | :---: | :---: |
| <img src="../assets/screenshots/plex-streaming-grid.png" width="220" alt="Streaming grid with plex tile" /> | <img src="../assets/screenshots/plex-pin-login.png" width="220" alt="Plex PIN login screen" /> | <img src="../assets/screenshots/plex-hub-top.png" width="220" alt="Plex Hub top" /> |

| Mixes & Preferences | Album Detail (`Mau P`, Play All / Offline) |
| :---: | :---: |
| <img src="../assets/screenshots/plex-hub-prefs.png" width="220" alt="Plex Hub mixes and preferences" /> | <img src="../assets/screenshots/plex-album-detail.png" width="220" alt="Plex Album Detail view" /> |

---

## Memory Footprint (Measured on MIPS32r2)

| Object | Code (`text`) | Static RAM (`bss`) |
| --- | ---: | ---: |
| `plex.o` | `23.5 KB` | `3.5 KB` |
| `plexcache.o` | `6.2 KB` | `9.6 KB` |
| `plexpage.o` | `28.9 KB` | `491.6 KB` |

---

## Features

- **No hidden keys / no password entry:** Uses the official **`plex.tv` PIN flow** (`POST /api/v2/pins` + polling). Only a per-device `X-Plex-Client-Identifier` and the resulting `X-Plex-Token` are stored under `[plex]` in `device_config.ini`.
- **Plex-branded mini-app:**
  - Matching **Streaming grid tile** (same card style, surface, radius, and typography as Tidal, Qobuz, Radio, and Podcasts) with a Plex gold (`#E5A00D`) chevron badge.
  - Dedicated Plex obsidian + gold (`#E5A00D`) UI inside the app, with header aligned to SONIX's native back button (`settingsrow_title` geometry).
- **Home Hub (Plexamp-style):**
  - Active **Server & Library** card with live connection badge (`LAN`, `DIRECT`, `ONLINE`, `SETUP`).
  - **Recently Added** horizontal album carousel with asynchronous cover thumbnails (`qobuzart`).
  - **Library** 2×2 grid: *Recently Played*, *Albums*, *Artists*, *Playlists*.
  - **Mixes & Radio** 2×2 grid (free on-device equivalents): *Library Radio*, *Most Played Mix*, *Genres*, *Moods*.
  - **Preferences:** Audio Quality selector (*Original / Direct Play*, *FLAC transcode*, *MP3 320*, *MP3 192*), Server & Library picker, Clear Plex Cache, Sign Out.
- **Album Detail Hero View:** Large cover art, metadata, **Play All** button, and **Offline** button (downloads the whole album into `.local/plex-cache`).
- **Real Audio Quality Badges:** Displays per-track format info (`FLAC 24/96`, `ALAC`, `MP3 320`, etc.) directly in track rows.
- **Favorites (★):** Per-track star toggle synced directly with Plex Media Server via `PUT /:/rate`.
- **Search:** On-screen SONIX themed keyboard with filter tabs (*Tracks*, *Albums*, *Artists*).
- **Now Playing Sidecars & Background Playback:**
  - Writes atomic `<audio>.tags` and `<audio_no_ext>.jpg` (480×480) sidecars so SONIX's *Now Playing* screen always shows exact Plex title, artist, album, and cover art (even for untagged files or growing downloads).
  - Playback runs in SONIX's global audio engine (`device_state` / `audio.c`), so leaving Plex for **Settings**, **EQ**, or **Volume** keeps music playing uninterrupted.
- **Automatic Next-Track Prefetch:** Waits for `streamturn_wait_idle()` and silently fetches track `index + 1` (plus sidecars) into `.local/plex-cache`.
- **Automatic Connection Fallback:** Stores up to `PLEX_CONN_MAX` server URIs (`LAN` HTTPS `*.plex.direct` → `LAN` HTTP → `REMOTE` HTTPS → `RELAY`). If a network error occurs, automatically tries alternate URIs and promotes the working one.
- **Smart Folder-Name Fallback:** When Plex groups untagged files under `[Unknown Album]` / `[Unknown Artist]`, extracts the parent directory name from `Media.Part.file` (e.g. `MAU P`).

---

## Do I Need Plex Pass?

**No.** Everything implemented here works with a **free `plex.tv` account** and **Plex Media Server (PMS)** running on your PC, NAS, or Raspberry Pi:

- Unlike Tidal or Qobuz, Plex streams **your own music library** (not a paid online catalog).
- Direct Play over local Wi-Fi (LAN) is free.
- Smart mixes (*Library Radio*, *Most Played*, *Genres*, *Moods*) and *Offline Save* are powered by free PMS endpoints + SONIX's local cache — no Plex Pass required.

---

## Architecture & Files

### New Files

| File | Purpose |
| --- | --- |
| `sonix-player/src/system/streaming/plex.h` / `.c` | Plex API client: PIN auth, server/library discovery, connection scoring & fallback, paginated browse/search, radio/mix/genre/mood endpoints, stream URL resolver (Direct Play & Universal Transcode), `/:/timeline`, `/:/rate`, folder-name fallback, quality badge formatter. |
| `sonix-player/src/system/streaming/plexcache.h` / `.c` | SD card cache in `.local/plex-cache` (1 GB LRU pruning), `.incompleto` markers, `streamturn` integration, atomic `.tags` + `.jpg` sidecar writer. |
| `sonix-player/src/gui/streaming/plexpage.h` / `.c` | LVGL 9.6 UI: Login PIN + guide, Server/Library picker, Home Hub, Album Detail hero view, reusable paginated list, Search with tabs, single-slot worker thread with `gui_post()` marshaling, next-track prefetch thread. |

### Minimal Hooks in Existing Files

| File | Change |
| --- | --- |
| `sonix-player/src/system/net/http.h` / `.c` | Added `req->http11` flag (defaults to `false` so existing callers stay on `HTTP/1.0`; Plex sets `true` to avoid `426 Upgrade Required`). Skips duplicate `Accept: */*` when `extra_headers` already specifies `Accept:`. |
| `sonix-player/src/system/playback/device_state.c` | Added `plexcache_owns()` alongside `qobuzcache_owns()` and `tidalcache_owns()` so transient Plex cache paths are not persisted into the boot-time local queue. |
| `sonix-player/src/gui/streaming/streaming.c` | Registered `plexpage_init(cfg)` and added the `plex` tile to slot 5 of the existing `2×3` Streaming grid (matching card theme with Plex gold chevron badge). |
| `sonix-player/src/main.c` | Called `plex_init()`, `plexcache_set_root(...)`, and `library_forget_under(plexcache_dir())`. |

> `Makefile` automatically picks up all `src/**/*.c` files, so no Makefile changes were required.

---

## Configuration (`[plex]` in `device_config.ini`)

| Key | Description |
| --- | --- |
| `client_id` | Auto-generated `X-Plex-Client-Identifier` (unique per device). |
| `token` | Account `X-Plex-Token` from PIN flow (password is never stored). |
| `username` | Display name / email fetched from `/api/v2/user`. |
| `server_name`, `server_id` | Selected Plex Media Server name and `machineIdentifier`. |
| `server_url` | Active base URL (promoted automatically on fallback). |
| `server_alt_0` .. `server_alt_4` | Alternate server connection URIs for automatic fallback. |
| `server_token` | Server-specific `accessToken` from `/api/v2/resources` (if present). |
| `section_key`, `section_title` | Selected Music library section (`type == "artist"`). |
| `quality` | `0` Original (Direct Play), `1` FLAC transcode, `2` MP3 320, `3` MP3 192. |

---

## Caching & Isolation

- **Directory:** `<sd_root>/.local/plex-cache` (separate from `.local/tidal-cache` and `.local/qobuz-cache`).
- **Keying:** `<server_hash>_<ratingKey>.<ext>` using FNV-1a hash of `server_id` so switching servers or mixing services can never collide.
- **Budget:** `1 GB` (`PLEXCACHE_MAX_BYTES`), pruned oldest-`mtime` first while protecting the active download.
- **Safety:** Registers `plexcache_abandon_all()` with `streamturn_register_abandon()` — starting a track on Tidal/Qobuz cancels any active Plex download immediately.

---

## Building & Testing

### Device Build (HiBy R1 — MIPS32r2)

Built in WSL Ubuntu using the preconfigured toolchain at `/root/sonix-build/sonix-player`:

```bash
# Sync modified files into /root/sonix-build/sonix-player, then:
cd /root/sonix-build/sonix-player
make target -j8
# Output: sonix_player (stripped, ~11 MB) — check-abi verifies <= glibc 2.22
```

### Safe Install (No Reflash Required)

1. Copy `sonix_player` to the **root of your microSD card** (e.g. `E:\sonix_player`).
2. On HiBy R1: **Settings → System → About** → tap **Build** repeatedly → **Developer options → SD dev boot**.
3. Reboot, connect to Wi-Fi, open **Streaming → plex**, enter the 4-character PIN at `https://plex.tv/link`, pick your server and music library.

### Desktop Simulator Build

```bash
cd /mnt/c/SONIX/sonix-player
make host -j8
./sonix_player_host
```

---

## Technical Notes & Fixes Logged During Bring-Up

1. **`HTTP 426 Upgrade Required` on `POST /api/v2/pins`:** `http.c` defaulted to `HTTP/1.0`, which `plex.tv` rejects. Fixed with opt-in `req->http11 = true`, skipping duplicate `Accept: */*`, and setting `req->allow_empty_body = true` for `201 Created`.
2. **Back-button loop on unauthenticated screens:** `plex_screen_loaded_cb()` originally pushed `login_screen`/`picker_screen` onto history, causing Back to bounce back into `plex_screen`. Fixed with `switch_screen_no_history(...)` and stopping the PIN timer on `LV_EVENT_SCREEN_UNLOADED`.
3. **Unresponsive server/track rows:** In LVGL, `lv_obj_create()` defaults to `CLICKABLE`, so nested text/badge containers swallowed taps. Fixed by disabling `clickable` on all decorative child containers.
4. **Stale cover/title on track start:** Added `player_refresh_now_playing()` after `device_state_play_list()` plus atomic `.tags` + `.jpg` sidecar generation.
5. **Header alignment:** Centered `plex music` brand and `48×48` search button on the exact vertical axis of SONIX's `56×56` floating back button (`top_bar_height + padding + 28`).
