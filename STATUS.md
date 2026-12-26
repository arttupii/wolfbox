# WOLFBOX G850 Pro — custom firmware/UI status

> **Continuing this project? Read [`docs/HANDOFF.md`](docs/HANDOFF.md) first** —
> it has the big picture, the key architecture lesson (who owns what), the parkline
> outcome, build/deploy, gotchas, and open paths. This file is the detailed checklist.

Snapshot of what is reverse-engineered, what runs, and what is still open.
Everything below runs from **/tmp** (original binaries untouched, fully reversible):
kill the stock program, copy ours to /tmp, run it. See `tools/`.

## Hardware / platform (verified)
- SigmaStar SSC8838G (ARM Cortex-A7, armhf, glibc), Linux 4.9.227, BusyBox 1.20.2, U-Boot (no secure boot).
- SD upgrade image unencrypted/unsigned.
- **Root access**: UART console (no password), telnet (`busybox telnetd`, **root password empty**), GoAhead CGI (unauth, runs as root).
- Persistence: rootfs = volatile initramfs; UBI volumes `/config`, `/customer`, `/oneed_cust` persist. Boot hooks: `/customer/wifi/rcInsDriver.sh`, `/oneed_cust/sensor_insmod.sh`.
- Toolchain: **Zig** cross-compiles to the device's exact glibc 2.30 (`zig cc -target arm-linux-gnueabihf.2.30`), off-device, no vendor SDK — see `docs/HANDOFF.md`. (Earlier "glibc toolchains fail — kernel too old" was the toolchain's 5.10 minimum, not the device; Zig sidesteps it. The old musl static path still works too.)

## What WORKS
| Area | Detail |
|---|---|
| Framebuffer | `/dev/fb0` 480×1920, 32bpp ARGB8888, double-buffered (present via `FBIOPAN_DISPLAY`), physically rotated 90° |
| Backlight | PWM `pwmchip0/pwm3`; keep-alive re-asserts `enable=1` (cardv idle timer turns it off) |
| Touch | event2 "Goodix", Type-B MT; 90° rotation + Y mirror to fb coords |
| cardv IPC | SysV msg queue: `ftok("/tmp/Cardv_Recv",0x112)` → `msgget` → `msgsnd`, msg `{long=1; i32 code; i32 len; data}` |
| View switch | front `0xa02`, both (split) `0xa01`, rear-full `0xa1f`, rear-zoom `0xa03` |
| Vertical pan | rear-zoom / reverse: `0xa1e` with ASCII **relative** pixel delta (cardv holds abs pos, applies delta); 5px deadzone |
| Record | ON `0x301` / OFF `0x302` (`carimpl_VideoFunc_StartRecording`) |
| Snapshot | `0x401` (`carimpl_VideoFunc_Capture`) |
| Lock / emergency | `0x601` (`VideoFunc_StartEmergRecording` / `app_protect_switch`) |
| Reverse detect | **GPIO47, active-low** (`/sys/class/gpio/gpio47/value`); 0 = reversing. cardv switches the camera itself; our UI reads the same node (debounced) to enable pan + show indicator |
| Carback display | full `0xa1f` / zoom `0xa04` (`app_disp_small_carback`); parkline variant `0xa21` |
| Own UI | icon toolbar (record/view/snap/lock/mic/brightness/settings) drawn via canvas (screen→rotated-fb) + vector icons; record & reverse indicators |
| Dev workflow | `tools/RunAndWatch.sh` (streams program output over nc), `UploadAndTry.sh`, `wifi-run.sh` (Mac Wi-Fi hop → dashcam AP → back to home SSID) |

## What does NOT work yet / known issues
| Item | State |
|---|---|
| **Parklines (reverse guides)** | **Two drawers** (see HANDOFF): full-reverse lines = euiapp `EBackline` (fixable via the `screenOriginY_Rcw` code-cave patch, `parkline-fix/`); zoom-reverse lines = **cardv** MI_RGN `DrawLine` (cardv stripped+PIC → big, `BackCaroffset` has no effect). Zoom not reasonably fixable → **reported to WOLFBOX** for a firmware fix. |
| Mic button | **Wired** — toggles `Camera.Menu.SoundRecord` via nvconf (applies next clip/reboot) |
| Brightness button | **Wired** — PWM `pwm3/duty_cycle`, **INVERTED** (low duty = bright); ping-pong 100/75/50/30% (live). Floored at 30% so it never blanks the screen |
| Front vertical | **Working.** Front-view drag sends `0xa1c` with a signed ASCII "%d" delta (same transport as `0xa1e`). Earlier lock was an empty payload; `0xa1d` is inert and unused; direction = data sign |
| Settings menu | All settings are nvconf vars `Camera.Menu.*` (type 0, `/customer/wifi/nvconf`); own-UI settings screen = nvconf editor (config.c helper exists) |
| Playback / file browser | Reversed (M5) — see `docs/playback-and-files.md`; needs glibc-dynamic module |
| UI orientation | `UI_FLIP` compile flag exists if the toolbar lands upside-down / wrong edge — not yet confirmed on device |
| `0xa22` (swap pip), `0xa1c`/`0xa1d` | Semantics only partially pinned |

## Camera offsets (per mode, from cardv)
- Front full: `Foffset` / `FFullOffset` / `Fcam_Offset`, crop `stCropWinRect_F_FULL`
- Rear full: `RFullOffset`, crop `stCropWinRect_R_FULL`
- Rear zoom: crop `stCropWinRect_R_FULL_ZOOM`
- Reverse: `BackCarOffset` (`Camera.Menu.BackCaroffset`), crop `stCropWinRect_BackCar`

## Milestones
- [x] M1 framebuffer pixels
- [x] M2 touch
- [x] M2.5 view switching + vertical pan
- [x] M3 record / snapshot / lock
- [x] reverse auto-detect (GPIO47)
- [x] icon toolbar UI
- [ ] front vertical offset (Foffset menu route)
- [ ] M4 correct parklines — own-UI overlay + calibration mode (design decided; see `docs/reverse-engineering.md` §15)
- [ ] M5 file browser + video playback (reversed: `app_rep_*` over libDCF + MI/FFmpeg; needs a glibc-dynamic module — see `docs/playback-and-files.md`)

## Parkline fix on the ORIGINAL binary (built, stalled on device)
Tooling: `parkline-fix/` — version-tolerant Thumb patcher (no keystone; extracts
euiapp straight from the `.bin`), code cave via PT_NOTE→PT_LOAD, runs the patched
copy from /tmp (reversible). It subtracts the live `screenOriginY_Rcw` from the
carback backline points in `EBackline::ToScreen`.

Root cause (confirmed): `screenOriginY_Rcw` (@0x8423c) is computed and kept live but
**never applied to the backline** — the front twin `screenOriginY` *is* applied by
`mydraw_ai_adas`. Not a dead branch to flip; the offset simply isn't wired in.

On-device findings:
- `ToScreen` has **two** point-projection branches. Patching **branch 0 (carback)**
  moved the **full** reverse lines (proof the patch runs) but not the **zoom**
  lines, and live `screenOriginY_Rcw` read ~0 at test time.
- Patching **branch 1 (normal)** moved lines but **broke touch** — that branch's
  output also feeds `EBackline::HitTest`.

Conclusion: the zoom-reverse lines likely come from a third source, and the
draw/hit-test coupling makes in-place patching fragile.
**Recommended: draw the lines in the own UI (M4)** — we control draw + pan offset
(we send the `0xa1e` deltas), sidestepping cardv reads and the shared hit-test.
Full detail: `docs/reverse-engineering.md` §13–15, `parkline-fix/investigation.md`.
