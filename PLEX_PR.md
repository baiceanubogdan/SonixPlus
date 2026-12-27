# PR Draft: Add Plex Media Server Music Integration (`Streaming → plex`)

## Summary

Adds a lightweight, **Plexamp-inspired Plex music client** under **Streaming → plex** that works with a **free `plex.tv` account** and **Plex Media Server** (no Plex Pass and no `streamkeys.ini` required).

Tested on real hardware (**HiBy R1**, `MIPS32r2`, `glibc 2.22` ABI verified via `check-abi`).

## Highlights

- **PIN authentication (`plex.tv/link`)**: auto-generates a per-device `X-Plex-Client-Identifier` and stores only the resulting `X-Plex-Token` under `[plex]` in `device_config.ini`.
- **Server & library discovery**: automatic connection scoring (`LAN HTTPS *.plex.direct` → `LAN HTTP` → `REMOTE HTTPS` → `RELAY`) with transport-error fallback and promotion of the working URL.
- **Home Hub**: active server/library card with connection badge (`LAN` / `DIRECT` / `ONLINE`), horizontal *Recently Added* carousel, *Library* grid (*Recently Played*, *Albums*, *Artists*, *Playlists*), *Mixes & Radio* grid (*Library Radio*, *Most Played Mix*, *Genres*, *Moods*), and *Preferences* (*Audio Quality*, *Server & Library*, *Clear Plex Cache*, *Sign Out*).
- **Album Detail & Offline Save**: hero card with *Play All* and *Offline* (downloads tracks into `.local/plex-cache`), per-track quality badge (`FLAC 24/96`, `MP3 320`, etc.), and star/favorite toggle (`PUT /:/rate`).
- **Search**: reuses SONIX's native themed keyboard with *Tracks* / *Albums* / *Artists* tabs.
- **Seamless SONIX integration**:
  - Atomic `<audio>.tags` + `<audio_no_ext>.jpg` (320×320) sidecars for *Now Playing* (including untagged files).
  - Folder-name fallback when Plex returns `[Unknown Album]` / `[Unknown Artist]` (extracts parent folder name from `Media.Part.file`).
  - Background playback via `device_state` / `audio.c` (leaving Plex keeps music playing).
  - Shared `streamturn` download arbiter + `.incompleto` markers + 1 GB LRU cache in `.local/plex-cache`.
  - Next-track background prefetch (`prefetch_next_track`).
  - Excluded from boot-time local queue persistence (`plexcache_owns()` in `device_state.c`).
- **Lightweight footprint (`mipsel-rockbox-linux-gnu-size`)**:
  - `plex.o`: `23.5 KB` text / `3.5 KB` bss
  - `plexcache.o`: `6.2 KB` text / `9.6 KB` bss
  - `plexpage.o`: `28.9 KB` text / `491.6 KB` bss

## Screenshots (HiBy R1)

| Streaming menu | PIN login | Plex Hub | Preferences | Album Detail |
| :---: | :---: | :---: | :---: | :---: |
| ![Streaming](screenshots/plex-streaming-grid.png) | ![PIN](screenshots/plex-pin-login.png) | ![Hub](screenshots/plex-hub-top.png) | ![Prefs](screenshots/plex-hub-prefs.png) | ![Album](screenshots/plex-album-detail.png) |

## Files Added / Modified

- **New:**
  - `sonix-player/src/system/streaming/plex.h` / `plex.c`
  - `sonix-player/src/system/streaming/plexcache.h` / `plexcache.c`
  - `sonix-player/src/gui/streaming/plexpage.h` / `plexpage.c`
- **Modified:**
  - `sonix-player/src/system/net/http.h` / `http.c` — opt-in `req->http11` flag (defaults to `false`) and skips duplicate `Accept: */*` when `extra_headers` already contains `Accept:`.
  - `sonix-player/src/system/playback/device_state.c` — excludes `plexcache_owns()` paths from saved local queue.
  - `sonix-player/src/gui/streaming/streaming.c` — adds `plex` tile in slot 5 of the `2×3` Streaming grid (matching card style, Plex gold chevron badge).
  - `sonix-player/src/main.c` — calls `plex_init()`, `plexcache_set_root(...)`, and `library_forget_under(plexcache_dir())`.

## Verification

- [x] `make target -j8` compiles cleanly for `MIPS32r2`.
- [x] `check-abi: no symbol beyond glibc 2.22.` passed.
- [x] Tested on HiBy R1: PIN link, server/library discovery, browsing, album folder fallback (`Mau P`), audio playback, back navigation, *Now Playing* cover/title refresh.
- [x] `r1.upt` repacked with Unix `LF` line endings across all `assets/R1/etc/init.d/*` and `assets/R1/usr/bin/*` scripts.
- [ ] Full `r1.upt` flash test pending user verification (settings preservation check).
