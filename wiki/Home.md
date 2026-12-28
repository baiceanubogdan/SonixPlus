# SonixPlus Wiki

Welcome to the **SonixPlus** documentation hub for **HiBy R1** and **HiBy R3 Pro II** (`MIPS32r2`, `glibc 2.22`).

## Pages

### Tested on HiBy R1
1. [USB DAC Fix (`#249`)](USB-DAC-Fix.md) — Fixing `EBUSY` (`13500000.otg_new`) and Windows enumeration timings.
2. [USB DAC EQ / PEQ / MSEB (`#141`)](USB-DAC-EQ.md) — DSP processing in USB DAC mode (credited to `@CookieCaptainD`).
3. [Plex Music (`#248`)](Plex-Music.md) — Free PIN login, Plex Gold Hub, direct `Change Library`, pagination, async prepare, and bidirectional SD card ↔ Plex switching fix.
4. [SonixWeb](SonixWeb.md) — Built-in Wi-Fi web player & file manager.

### Ready for Testing (Untested / Testers Welcome)
5. [Jellyfin, Offline Downloads, Audiobookshelf & Tailscale](Media-Servers-and-Tailscale.md) — Ported from [`thwonp/sonix-plorp`](https://github.com/thwonp/sonix-plorp) with full attribution.

## Current Release: `v1.3.0`
- **`r1.upt`** — HiBy R1 (tested on hardware)
- **`r3proii.upt`** — HiBy R3 Pro II *(untested — feedback welcome!)*
- **`sonix_player`** — Shared binary (`check-abi: no symbol beyond glibc 2.22.`)
