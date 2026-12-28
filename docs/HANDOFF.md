# Handoff — start here if you're continuing this

Everything learned about the **WOLFBOX G850 Pro** (SigmaStar SSC8838G) and the
state of the modding effort, written for the next person. Personal research on
owned hardware; no vendor binaries redistributed.

> ⚠️ **Warning:** getting any of this to actually work may cost you your night's
> sleep. There is no on-device debugger, every change is a build-deploy-squint
> cycle, and the camera will happily freeze on the front view at 2 a.m. Prolonged
> sleep deprivation may cause you to see pink elephants 🐘 — if they start
> suggesting MI_DISP port configs, write them down, they're usually right. You have
> been warned. Proceed anyway. 🔧

This is the narrative + the hard-won lessons. For the deep reference use
[`reverse-engineering.md`](reverse-engineering.md); for the parkline saga
[`../parkline-fix/investigation.md`](../parkline-fix/investigation.md); for
playback [`playback-and-files.md`](playback-and-files.md); for the ACC/power model
and the reverse-view startup delay [`acc-power-boot.md`](acc-power-boot.md).

---

## The single most important lesson: who owns what

Two processes split the work, and **this split is the key to everything**:

- **`cardv`** = the camera/recorder engine. Owns sensor → ISP → encode → SD
  recording, the camera **crop/zoom**, reverse handling, and it draws its **own**
  guide lines into the video via MI_RGN. Driven partly by a SysV message queue.
- **`euiapp`** = the UI *and* the **display composition** (which camera(s) are
  shown and how, via MI_DISP) *and* **playback** (FFmpeg + MI_VDEC) *and* the
  file browser (libDCF).

What this means in practice — tested on device:

| Action | Owner | Works with euiapp killed? |
|---|---|---|
| Record / snapshot / lock (`0x301/0x302/0x401/0x601`) | cardv | ✅ yes (cardv IPC) |
| Rear-zoom vertical pan (`0xa1e`), front vertical (`0xa1c`) | cardv | ✅ yes (cardv IPC) |
| Reverse rear view (`0xa04`), carback+parkline (`0xa21`) | cardv | ✅ yes |
| **View selection** front/both/rear-full/rear-zoom (`0xa01/0xa02/0xa1f/0xa03`) | **euiapp** (MI_DISP) | ❌ **no — not a cardv command** |
| **Playback / file browser** | **euiapp** (MI_VDEC/libDCF) | ❌ no |

**The trap:** we first assumed `0xa01/0xa02/…` were cardv commands and had the
own UI send them. They reach cardv's queue but do nothing — **cardv has zero
references to those codes** (verified by scanning the binary; only `0xa04`, the
pan codes and rec/photo/lock appear). View selection was always euiapp composing
MI_DISP input ports. So **replacing euiapp wholesale breaks live view-switching
and playback** until you re-implement that MI_DISP composition yourself.

➡️ **Decision reached:** don't replace euiapp wholesale. Either patch euiapp, or
build a hybrid that keeps euiapp for composition/playback. Full rewrite of `cardv`
(sensor/ISP/encode on the undocumented MI SDK, no headers, vendor IQ tuning) is
effectively re-writing the camera firmware blind — not realistic without the
SigmaStar SDK.

---

## What works (own UI, built glibc-dynamic)

The from-scratch UI in [`../ui/`](../ui) runs from `/tmp` (stock untouched). Over
cardv IPC + the framebuffer it does:

- **Framebuffer** `/dev/fb0` 480×1920 32bpp ARGB8888, double-buffered, rotated 90°.
  Canvas maps screen→fb; runtime-detected RGBA bitfields.
- **Touch** event2 "Goodix", Type-B MT, 90° + Y-mirror.
- **Toolbar** (record / view / snap / lock / mic / brightness / replay / settings),
  vector icons, **centered band** (not edge-to-edge), **safe-area inset** for the
  rounded screen, and **auto-hide after 10 s** (tap to reveal).
