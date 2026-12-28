# Plex Music Mini-App (`PR #248`)

Lightweight, native Plex Media Server music client for SONIX Player (`plex.h/.c`, `plexcache.h/.c`, `plexpage.h/.c`).

## Highlights
- **No `streaming-keys.ini` needed:** Uses the free `plex.tv` PIN login flow (`HTTP/1.1`, `201 Created`).
- **Direct `Change Library`:** Dedicated button in Preferences and tapping the top Server/Library hero pill opens the Music Library picker directly without re-selecting the server.
- **Unlimited Library Pagination:** `All Tracks (A-Z)`, `Albums`, `Artists`, `Most Played`, and `Recently Played` use `Previous` / `Next Page` windowing (`60` items/page) on constant RAM — works smoothly with 10,000+ track libraries.
- **80-Track `Library Radio`:** Scoped strictly to the currently selected library.
- **Fixed Bidirectional Playback (SD Card ↔ Plex):**
  - `plexpage_prepare_track()` returns `true` for non-Plex (SD card) tracks and calls `plexcache_abandon_all()`.
  - Checks `growfile_is_growing(path)` and non-empty `stat(path)` so actively streaming or tiny cached tracks play instantly.
  - Calls `device_state_stop()` before returning `false` during async buffering so previous SD card playback stops immediately.
  - Dispatches `JOB_PREPARE_TRACK` to the background worker (no LVGL UI freeze on slow/remote servers).
  - Fetch timeout lowered from `20s` to `12s`.
- **Metadata & Art:** `.tags` + 320×320 `.jpg` sidecars, per-track quality badge, Favorite (★) via `PUT /:/rate`, next-track prefetch.
- **Thin `msrv` adapter (`plex_msrv.c`):** Bridges the existing Plex client into `msrvdl` offline downloads (`<SD>/Music/Plex/...`) with zero duplicate logins or symbol collisions.

## RAM Footprint (`mipsel-rockbox-linux-gnu-size`)
| Object | text | data | bss |
|---|---:|---:|---:|
| `plex.o` | 23.7 KB | 0 | 3.5 KB |
| `plexcache.o` | 6.2 KB | 0 | 9.6 KB |
| `plexpage.o` | 30.0 KB | 0 | 503.9 KB |
| `plex_msrv.o` | 2.7 KB | 0 | 0 |

## Tip for Fast Testing
You don't need a 10,000-track library to test pagination: any music library with **>60 tracks** activates `Previous` / `Next Page`.
