# Fix USB DAC Timings & `EBUSY` Re-Enumeration

> [!NOTE]
> Upstream PR: [`Tartarus6/sonix-player#249`](https://github.com/Tartarus6/sonix-player/pull/249) (**confirmed on real HiBy R1 + Windows**).

Previously, switching HiBy R1 into **USB DAC** mode on Windows frequently failed to enumerate — either requiring repeated cable unplug/replug cycles or aborting with:

```text
the audio gadget will not bind to 13500000.otg_new: Device or resource busy
```

## Root Causes

1. **Competing configfs gadget holding the UDC (`EBUSY`):** `gadget_build()` only wrote `"\n"` to `adb_demo/UDC` and `android0/UDC` with zero settle delay. If another gadget directory under `/sys/kernel/config/usb_gadget/*` still held `13500000.otg_new`, binding `uac_sa.a` failed with `EBUSY`.
2. **Disconnect window too short for Windows:** `UDC` was rebound immediately (`0 ms` pause) and `soft_disconnect` was held for only `300 ms`, so Windows USB hubs often kept the cached Mass Storage descriptor instead of re-enumerating UAC2 audio.
3. **No automatic retry:** if the host missed the first enumeration window, `start_main()` gave up after a single `wait_for_node()` timeout without retrying `force_reenumeration()`.

## Exact Fixes (`usbdac_fix.patch` → `src/system/audio/usbdac.c`)

1. **`unbind_all_gadgets()`:** scans every directory under `/sys/kernel/config/usb_gadget/*` and writes `"\n"` to its `UDC` before binding `uac_sa.a`.
2. **`200 ms` settle delay** after unbinding `UDC` before mutating descriptors.
3. **Retry `UDC` bind up to `5 × 200 ms` on `EBUSY`**, calling `unbind_all_gadgets()` before each retry.
4. **Longer `soft_disconnect` pulse (`300 ms` → `700 ms`)** so Windows reliably drops the cached Mass Storage descriptor and detects the UAC2 audio device.
5. **Retry `force_reenumeration()` + `wait_for_node()` once** if `/dev/uac_sa` does not appear on the first attempt.

## Verification

- Verified on real **HiBy R1 + Windows** — USB DAC now connects and enumerates reliably every single time.
- Clean `MIPS32r2` build, `check-abi: no symbol beyond glibc 2.22.` passed.
