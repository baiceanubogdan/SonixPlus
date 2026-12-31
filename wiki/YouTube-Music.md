# YouTube Music (`Streaming → YT Music`)

Native, ultra-lightweight **YouTube Music** integration for **SONIX Player** on **HiBy R1** (and **HiBy R3 Pro II**, untested on R3 Pro II hardware) — **100% free**, no paid APIs, no bloat.

Play your personalized **Quick Picks**, **Liked Music**, **Playlists**, **Search**, **Endless Radio** (auto-extending mix with zero repeats), and **Offline Cache** (`Sync Daily Mix`) directly from your HiBy R1 using a tiny companion bridge (`sonix-ytm-bridge`, v1.1.2) running on your **Android phone (Termux)**, **Windows PC**, or **Docker/Linux**.

---

## Table of Contents

1. [What to Download & Quick Start](#what-to-download--quick-start)
2. [Resource Usage & Footprint](#resource-usage--footprint)
3. [Hosting Methods](#hosting-methods)
   - [Option A — Android Phone (Termux + Hotspot, Portable)](#option-a--android-phone-termux--hotspot-portable)
   - [Option B — Windows PC (Home Wi-Fi + Unattended Watchdog)](#option-b--windows-pc-home-wi-fi--unattended-watchdog)
   - [Option C — Docker / Linux / Raspberry Pi](#option-c--docker--linux--raspberry-pi)
   - [Option D — Remote Access Outside Home Wi-Fi (HTTPS Tunnels)](#option-d--remote-access-outside-home-wi-fi-https-tunnels)
4. [Authentication (`browser.json` & `oauth.json`)](#authentication-browserjson--oauthjson)
5. [HiBy R1 Controls & Daily Use](#hiby-r1-controls--daily-use)
6. [Architecture & Deep Technical Details](#architecture--deep-technical-details)
7. [Every Bug We Caught & How We Fixed It](#every-bug-we-caught--how-we-fixed-it)
8. [Verification & Tests](#verification--tests)

---

## What to Download & Quick Start

From **[Release `v1.4.2`](https://github.com/baiceanubogdan/SonixPlus/releases/tag/v1.4.2)**:

| File | Where it goes | Purpose |
|---|---|---|
| **`r1.upt`** *(or `sonix_player` for SD dev boot)* | HiBy R1 microSD root | Native LVGL YouTube Music client (`MIPS32r2`, `glibc 2.22`) |
| **`r3proii.upt`** | HiBy R3 Pro II microSD root | Same shared binary packed for R3 Pro II *(untested)* |
| **`sonix-ytm-bridge.zip`** | Phone (Termux), PC, or Server | Lightweight Python stdlib HTTP bridge (`ytmusicapi` + `yt-dlp` + `ffmpeg`) |

### Minimum Requirements on the Bridge Host
- **Python 3.10+** (pure stdlib HTTP server — zero FastAPI/Flask/Node.js bloat)
- **`ytmusicapi >= 1.8.0`** and **`yt-dlp >= 2025.1.0`** (`pip install -r requirements.txt`)
- **`ffmpeg`** (working binary — required for lossless fMP4 → `faststart` M4A remux, WebM → Ogg/Opus remux, and server-side thumbnail resizing)

### 3-Step First Connection
1. Start `sonix-ytm-bridge` using one of the [Hosting Methods](#hosting-methods) below.
2. Add your `browser.json` (or `oauth.json` + `oauth_client.json`) inside `sonix-ytm-bridge/`.
3. On HiBy R1: **Streaming → YT Music → Connect Bridge**:
   - Type **only the IP** (e.g. `192.168.1.138` or `192.168.43.1`) — `http://` and `:8765` are added automatically!
   - Optional: tap **Token (opt)** and enter the Bearer token printed by the bridge (if `--require-token` is used).
   - Tap **OK**. Once connected, the IP is remembered as a 1-tap green **`Connect <ip>`** chip.

---

## Resource Usage & Footprint

Designed strictly for the **HiBy R1's 64 MB total RAM** (kernel + Wi-Fi + ALSA + LVGL + audio engine share those 64 MB!).

### HiBy R1 Binary Footprint (`mipsel-rockbox-linux-gnu-size`)
| Object | `.text` | `.data` | `.bss` | Notes |
|---|---:|---:|---:|---|
| `ytm.o` | 7.5 KB | 0 | 1.3 KB | REST client, URL normalizer, JSON parser |
| `ytmcache.o` | 8.4 KB | 0 | 0.9 KB | Streaming SD cache, LRU eviction, sidecars |
| `ytmpage.o` | 25.0 KB | 0 | 34.0 KB | Pure-flexbox LVGL UI, Endless Radio, prefetch |
| `ytm_icon.o` | 58.7 KB | 0 | 0 | 4× supersampled ARGB8888 icons (Flash/RO only — **0 B RAM**) |
| **Total YTM static RAM** | — | **0 B** | **36.3 KB** | **~14× lighter** than `plexpage.o` (`503.9 KB` `.bss`) |

### Runtime Caps & Storage Budgets
| Metric | Value | Why |
|---|---|---|
| API JSON hard cap | `64 KB` | Prevents malformed/huge responses from OOMing 64 MB DAP |
| Thumbnail size cap | `<= 240×240` JPEG, `< 64 KB` | Resized server-side on bridge; zero heavy decode spikes on R1 |
| Download chunk buffer | `16 KB` (inside single heap job) | Writes straight to SD card — never holds an audio file in RAM |
| Worker / DL thread stack | `256 KB` explicit (virtual) | Matches `abs.c`/`msrvdl.c`/`podcastdl.c`; safe for HTTP + TLS + DNS |
| Heap trimming | `malloc_trim(0)` after API/DL ops | Returns freed heap arenas to Linux on `glibc 2.22` |
| HiBy R1 SD cache | `1 GB` LRU cap, `500 MB` SD free floor | Evicts oldest audio + paired `.tags`/`.jpg` together |
| Bridge RAM (PC / Termux) | **`< 30 MB` idle** | Pure stdlib `ThreadingHTTPServer`, no framework overhead |
| Bridge temp audio cache | Max **4 files (~15 MB)** LRU | Prevents phone/PC temp storage from growing |
| Termux wake-lock | Active **only while running** | Released immediately by `ytmoff` / `stop_termux.sh` |

> **Why doesn't this run directly on HiBy R1?**
> The HiBy R1 has 64 MB total RAM, a MIPS32r2 CPU, and `glibc 2.22`. Running Python, `yt-dlp`, TLS/JS signature extraction, and `ffmpeg` locally would instantly trigger the Linux OOM killer. Offloading extraction and lossless remuxing to a tiny bridge keeps the R1 rock-solid, cool, and battery-friendly.

---

## Hosting Methods

### Option A — Android Phone (Termux + Hotspot, Portable)

Best option if you want **YouTube Music anywhere** without leaving a PC on at home. Turn on the phone's Hotspot, connect HiBy R1, and toggle the bridge on/off in 1 tap.

1. Install **Termux** from **F-Droid** (not the outdated Play Store build).
2. Extract `sonix-ytm-bridge.zip` into `~/sonix-ytm-bridge/` (avoid putting it directly inside `/sdcard` with spaces; keep it in Termux home).
3. Run setup once:
   ```bash
   cd ~/sonix-ytm-bridge
   bash setup_termux.sh
   bash install_shortcuts.sh
   source ~/.bashrc
   ```
   > **Important Termux check:** Always verify `ffmpeg` actually executes without dynamic-linker errors:
   > ```bash
   > ffmpeg -version | head -n 3
   > ```
   > If you see `CANNOT LINK EXECUTABLE "ffmpeg" ... libplacebo.so`, upgrade all Termux packages:
   > ```bash
   > pkg update && pkg upgrade -y && dpkg --configure -a
   > ```
4. Copy your `browser.json` (or `oauth.json` + `oauth_client.json`) to `~/sonix-ytm-bridge/`.
5. Daily 1-word commands (plus `~/.shortcuts/YTM ON`, `YTM OFF`, `YTM Update` for **Termux:Widget** home-screen icons):
   - **`ytm`** — starts `bridge.py` (`--host 0.0.0.0 --port 8765 --require-token`), enables `termux-wake-lock`, prints your IP & Token, rotates logs at 2 MB.
   - **`ytmoff`** — stops `bridge.py` and releases `termux-wake-lock` (zero background battery drain).
   - **`ytmip`** — shows your current IP via `ifconfig` (works on Android 11+ where `ip -4 addr` netlink is blocked).
   - **`ytmup`** — updates `yt-dlp` and `ytmusicapi` whenever YouTube changes its backend.

### Option B — Windows PC (Home Wi-Fi + Unattended Watchdog)

Best for listening at home or leaving a PC online while you're out.

```powershell
# 1. Create isolated venv & install deps (once)
cd C:\path\to\sonix-ytm-bridge
py -m venv .venv
.\.venv\Scripts\pip install -r requirements.txt

# 2. Start unattended watchdog (auto-restart, /health monitor, keep-awake, rotating 5 MB logs)
powershell -ExecutionPolicy Bypass -File .\start_bridge_unattended.ps1

# 3. Stop cleanly (restores Windows sleep policy, zero orphan processes)
powershell -ExecutionPolicy Bypass -File .\stop_bridge.ps1
```

Features of `start_bridge_unattended.ps1`:
- Generates a random strong token stored locally in `.bridge_token` (git-ignored).
- **Exponential-backoff auto-restart** (`2s → 5s → 15s → 60s`) if `bridge.py` crashes or fails `/health`.
- **Reversible keep-awake** via `SetThreadExecutionState` (prevents Sleep while running; screen turns off normally; restored on stop).
- **Rotating logs** capped at 5 MB.
- Optional Task Scheduler auto-start at logon & scoped Firewall rule documented in `REMOTE_UNATTENDED_GUIDE.md`.

### Option C — Docker / Linux / Raspberry Pi

```bash
cd sonix-ytm-bridge
docker build -t sonix-ytm-bridge .
docker run -d --name sonix-ytm \
  --restart unless-stopped \
  -p 8765:8765 \
  -e SONIX_YTM_TOKEN="your-long-random-token" \
  -v "$(pwd)/browser.json:/app/browser.json:ro" \
  sonix-ytm-bridge
```

Or run directly with Python:
```bash
python3 -m venv .venv && .venv/bin/pip install -r requirements.txt
.venv/bin/python bridge.py --host 0.0.0.0 --port 8765 --auth browser.json --token "YOUR_TOKEN" --require-token
```

### Option D — Remote Access Outside Home Wi-Fi (HTTPS Tunnels)

Never expose plain `http://` port `8765` directly to the internet with port forwarding! Use an encrypted tunnel **with `--require-token` enabled**:

- **Tailscale (recommended if using SonixPlus Tailscale):** Connect directly over your private tailnet (`http://100.x.y.z:8765` or `*.ts.net`).
- **Tailscale Funnel / Cloudflare Tunnel:** Terminates HTTPS (`https://your-host.trycloudflare.com` or `https://your-node.ts.net`). Enter the full `https://...` URL in HiBy R1's **Bridge URL** (Sonix's `tls.c` supports TLS 1.2+, SNI, and certificate verification).
- `bridge.py` enforces constant-time Bearer token validation (`hmac.compare_digest`), per-IP rate limiting (`120 req / 10s` OK, `20 req / 10s` auth-fail → `429`), and strict ID regexes against path traversal and command injection.

---

## Authentication (`browser.json` & `oauth.json`)

> **Public Search & Home charts work without auth**, but **Liked Music**, **personal Quick Picks**, **Library Playlists**, and **Liking tracks** require `browser.json` or `oauth.json`.

### Method 1 — `browser.json` (Recommended — Incognito Trick, Lasts Months!)

#### Why normal Chrome headers expire in hours
Google rotates session cookies (`__Secure-1PSIDTS`, `__Secure-3PSIDTS`, `SIDCC`) automatically whenever your browser stays signed into `music.youtube.com`. Taking headers from your everyday Chrome profile invalidates your `browser.json` snapshot as soon as Chrome refreshes those cookies.

#### How to make `browser.json` last for months (1 minute setup)
1. Open a **new Incognito window** in Chrome / Edge / Brave.
2. Sign in to **[music.youtube.com](https://music.youtube.com)**.
3. Open **DevTools (`F12`) → Network** tab, filter by `browse`.
4. Scroll/click once so a **`POST` request to `/youtubei/v1/browse?...`** appears.
5. Click it → **Headers → Request Headers** → copy all headers.
6. Run `auth_cli.py` and paste them (or save JSON directly):
   ```bash
   python auth_cli.py browser
   ```
   **If creating `browser.json` manually**, make sure to **remove**:
   - HTTP/2 pseudo-headers: `:authority`, `:method`, `:path`, `:scheme`
   - Compression/length headers: `accept-encoding`, `content-encoding`, `content-length` *(leaving `content-encoding: gzip` causes `JSONDecodeError`!)*
7. **Immediately close the Incognito window WITHOUT clicking "Sign out".**
   Because no active browser ever touches that session again, Google stops rotating its cookies and `browser.json` stays valid for months!
8. Copy `browser.json` into `~/sonix-ytm-bridge/` (Termux) or next to `bridge.py` (PC/Docker). `bridge.py` hot-reloads `browser.json` automatically when its file modification time changes!

> **Never share or commit `browser.json`, `oauth.json`, `oauth_client.json`, or `.bridge_token`!** All are ignored by `.gitignore`.

### Method 2 — `oauth.json` (Auto-Refreshing Token via Google Cloud)

`bridge.py` v1.1.2+ also supports `ytmusicapi >= 1.9` OAuth with `OAuthCredentials` auto-refresh (and takes priority over `browser.json` if present):

1. In [Google Cloud Console](https://console.cloud.google.com/), create a project and enable **YouTube Data API v3**.
2. Configure **OAuth consent screen / Audience** (`External`, add your Gmail under **Test users**).
   - *Note:* Staying in **Testing** mode requires no website/domain, but Google expires refresh tokens every **7 days**. Switching to **In Production (`Publish app`)** removes the 7-day limit, but Google Auth Platform requires an Application Home Page + Privacy Policy URL on a verified domain.
3. Create an **OAuth 2.0 Client ID** of type **TVs and Limited Input devices**.
4. Run:
   ```bash
   python auth_cli.py oauth
   ```
   Paste `Client ID` and `Client Secret` (saved locally to git-ignored `oauth_client.json`), open `https://www.google.com/device`, enter the code, and approve.
5. Copy **both** `oauth.json` and `oauth_client.json` to your bridge directory (Termux/Docker/PC). Raw Google Cloud downloaded `{"installed": {...}}` JSON is also accepted automatically.
6. `bridge.py` checks `refresh_token` on disk before hot-reloading, so `RefreshingToken` rewriting `access_token` never needlessly tears down the `YTMusic` client.

---

## HiBy R1 Controls & Daily Use

Open **Streaming → YT Music**:
- **Onboarding state:** Clean hero card with glossy 4× supersampled icon and **Connect Bridge** CTA (plus **Cached Offline (N)** if tracks exist on SD). Zero clutter before connecting.
- **Connected Hub (2×2 Grid + Compact Rows):**
  - **Quick Picks** — Personalized mixes & official audio tracks first (live streams stripped).
  - **Playlists** — `Liked Music` + your library playlists (paginated).
  - **Search** — Songs, artists, or moods.
  - **Offline** — Plays cached tracks (`[SD]`, green label) with Wi-Fi completely OFF.
  - **Sync Daily Mix** — Pre-downloads 20 picks for commuting/flights.
  - **Quality** — Toggle **`AAC 128` (M4A)** or **`Opus 160` (Ogg)** *(Opus is statically linked inside `sonix_player` — zero external `.so` dependency!)*.
  - **Clear Cache** — Safely waits for active download exit, then removes cached audio + `.tags`/`.jpg`.
- **Track Row Actions:** Tap row to play (auto-opens **Now Playing**), **`R`** for **Endless Radio** (auto-extends when within 5 tracks of queue end, 48-ID seen ring buffer prevents repeats), **`+`/`*`** to like/unlike.
- **Bridge Setup Screen:** Single visible textarea (no keyboard overlap!), tabs for **Bridge URL** / **Token (opt)**, IP-only entry (`http://` + `:8765` auto-appended), plus 1-tap **`Connect <saved>`** and **`Hotspot .43.1`** chips.

---

## Architecture & Deep Technical Details

```text
HiBy R1 (64 MB RAM, MIPS32r2, glibc 2.22)
  └── sonix_player (ytm.c + ytmcache.c + ytmpage.c + ytm_icon.c)
        │  HTTP/1.1 + Bearer / ?token= (or HTTPS via tls.c)
        ▼
sonix-ytm-bridge v1.1.2 (Termux / PC / Docker — <30 MB RAM idle)
  ├── ytmusicapi  → /home, /playlists, /playlist, /radio, /search, /rate
  ├── yt-dlp      → fetches audio stream (avoids raw googlevideo 403)
  ├── ffmpeg      → lossless remux (-c:a copy) to faststart M4A / Ogg Opus
  │                 + server-side JPEG resize (<=240x240, BoundedSemaphore(2))
  └── LRU caches  → 4 audio files (~15 MB), 64 thumbnails w/ ETag/304
```

### Bridge HTTP Endpoints
| Endpoint | Auth | Notes |
|---|---|---|
| `GET /health` | Open | Returns `ok`, `version`, `uptime_s`, `auth`, `auth_mode`, `auth_error`, `token_required`, `ytmusicapi`, `ytdlp`, `ffmpeg` (live-probed!), `default_fmt` |
| `GET /home?limit=20` | Token* | Hard-capped at 30 items; filters live streams; prioritizes `MUSIC_VIDEO_TYPE_ATV` official audio |
| `GET /playlists` | Token* | Returns `LM` + user library playlists (returns `401` if auth expired, never fake `LM`) |
| `GET /playlist?id=LM&offset=0&limit=30` | Token* | Paginated track list |
| `GET /radio?id=<vid>&limit=25&exclude=a,b` | Token* | Up-Next radio with CSV deduplication for Endless Radio |
| `GET /search?q=...&type=songs&limit=20` | Token* | `songs`, `albums`, `artists`, or `playlists` |
| `POST /rate` | Token* | `{"id":"...","like":true\|false}` |
| `GET/HEAD /stream/<vid>?fmt=m4a\|opus` | Token* | HTTP `Range` (`206` / `416`), `Accept-Ranges: bytes`, lossless remux, 4-file LRU cache |
| `GET/HEAD /thumb/<vid>?px=240` | Token* | Clamped `64..240` px JPEG `< 64 KB`, single-flight per key, `ETag` / `304 Not Modified` |

*\*Token required when `--require-token` / `--token` is configured; accepted via `Authorization: Bearer <token>` or `?token=<token>`.*

### Minimal Upstream Hooks
Only 4 existing SONIX files are touched (keeping upstream maintenance effortless):
- `src/gui/streaming/streaming.c` — registers slot 3 (`YT Music` tile with `icon_menu_ytm`).
- `src/system/playback/device_state.c` — excludes `ytmcache_owns()` paths from `remember_track`.
- `src/main.c` — initializes `ytm_init()`, `ytmcache_set_root()`, and `library_forget_under()`.
- `src/system/streaming/streamturn.c` — bumped `#define ABANDON_MAX 4` → `8` (needed because 6 services register abandon callbacks!).

### Security Measures
- **Strict ID regexes:** `VIDEO_ID_RE` (`^[A-Za-z0-9_-]{6,32}$`) and `BROWSE_ID_RE` (`^[A-Za-z0-9_=-]{2,128}$`) block path traversal and injection.
- **Constant-time token comparison:** `hmac.compare_digest`.
- **Bounded per-IP `RateLimiter`:** `120 req / 10s` normal traffic, `20 req / 10s` auth failures (`429`), max 256 tracked IPs (OOM-safe).
- **`--require-token` guard:** refuses to start if token is empty (exit code `2`).
- **Zero secrets in repo/release:** `.gitignore` blocks all credentials, tokens, venvs, and logs.

---

## Every Bug We Caught & How We Fixed It

Documenting every real issue we encountered during end-to-end PC + HiBy R1 testing so anyone building or debugging this learns from it:

| # | Symptom / Bug | Root Cause | Fix |
|---|---|---|---|
| 1 | **`HTTP Error 403: Forbidden` on audio stream** | Raw `googlevideo.com` URLs extracted with `download=False` expire/reject plain `urllib` requests without matching client session. | Switched to `subprocess.run([sys.executable, "-m", "yt_dlp", ...])` with 4-file LRU audio cache & single-flight per key. |
| 2 | **YouTube `itag 140` M4A wouldn't play cleanly** | YouTube delivers fragmented fMP4 (`ftyp`, `moov`, `sidx`, **`moof`**). SONIX's `mp4.c` only supports standard `moov`+`mdat`. | Lossless remux via `ffmpeg -y -i raw.m4a -vn -c:a copy -movflags +faststart -f ipod final.m4a` (`~0.04s`, 0% re-encoding, zero `moof` atoms!). |
| 3 | **Silent playback / freeze on Termux despite `"ffmpeg": true`** | Termux `ffmpeg` failed to execute (`CANNOT LINK EXECUTABLE: libplacebo.so.387` after partial install). `shutil.which("ffmpeg")` lied with `true`, and `bridge.py` silently fell back to raw fMP4 (`moof`). | Upgraded Termux (`pkg update && pkg upgrade -y && dpkg --configure -a`), added real `ffmpeg -version` probe at startup (`_probe_ffmpeg()`), and logged remux errors loudly to `bridge.log`. |
| 4 | **`Liked Music` returned HTTP `502`** | Expired `browser.json` returns a `Sign in` `messageRenderer`, making `ytmusicapi` raise `KeyError: twoColumnBrowseResultsRenderer`. `bridge.py` caught `Exception` as `502` and returned a fake `LM` entry in `/playlists`. | Added `_is_auth_error()` → sets `authenticated=False`, updates `/health`, returns **HTTP `401`** cleanly, stops advertising fake `LM`, and displays `YTM session expired (refresh auth)` on R1. |
| 5 | **`Quick Picks` hung forever on item #0** | YouTube Music placed **`Metallica TV` (`1fz60gNnSdU`) — a 24/7 live stream (`is_live: True`)** — first in `get_home()`. `yt-dlp` recorded the infinite stream until timeout! | Filtered live sections in `get_home()`, prioritized `MUSIC_VIDEO_TYPE_ATV` official audio tracks, added `--match-filter "!is_live & duration <= 1200"`, `--socket-timeout 10`, `--retries 1`, and instant HTTP `400` rejection (`1.75s`). |
| 6 | **Skip/leave YTM couldn't abort downloads** | `streamturn.c` defined `#define ABANDON_MAX 4`, while **6** subsystems (`msrv`, `plex`, `podcast`, `qobuz`, `tidal`, `ytm`) registered abandon callbacks — `ytmcache_abandon_all` was silently dropped! | Bumped `ABANDON_MAX` from `4` to `8` (+16 B static). |
| 7 | **"Buffering..." spinner stuck forever & blank errors** | `ytmcache.c` used unbounded `pthread_cond_wait()`, `__thread last_error` (so worker never saw `dl_worker` errors), ran thumbnail fetch *before* `dl_running = false` / `streamturn_release()`, and used `192 KB` stack. | Switched to `pthread_cond_timedwait(45s)`, mutex-guarded shared `last_error`, moved cover fetch *after* releasing `dl_running`/`streamturn`, bumped stack to `256 KB`. |
| 8 | **Newly tapped tracks silent while green `[SD]` files played, and couldn't open Now Playing** | Neither `mp4.c` (`pread`) nor `opusdec.c` (`op_open_file`) waits on `growfile`; waking at `512 KB` partial broke both AAC & Opus. Also `ytmpage.c` never called `switch_screen(player_screen)`! | `ytmcache_start()` now waits for the **complete verified file** (~0.5–1.5s over hotspot, identical to green `[SD]` files!) while next-track prefetch runs in background, and `ytmpage.c` calls `switch_screen(player_screen)` on playback start. |
| 9 | **YTM blocked SD card playback & non-GUI LVGL calls** | `ytmpage_prepare_track()` originally returned `false` for non-YTM paths and called `toast_busy_dismissable()` directly (LVGL is not thread-safe). | Returns `true` for non-YTM paths (cancelling background YTM work), dispatches buffering toast strictly via `gui_post()` only after `start_job()` succeeds. |
| 10 | **`ffmpeg` stampede on concurrent covers** | 30 simultaneous `/thumb` requests could spawn 30 `ffmpeg` processes and spike CPU/RAM on a phone. | Added `BoundedSemaphore(2)` + per-key single-flight lock + `ThumbCache` (`ETag`/`304`). |
| 11 | **Truncated download saved as complete on Wi-Fi drop** | Premature TCP EOF (`n == 0`) looked like a finished download. | Verify `total >= job->st.content_length` before unlinking `.incompleto` marker. |
| 12 | **`JSONDecodeError` with pasted `browser.json`** | `content-encoding: gzip` / `accept-encoding: br, zstd` headers confused `requests` decoding. | Documented stripping those headers + `content-length` and HTTP/2 pseudo-headers. |
| 13 | **`TLS error: wrong version number` on HiBy R1** | Users typed `https://192.168.1.x:8765` for a plain local HTTP bridge. | IP-only input: auto-prepends `http://` and appends `:8765`, plus 1-tap Saved IP / Hotspot `.43.1` chips. |
| 14 | **`Cannot bind netlink socket` on Termux** | Android 11+ blocks `ip -4 addr` inside Termux. | Switched `start_termux.sh` and `install_shortcuts.sh` to `ifconfig` with fallback. |
| 15 | **Concurrent `yt-dlp` downloads & mid-stream cache eviction** | `/stream` had no global download cap (only `ffmpeg` was limited), `_audio_key_lock()` called `.clear()` while threads held locks, and LRU eviction unlinked files still being streamed. | Added global `BoundedSemaphore` (`max_downloads=2`, returns HTTP `503` when saturated), refcounted `_audio_key_lock()`, active-stream lease/refcounting (`acquire_audio_file` / `release_audio_file`), `bestaudio/best` retry fallback, and `403` backoff + stderr logging in `bridge.py`. |
| 16 | **Radio's first songs failed immediately** | `get_radio()` did not filter live streams, `isAvailable: False`, or `> 20 min` mixes that `yt-dlp` rejects via `match_filter`. | Added `_is_unplayable_track()` filtering in `get_radio()`. |
| 17 | **Playback stopped dead when next track failed to pre-download** | `ytmpage_prepare_track()` returned `true` for cached tracks **without** calling `schedule_next_prefetch()` or `maybe_extend_radio()`, `prefetch_thread()` stopped on the first failure, and `job_done_ui()` aborted on `from_prep` errors. | Re-armed prefetch/radio-extend on cached tracks, made `prefetch_thread()` walk ahead up to 6 tracks in background while playing, and added auto-skip up to 10 consecutive tracks (`YTM_MAX_AUTO_SKIP`) on `from_prep` and `radio_mode`. |
| 18 | **Endless Radio stalled at the end of queue** | `radio_extend_thread()` gave up when `exclude` drained all results, and hitting the last track didn't auto-play the refreshed batch. | Added one retry without `exclude` on empty/failed extension plus `radio_play_when_ready` so reaching the end refreshes Radio and automatically plays the first new track (cleared when leaving YTM/going offline). |
| 19 | **`ytmcache_owns()` prefix check & `dl_abandon` unlocked read** | `ytmcache_owns()` only checked the string prefix (allowing `../` traversal), `dl_abandon` was read without `dl_lock` before `fetch_thumb`, and `dl_wait_idle_locked(2500)` timed out too early on slow stops. | Added `.` / `..` segment rejection + `realpath()` validation in `ytmcache_owns()`, locked the `dl_abandon` read under `dl_lock`, and bumped `dl_wait_idle_locked` to `5000 ms`. |
| 20 | **SD card & non-Plex tracks stuck / pressing another song did nothing** | `plexpage_prepare_track()` returned `false` (instead of `true`) when `!plexcache_owns(path)`, aborting `load_and_play_at()` in `device_state.c` for every non-Plex song! Also `PREPARE_CB_MAX` (4) and `ABANDON_MAX` (4) in upstream `v1.3.4` silently dropped the 5th+ callbacks. | Fixed `plexpage_prepare_track()` to return `true` for non-Plex paths (matching Qobuz/Tidal/Podcast/YTM) and bumped `PREPARE_CB_MAX` & `ABANDON_MAX` from `4` to `8`. |

---

## Verification & Tests

- **Python suite (`test_bridge.py`):** **`18/18` passed (`2.27s`)** — covers `/health`, Bearer & `?token=`, rate limiting (`429`), expired auth → `401` (not `502`), live-stream filtering & `ATV` priority, Radio unplayable/live/long-track filtering, download concurrency limit (`503`), active-stream cache eviction refcounting, `_audio_key_lock` refcounting, `OAuthCredentials` loading & zero-churn auto-refresh (mocked when `ytmusicapi` is absent), `Range` `206`/`416`/`HEAD`, `ETag`/`304`, aborted transfers, invalid ID rejection, and `px` clamping.
- **Live end-to-end checks:** verified `get_home()`, `get_playlists()` (4 playlists), `get_playlist_tracks('LM')` (200 liked tracks), `yt-dlp` live rejection (`1.75s`), `ffprobe` + SONIX `mp4_open()` on remuxed AAC-LC `44.1 kHz` stereo (`13,926` frames), and lossless Ogg/Opus `48 kHz` stereo.
- **Windows watchdog live test:** killed child `bridge.py` → auto-restarted cleanly, `401`/`200` auth verified, log rotation & zero orphan processes on `stop_bridge.ps1`.
- **C target build:** `make target -j8` (`MIPS32r2`) — **0 errors, 0 warnings** on YTM modules, **`check-abi: no symbol beyond glibc 2.22.`**.
- **Prior C host stress harness:** ASan + UBSan + LSan (`0` leaks/UB/UAF), TSan (`0` races/deadlocks), RSS flat across 66 download/eviction cycles.
- **Hardware verified on HiBy R1:** Quick Picks, Liked Music, Playlists, playback, Now Playing auto-open, SD card ↔ YT Music switching, and Offline Cache!
