# Jellyfin, Offline Downloads (`msrvdl`), Audiobookshelf & Tailscale

> **Status in `v1.3.0`:** Integrated, compiled, ABI-verified (`glibc 2.22`), and UI-checked with built-in English labels. **Live server testing is welcome — feedback encouraged!**
> **Credits:** All core modules in this page are ported from **[@thwonp/sonix-plorp](https://github.com/thwonp/sonix-plorp)** with explicit permission.

## 1. Jellyfin (`Streaming → Jellyfin`)
- Files: `jellyfin.h/.c`, `jellyfinsetup.h/.c`, `msrvpage.h/.c`, `msrvui.h/.c`, `msrvcache.h/.c`, `msrvsync.h/.c`, `netart.h/.c`.
- Sign in via **Quick Connect** or **username & password**.
- Supports separate **LAN** (`192.168.0.2:8096`) and **Away/Tailnet** (`server:8096`) addresses.
- Syncs favorites and playback state via `msrvsync`.

## 2. Offline Media Server Downloads (`msrvdl`)
- Single background download queue shared by **Jellyfin** and **Plex** (via `plex_msrv.c` adapter).
- Downloads into:
  ```text
  <SD>/Music/<Jellyfin|Plex>/<Artist>/<Album>/NN <Title>.<ext>
  ```
- Writes `.tags` sidecars, `cover.jpg`, and `.msrv-downloads.tsv` so tapping a downloaded track plays locally from the SD card.

## 3. Audiobookshelf (`Streaming → Audiobookshelf`)
- Files: `abs.h/.c`, `abssync.h/.c`, `abspage.h/.c` (+ `audiobookdb` observer/folder hooks & `growfile_announce_duration`).
- Browse live, download books to `<SD>/Audiobooks`, and keep playback position & finished state synced **two-way** (`abs_sync.tsv`, `abs_session.ini`).
- Tile label adjusted to `20pt bold` single line so **`Audiobookshelf`** fits cleanly without wrapping.

## 4. Tailscale (`Wireless → Tailscale`)
- Files: `tailscale.h/.c`, `tailscalepage.h/.c`, plus HTTP `CONNECT` tunnel in `src/system/net/http.c`.
- Runs in **userspace networking** (no kernel TUN driver required).
- `http.c` routes tailnet hosts (`100.64.0.0/10`, `*.ts.net`, single-label MagicDNS names) through `tailscaled`'s local proxy automatically — so **Plex, Jellyfin, and Audiobookshelf** all work away from home.
- `tailscaled` (~18 MB) is **not** bundled in `.upt`; it downloads on first enable into `/usr/data/tailscale` with SHA-256 verification.

## 5. Built-in English Fallback Table
- `src/system/core/lang_builtin_extra.h` bundles all 94 English labels for Tailscale, Jellyfin, `msrvdl`, and Audiobookshelf as a zero-heap fallback in `lang.c` (`tr()`), and all 93 new keys are also added to `English.ini` in both `R1` and `R3PII` `.upt` images.
