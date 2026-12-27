# USB DAC EQ / PEQ / MSEB

> [!NOTE]
> **All credits to [@CookieCaptainD](https://github.com/CookieCaptainD)** — ported directly from [`Tartarus6/sonix-player#141`](https://github.com/Tartarus6/sonix-player/pull/141) (*`feat: add EQ and PEQ support in USB DAC mode`*).

Brings Sonix Player's full **`eq_process_s32()`** tone-shaping chain (**graphic EQ**, **PEQ**, and **MSEB**) to PCM audio streamed from a computer over **USB DAC mode**.

---

## What It Does

- Processes incoming USB DAC **PCM** frames through `eq_process_s32((int32_t *)buffer, frames, 2, fmt.rate)` before `audio_external_write()`.
- **DSD** streams are intentionally bypassed (not PCM).
- Controlled by a new **`[usb] dac_dsp`** config key, **enabled by default** (`true`), completely independent of the local bit-perfect setting.
- Adds an **Equaliser** toggle right on the **USB DAC** page.
- Adds two top-right corner buttons on the **USB DAC** page to open **EQ** and **PEQ** directly (since DAC mode otherwise locks navigation and the Control Centre).
- Zero new background threads and zero extra user-visible strings (reuses the existing `equaliser` translation key).

---

## Files Modified (from PR #141)

| File | Summary |
| --- | --- |
| `sonix-player/src/system/audio/usbdac.h` | Declares `usbdac_set_dsp(bool)` and `usbdac_dsp_enabled(void)`, documents `[usb] dac_dsp`. |
| `sonix-player/src/system/audio/usbdac.c` | Adds cached `dsp_cache` (`-1` initial, defaults to `true`) and calls `eq_process_s32()` on non-DSD buffers in `audio_main()`. |
| `sonix-player/src/gui/audio/dacpage.c` | Adds **Equaliser** toggle row, reserves 3 corner slots on the title bar, and adds direct **EQ** & **PEQ** corner buttons (`musicsettings_eq_screen()` / `peqpage_screen()` looked up at press time). |
| `FEATURES.md` | Updates EQ/PEQ/MSEB & USB DAC descriptions (PR #141 upstream). |

---

## How to Test on HiBy R1

1. Connect your HiBy R1 to your PC via USB-C and switch **USB DAC** **ON** (select the HiBy R1 as your PC's audio output).
2. Play a song with strong bass or vocals from your PC (Spotify, YouTube, Foobar, etc.).
3. Verify the **Equaliser** switch on the USB DAC page is **ON**.
4. Tap the **EQ** (or **PEQ**) icon in the **top-right corner** of the USB DAC page.
5. Make an **obvious change** so it's impossible to miss (e.g., drop the high frequencies `-12 dB`, boost bass `+10 dB`, or turn **MSEB** MageSound/Bass all the way up).
6. Toggle the **Equaliser** switch **OFF → ON** on the USB DAC page — you should hear an **immediate, unmistakable difference** in the sound coming from the PC.
7. *(Optional)* Play a **DSD** track from your PC to confirm it stays untouched.

---

## Upstream Status

- Tracked in [`Tartarus6/sonix-player#141`](https://github.com/Tartarus6/sonix-player/pull/141) (authored by [@CookieCaptainD](https://github.com/CookieCaptainD)).
- Intentionally **excluded** from `SonixPlus`'s Plex PR (`#248`) to keep upstream PRs cleanly separated.