- **Record / snapshot / lock**, **reverse auto-detect** (GPIO47, active-low).
- **Rear-zoom vertical pan** (`0xa1e`, signed ASCII delta).
- **Front vertical** (`0xa1c`, **signed** ASCII delta — see gotcha below).
- **Brightness** — PWM pwm3, **inverted** (low duty = bright), ping-pong
  95/75/50/30 %, floored so it can never blank the screen.
- **Mic** toggle → `Camera.Menu.SoundRecord` (nvconf; applies next clip).
- **Own settings file** `/customer/wolfbox/ui.ini` (brightness/recording/mic/view),
  atomic temp+rename, restored at startup. Never touches stock config or nvconf files.
- **File browser** — lists SD clips newest-first (filesystem scan of `/mnt/mmc`,
  7-segment timestamps). Listing only; **playback not implemented** (that needs
  euiapp's MI/FFmpeg path — see the ownership table).

Stock `euiapp` already does views, playback, browser, brightness, mic and front-Y
correctly — so the own UI is only worth it for custom live-view behaviour, not to
regain features euiapp already has.

---

## The parkline bug (the original motivation)

Reverse/parking guide lines don't track the image when the rear vertical position
changes. Root-caused and split in two:

1. **Full-reverse lines = euiapp `EBackline`.** The UI keeps a rear vertical origin
   `screenOriginY_Rcw` (@0x8423c), computed and kept live, but **never applied** to
   the backline projection — while the front twin `screenOriginY` *is* applied by
   `mydraw_ai_adas`. So the rear lines draw from fixed coords and don't follow the
   offset. **Fixable** with the code-cave patcher in `../parkline-fix/` (apply the
   offset in `EBackline::ToScreen`'s carback branch). On device this moved the full
   lines correctly.
2. **Zoom-reverse lines = cardv, via MI_RGN `DrawLine`.** Drawn straight onto the
   video, separate from euiapp. `Camera.Menu.BackCaroffset` does **not** line them
   up (tested: values 20/50/367 — no effect). Fixing these means reversing cardv's
   MI_RGN draw and code-caving **cardv**, which is **stripped (no symtab) and PIC
   with GOT-relative refs** → functions can't be found by name/xref easily, PLT only
   partially resolves. Big, uncertain, many blind device iterations.

**Outcome:** the zoom view (the one actually used) can't be fixed reasonably, so a
detailed bug report + root cause was sent to WOLFBOX for a proper firmware fix.
The euiapp full-view patch remains available for anyone who wants lines in the full
rear view.

### Our fix instead: hide the stock line + draw our own (zoom view)

Rather than patch cardv, we replace the lines in the **zoom** reverse view (the one
in use) with our own calibrated overlay, using only the stock UI + a userspace
overlay — no binary patching:

1. **Hiding the stock line** — nvconf is a dead end. `BacklineStatus` and
   `BklineDisp` are read into cached vars and don't gate the live draw via a plain
   `nvconf set` (no effect, tested, even after reboot). `BackLineVal` didn't bite
   either (the vertices come from elsewhere; euiapp references a file
   `/config/back_line`). **But** the stock parkline *calibration UI*, in zoom mode,
   lets you drag the line off-screen — and that write **persists**. So: enter zoom
   reverse, open calibration, drag the line to the bottom out of view. (Full mode
   has no such calibration, so its lines can't be hidden this way.)

2. **KEY CORRECTION — `Camera.Menu.BacklineStatus` is the ZOOM/FULL flag, not a
   line on/off switch.** Verified by `nvconf show 0` diff: full view = `OFF`,
   zoom view = `ON`. This is why every attempt to "turn the lines off" with it
   failed — it was just switching the reverse view mode. The zoom/full selection is
   toggled from the stock UI and persists across reboot. (`RzoomEnable` /
   `RzoomCoordinate` are *not* in the nvconf dump — the live zoom coordinate is read
   from the ISP via `MI_ISP_GetPortCurZoomAttr`.)

3. **Our overlay** — [`../backlines/`](../backlines). Draws white guide lines on
   `/dev/fb0` while reversing (GPIO47 active-low). Auto mode reads
   `BacklineStatus`: **`ON` (zoom) → draw our zoom set; `OFF` (full) → draw
   nothing** (so a stray full view never gets our zoom-geometry lines, and the
   unhideable stock full lines stand alone). Zig/glibc build, runs from /tmp,
   reboot reverts. `backlines test` draws continuously on the bench (ignores the
   gate) for calibration; `backlines zoom yoff|width|up|down <n>` tunes live (config
   hot-reload). Deploy with [`../tools/deploy-backlines.sh`](../tools/deploy-backlines.sh)
   (does **not** kill euiapp — runs alongside).

   **fb0 contention — SOLVED.** The device fb is **double-buffered** (480×1920,
   `yres_virtual` 3840 = 2 pages). The first version full-cleared fb0 and panned to
   page 0 every frame while euiapp panned to its own page → the display alternated
   lines/no-lines → flicker. Fixed by: (a) drawing into **every** page each cycle
   (`fb_t.draw_ybase` + `fb_nbuf()`), (b) **not** panning (euiapp owns the pan),
   (c) **not** full-clearing per frame — clear only the lower-centre line band
   (`clear_lines()`, screen coords so rotation is handled) and only on a state
   change (reverse start/stop, zoom, config reload, or when the tracked offset
   moves). Result: steady, no flicker, euiapp's UI untouched.

   **Zoom tracking — the lines follow the zoom vertical position.** Panning the
   zoom view changes **`Camera.Menu.BackCaroffset`** (confirmed by `nvconf show 0`
   diff: 274→600 on a pan; the nvconf store is `/config/cgi_config.bin`). The
   overlay reads it live and shifts the lines:
   `effective zoom yoff = zoom.yoff + (BackCaroffset − zoom.ref) · zoom.gain/1000`.
   This is exactly what the stock lines failed to do (the `screenOriginY_Rcw` bug).
   Calibrate: position the zoom, `backlines zoom setref` (anchor ref), `zoom yoff`
   to align, then pan and tune `zoom gain <signed milli-px/unit>` until the lines
   stay glued to the ground. `backlines poll` prints the live value; `backlines
   pollms <n>` sets the read interval (default 100 ms).

   **Known limit (accepted):** `BackCaroffset` is written to nvconf by the stock
   app at *its* pace, so tracking lags a live pan slightly and **settles to the
   correct position when the pan stops** — fine for occasional adjustment. Real-
   time tracking would need the live ISP zoom (`MI_ISP_GetPortCurZoomAttr`), i.e.
   the headerless MI-lib path — not worth it unless you pan continuously while
   driving.

---

## Build & deploy

**Toolchain is solved — build off-device with [Zig](https://ziglang.org):**
```sh
pip install ziglang           # or: brew install zig  (works on macOS and Linux)
cd ui && ./build-glibc.sh      # -> ui/ownui (glibc-2.30 armhf, links the bundled vendor libs)
```
Zig cross-compiles to the device's **exact glibc 2.30** (`-target
arm-linux-gnueabihf.2.30`); interpreter `/lib/ld-linux-armhf.so.3`, max GLIBC sym
2.7. No SigmaStar SDK and no macOS glibc toolchain needed. The link-time vendor
libs ship in [`../lib/`](../lib) (libDCF, libmi_*, libav*); at runtime the device
resolves them from its own `/lib`. (The earlier "glibc toolchains fail — kernel too
old" was the *toolchain's* 5.10 minimum, not the device; Zig sidesteps it.)

**Deploy (original never touched):**
```sh
# join the cam's Wi-Fi (WOLFBOX-G850pro-…) first, then:
tools/deploy-ownui.sh          # serves over HTTP, telnets in, kills euiapp, runs ours from /tmp, streams output
```
Revert = reboot, or run the stock euiapp again. Root: telnet, **empty** root password.

---

## Challenges / gotchas (things that cost time)

- **Can't test off-device.** Every change is a device round-trip (build → deploy →
  look). Instrument heavily (stderr logs stream back over telnet).
- **View codes are not cardv commands** (see the ownership table) — the biggest trap.
- **Backlight PWM is inverted** *and* `duty=0` = OFF (not brightest). Drive only a
  safe lit duty band; never 0, never period.
- **Front vertical** must send `0xa1c` with a **signed** ASCII payload. Empty payload
  → cardv `atoi`s garbage and **locks into a stuck front-zoom**; `0xa1d` is inert.
- **Rounded screen** clips corners — keep content inside a safe inset.
- **`cardv` is stripped + PIC** — hard to reverse by name; use behaviour (MI_* PLT
  callers) and expect GOT-relative string refs.
- **No MI SDK headers** on device (only `.so`s). FFmpeg headers for the player can be
  taken from FFmpeg `release/4.2` (matches libav 58/58/56/5) + a hand-written
  `libavutil/avconfig.h`. MI_* has no public headers — reconstruct from disasm.
- **nvconf settings** (`Camera.Menu.*`) are mostly applied at stream/view (re)start,
  **not live** — so a value change needs a reboot or view re-enter to show.
- **"V01" and "V02" are HARDWARE variants, not sequential firmware.** The G850 Pro
  ships as V01 and V02 hardware, each with its own firmware line (V01:
  `G850pro_1.2.2_20260708`; V02: `G850Pro_V2.1.1_20261221`). **This unit is V01
  hardware**, and all RE here is on the V01 line. Flashing the V02 firmware onto a
  V01 unit **breaks the cameras and Wi-Fi** (the firmware addresses hardware the
  unit doesn't have: no camera image, "no cameras", Wi-Fi won't start, garbled
  Wi-Fi screen); rolling back to V01 fully restores it. Confirmed by the vendor.
  **Do NOT flash V02 on a V01 unit.** The vendor's download page lists both lines
  together as "V01/V02" with the newer-looking V02 date + changelog, which reads
  like an upgrade — it isn't.

---

## Open paths for a future contributor (with effort)

1. **euiapp full-view parkline patch** — ready; calibrate sign/scale over a few
   `RunAndWatch` runs. *Small.* (`../parkline-fix/`)
2. **Own-UI video playback** — reuse euiapp's libs (libDCF + MI_VDEC/MI_DISP +
   FFmpeg, all linkable with Zig). The decode is the vendor libs; you write the
   `app_rep_*` controller glue + the MI_DISP wiring. *Medium–large, untested.*
   (`playback-and-files.md`)
3. **Own-UI view-switching** — re-implement euiapp's MI_DISP composition (which
   input ports shown + rects) for front/both/rear-full/zoom. *Large.*
4. **cardv zoom-parkline patch** — reverse cardv's MI_RGN `DrawLine` backcar
   geometry, code-cave cardv to apply the crop offset to the line Y. *Large,
   uncertain* (stripped/PIC).
5. **Full own firmware** — only realistic with the SigmaStar SSC8838 SDK (headers,
   sensor driver, IQ tuning). Without it, the cardv/ISP layer is a blind rewrite.
6. **Reverse-view startup delay** — on engine start (ACC-in) cardv does a software
   `reboot` (confirmed: `g_system_restart_flag`, `system("sleep 1 && reboot &")`,
   "ACC IN"/"Don't power off!"), probably to reconfigure resolution. The device is
   otherwise alive on B+ when ACC is low (reverse works parked). Suppressing the
   reboot *might* cut the delay but may break the driving-mode resolution — trigger
   is behind the stripped/PIC wall. *Medium, needs on-device `strace`.* See
   [`acc-power-boot.md`](acc-power-boot.md).

If you're the next one: read the ownership table first, then pick from this list by
appetite. Good luck. 🔧
