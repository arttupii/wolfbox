# Custom UI (own euiapp replacement)

A from-scratch UI application for the WOLFBOX G850 Pro, replacing the stock
`euiapp` while **reusing** cardv (camera pipeline, recording, RTSP) and the MI SDK
libraries underneath. The win that makes this tractable: the UI layer is a plain
**Linux framebuffer**, not an MI_GFX surface.

## Why this is feasible here

- **Display** = `/dev/fb0`, a hardware-composited layer: **480×1920, ARGB1555**
  (see `../parts/.../oneed_cust/fbdev.ini`). Draw pixels directly; alpha bit 0 =
  transparent (video shows through), 1 = opaque. **No vendor SDK needed for the UI.**
- **Touch** = `/dev/input/event0` (standard Linux evdev).
- **Camera/video** = leave `cardv` running; it drives the video layers beneath our
  fb layer. We control it via IPC / `/tmp/cardv_fifo`.
- **Dev loop** = hot-swap from `/tmp` via `../tools/UploadAndTry.sh` — the stock
  binary is never overwritten, and a reboot restores stock (tmpfs). Can't brick.

See `../docs/ownui-interfaces.md` for the interface map.

## Dependencies (cross-compiler)

Install ONE ARM Linux toolchain.

macOS (Homebrew) — prebuilt, recommended:

```sh
brew tap messense/macos-cross-toolchains
brew install arm-unknown-linux-musleabihf    # -> arm-unknown-linux-musleabihf-gcc (preferred)
```

**Use the musl toolchain, not glibc.** The device kernel is **4.9.227**, but the
messense *glibc* toolchain is built with `--enable-kernel=5.10`, so a static glibc
binary aborts on the device with `FATAL: kernel too old`. musl has no kernel-minimum
gate, so a static musl binary runs fine on the old kernel. (The glibc formula
`arm-unknown-linux-gnueabihf` builds, but the result won't run here.)

Homebrew removed formula `--with-*` options, so the old `musl-cross --with-arm-hf`
no longer works — use the tap above.

Linux (Debian/Ubuntu): `sudo apt install gcc-arm-linux-gnueabihf`

## Build & run

```sh
./build.sh                            # auto-detects the toolchain -> ./euiapp (static armhf)
../tools/UploadAndTry.sh ./euiapp     # kills stock euiapp, runs ours from /tmp
```

`./build.sh <prefix->` forces a toolchain; `make` is also available with the same
flags (`make CROSS=arm-linux-musleabihf-`).

M1 success = you see our red banner + crosshair + two green guide lines on the
mirror, composited over the live camera image. Reboot to return to stock.

## Milestones

- **M1 — pixels on screen** *(this skeleton)*: mmap `/dev/fb0`, draw. Proves
  toolchain + framebuffer + dev loop. libc only.
- **M2 — touch**: read `/dev/input/event0`, hit-testing, a tappable control.
- **M3 — control cardv**: record start/stop, preview, reverse, RTSP — via
  `/tmp/cardv_fifo` first, then the IPC command codes.
- **M4 — rear view + correct backline**: compute the guide lines from the live
  view transform (crop-Y + scale) so they track all **3** view states — the bug
  the stock UI has (`../docs/parkline-offset-bug.md`).
- **M5+** — menus, settings (nvconf), playback (libDCF), ADAS display, etc.

## Layout

```
ui/
  Makefile        cross-compile -> euiapp (static armhf)
  src/fb.h fb.c   framebuffer access + ARGB1555 drawing
  src/main.c      M1 skeleton
```
