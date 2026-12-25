# SonixWeb — Roadmap & Notes

Standalone browser-based music player & audio streaming server for Sonix Player.
Kept deliberately isolated on its own files and port (`7808`, plus optional `80` when free) so upstream repo updates cause minimal or zero merge conflicts.

## Upstream hooks (5 files)
- `sonix-player/src/main.c` (`sonixweb_set_db_path`, `sonixweb_init`)
- `sonix-player/src/gui/shell/gui.c` (`sonixweb_screen`, `sonixweb_page_init`, back-swipe list)
- `sonix-player/src/gui/wireless/wireless.c` (`SonixWeb` menu tile + `gridpage_set_scrolling(grid)`)
- `sonix-player/src/gui/shell/quickpanel.h` / `quickpanel.c` (`QP_BTN_SONIXWEB` Control Centre button)

## Standalone files
- `sonix-player/src/system/remote/sonixweb.h` / `sonixweb.c`
- `sonix-player/src/system/remote/sonixweb_web.h`
- `sonix-player/src/gui/wireless/sonixweb.h` / `sonixweb.c`
- `sonix-player/src/gui/wireless/sonixweb_icons.c`
- `sonix-player/assets/icons/sonixweb.png` / `sonixweb-icon-page.png`
- `sonix-player/web/sonixweb.html`
- `sonix-player/tools/sonixweb_to_c.py`
- `sonix-player/tools/gen_sonixweb_icons.py`

## Completed
- [x] Isolated `SonixWeb` menu tile, toggle, and port `7808` (minimal hooks in 5 upstream files)
- [x] HTTP `Range` / `206 Partial Content` / `HEAD` streaming with `EAGAIN` chunk buffering
- [x] Paginated library API + `Formats` extension checkbox tab + quality/genre/sort filters
- [x] Persistent read-only SQLite connection + cached `/api/formats`
- [x] On-the-fly thumbnail shrinking (`&max=N`) with `ETag` / `304` browser caching
- [x] Synced LRC & plain lyrics endpoint (`/api/lyrics`) + click-to-seek Lyrics drawer
- [x] `/api/scan` endpoint + Scan button in topbar
- [x] Full architecture & API documentation in `README.md`
- [x] Custom glassmorphism `SonixWeb` icons (112x112 menu, 200x200 page, 46x46 Control Centre)
- [x] `SonixWeb` button in Control Centre (`quickpanel`)
- [x] Optional port 80 listener (`http://sonixweb.local` with no `:7808` when Wi-Fi transfer is off)
- [x] Fixed `sonixweb.local` mDNS responder (bound to `wlan0` IP, `IP_MULTICAST_IF`, QU-bit unicast replies)
- [x] Live QR code on the HiBy R1 `SonixWeb` screen (`lv_qrcode`)
- [x] Full-screen Now Playing modal + `MediaSession` lock-screen seek (`seekto` + `setPositionState`)
- [x] Next-track preload, desktop keyboard shortcuts (`Space`, `←/→`, `Shift+←/→`, `/`, `L`, `M`), infinite scroll, persistent queue (`localStorage`)
- [x] Toggle Favourites directly from the browser (`POST /api/favourite`)
- [x] Sleep timer in browser (15/30/45/60 min + End of track + live badge)
- [x] Queue reordering (`↑`/`↓` + drag-and-drop) & `Play next` button on tracks
- [x] PWA support (`/manifest.json`, `/icon.svg`, Add to Home Screen)
- [x] English-only UI matching upstream Sonix Player (Romanian translation kept for a separate PR)
- [x] Wireless menu scrolling enabled so all 7 tiles (including `DLNA`) remain accessible

## Planned future features
- [ ] **HiBy Hotspot / SoftAP mode (no router / no internet needed)**
  - Verify on device that the Broadcom `bcmdhd` (`bcm_wlbt_power`) kernel driver & firmware blob support AP/SoftAP mode (`apsta` / `nl80211`).
  - Check whether `hostapd` and `udhcpd`/`dnsmasq` exist in the stock rootfs; otherwise cross-compile them for MIPS and include in `sonix-packer/assets/`.
  - Add a **Hotspot mode** toggle on the SonixWeb page (with SSID/password display and optional QR code to connect).
  - Note: continuous AP beaconing drains battery faster than joining a router or a phone's Personal Hotspot.
- [ ] **Optional File Upload / Manager tab** (without modifying `wifitransfer.c`).
- [ ] **Optional remote-control mode / now-playing sync** (if desired, without coupling to `sonixlink.c`).
- [ ] **Additional UI/UX improvements** based on community feedback (iOS Safari, Android, desktop).
