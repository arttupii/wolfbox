# WOLFBOX G850 Pro — reverse-engineering reference

Single consolidated reference for everyone who wants to continue this. Detailed
sub-notes live alongside this file (`firmware-analysis.md`,
`parkline-offset-bug.md`, `ownui-interfaces.md`, `persistence-and-dev-workflow.md`,
`measure-delta-y.md`); `../STATUS.md` has the short what-works list; `../parkline-fix/`
has the binary-patch tooling and its investigation.

All addresses below are for the analysed build (euiapp
sha1 `5e869d80e7e0…`, firmware `sysVer 20261221150823`). The tooling resolves
addresses dynamically from symbols where it can, so it survives updates.

---

## 1. Platform
- SoC: SigmaStar **SSC8838G** (ARM Cortex-A7, armhf/glibc). Linux 4.9.227,
  BusyBox 1.20.2, U-Boot (no secure boot). SD upgrade image unencrypted/unsigned.
- Cross-compile: static **musl** (`arm-unknown-linux-musleabihf-`). glibc
  toolchains target kernel 5.10 and fail on 4.9 ("kernel too old").

## 2. Root access
- UART console: `::respawn:-/bin/sh`, no password.
- telnet: `busybox telnetd`; **root password empty** (`crypt("","qd")`).
- GoAhead CGI: unauthenticated, runs as root.

## 3. Firmware image layout
SigmaStar SD upgrade `.bin` begins with a text U-Boot script
(`# File Partition: …`, `fatload mmc 0 <addr> $(SdUpgradeImage) <SIZE> <OFFSET>`).
Partitions are UBI volumes on `ubi0`. The UI lives in **oneed_cust**:
```
ubi create oneed_cust 0xA60000
fatload mmc 0 0x21000000 $(SdUpgradeImage) 0x991000 0x218e000   # SIZE OFFSET
```
The volume data at that offset is a **raw UBIFS** image (magic `0x06101831`),
extracted with `ubireader_extract_files`. euiapp is at `UI/ol_ui/euiapp`; cardv at
`rootfs_x/root/bootconfig/bin/cardv`. `../parkline-fix/patch_parkline.py` does this
extraction automatically from the `.bin`.

## 4. Persistence & dev workflow
- rootfs = volatile gzip-cpio initramfs. UBI volumes `/config`, `/customer`,
  `/oneed_cust` persist. Boot hooks: `/customer/wifi/rcInsDriver.sh`,
  `/oneed_cust/sensor_insmod.sh`.
- **Never overwrite the original.** Dev loop: kill the stock program, copy the new
  one to `/tmp`, run it. See `../tools/` (`RunAndWatch.sh`, `UploadAndTry.sh`,
  `wifi-run.sh`).

## 5. Display
- `/dev/fb0`: **480×1920, 32bpp ARGB8888**, double-buffered (present via
  `FBIOPAN_DISPLAY`), physically rotated 90° (portrait fb → landscape screen).
  Alpha 0 = transparent (video shows through), 0xFF = opaque.
- Our UI draws in landscape "screen" coords and maps to the rotated fb via a
  canvas layer (`../ui/src/canvas.c`): `fx = (fbw-1) - sy`, `fy = sx`.

## 6. Backlight
- PWM `/sys/class/pwm/pwmchip0/pwm3/` — `enable` 0/1, `period` 50000,
  `duty_cycle` 35000. `echo 1 > enable` wakes the screen; cardv's idle timer
  (LcdSaveTime) turns it off, so our UI re-asserts it.

## 7. Touch
- event2 "Goodix Capacitive TouchScreen" (event0=accelerometer, event1=adc-keys).
  Type-B MT: code53=X (~0..1920), code54=Y (~0..480), code330=BTN_TOUCH.
- Landscape; map to fb with a 90° rotation and **Y mirror**:
  `cx=(ty-ty_min)*(fbw-1)/range; cx=(fbw-1)-cx; cy=(tx-tx_min)*(fbh-1)/range`.

## 8. cardv IPC
Transport reversed from `IPC_MsgToCardv_SendMsg`:
`ftok("/tmp/Cardv_Recv", 0x112)` → `msgget(key,0)` → `msgsnd`, message
`{long mtype=1; int32 code; int32 len; char data[len];}`, `msgsz = 8+len`.
Replicable from a musl binary with raw SysV IPC (`../ui/src/cardv.c`).

### Verified codes
| Code | Meaning | Source |
|---|---|---|
| `0xa02` | front | `app_pip_tpmoveX`, `onClick` |
| `0xa01` | both / split | `app_pip_tpmoveX` |
| `0xa03` | rear zoom | `app_pip_tpmoveX` |
| `0xa22` | rear (swap/alt) | `app_pip_tpmoveX` |
| `0xa1f` | rear full (carback) | `app_disp_small_carback(1)` |
| `0xa04` | rear zoom (carback) | `app_disp_small_carback(0)` |
| `0xa21` | carback + parkline | `app_disp_small_carback_parkline(1)` |
| `0xa1e` | **rear-zoom vertical pan**, data = ASCII `%d` delta | `app_pip_tpmoveY` zoom path |
| `0xa1c`/`0xa1d` | non-zoom 3-state cycle | `app_pip_tpmoveY` %3 path |
| `0x301`/`0x302` | record ON / OFF | `carimpl_VideoFunc_StartRecording(bool)` |
| `0x401` | photo | `carimpl_VideoFunc_Capture` |
| `0x601` | lock / emergency rec | `carimpl_VideoFunc_StartEmergRecording`, `app_protect_switch` |

## 9. Vertical pan (the "move the view up/down" feature)
`eview_stream_media::onMouseMove` (@0x29c78) → `app_pip_tpmoveY` (@0x57c15):
- `dy = event.y - this->lastY` (field 0xa0); **5px deadzone**; `lastY` updated only
  when a delta is emitted.
- In zoom (view `[0x8c]==4`) or carback: sends **`0xa1e`** with `sprintf("%d", dy)`
  — a **relative pixel delta**. cardv holds the absolute crop and applies it.
- Otherwise: `byte[0x39] % 3` → `0xa1c` / `0xa1d` (3 discrete presets). The front
  camera uses this path; driving it live destabilised cardv (stuck on front), so
  front vertical is better done via the Foffset setting.

## 10. Camera offsets & crops (cardv)
Each mode has its own vertical offset and crop window:
| Mode | offset (nvconf) | crop struct |
|---|---|---|
| Front full | `Camera.Menu.Foffset` / `FFullOffset` / `Fcam_Offset` | `stCropWinRect_F_FULL` |
| Rear full | `RFullOffset` | `stCropWinRect_R_FULL` |
| Rear zoom | — | `stCropWinRect_R_FULL_ZOOM` |
| Reverse (carback) | `Camera.Menu.BackCaroffset` | `stCropWinRect_BackCar` |

euiapp mirrors two of these as live globals (see §13).

## 11. Reverse detection
`cardv_car_back_det` polls **GPIO47** (`/sys/class/gpio/gpio47/value`),
**active-low**: `0` = reversing → sets carback status `[0x6c0]=1`, enters
`carback_line_mode`, LCD on, `UdpSendMsg(1)`; `1` = released →
`exit_carback_line_mode`, `UdpSendMsg(2)`. cardv switches the camera itself; our UI
reads the same node (debounced) only to enable pan + show an indicator.

## 12. Our own UI
`../ui/` is a from-scratch replacement (musl static `euiapp`): framebuffer draw,
touch, backlight keep-alive, cardv IPC, an icon toolbar, camera-view cycling,
vertical pan (rear-zoom/reverse), record/photo/lock, and GPIO47 auto-reverse.
It does **not** need any vendor SDK — the UI is plain `/dev/fb0`.

## 13. Parklines (reverse guide lines) — geometry & the bug
Classes: `EBackline` (`Load`, `ToScreen`, `Render`, `HitTest`, `CalcSegment`,
`LineProjX`), view `eview_set_parkline`.

**Projection** `app_coord_toScreen` (@0x56d94): pure scale, **no offset term**:
```
screen_x = (coord_x * cfg[+0x64]) >> 11
screen_y = (coord_y * cfg[+0x68]) >> 11
```

**`EBackline::ToScreen` (@0x2fdd8)** picks one of two point sets by
`app_carback_info()` (reversing or not) and projects 4 points via
`app_coord_toScreen`, storing packed `(x<<0 | y<<16)` to `this+0x28,+0x2c,+0x30,+0x34`:
- **Branch 0 — carback (reversing)**: input fields `+0x00..+0x0c`; this draws the
  **full reverse** view's lines. Detour-patchable at the last store `0x2fe4e`
  (`str r3,[r4,#0x34]; b 0x2fe92`).
- **Branch 1 — normal**: input fields `+0x10..+0x1c` (the saved vertices from
  `app_setting_get(0x34)`); drives other views, **and its output feeds
  `EBackline::HitTest` for touch** — shifting it breaks touch (learned on device).

**The dead wiring.** euiapp keeps two live vertical-origin globals, parallel
front/rear:
- `screenOriginY` (@0x84238) — front
- `screenOriginY_Rcw` (@0x8423c) — rear/reverse

Both are initialised in `Check_Screen_location` (@0x29bbc):
`screenOriginY = 0x258 - Foffset`, `screenOriginY_Rcw = 0x258 - Roffset` (0x258=600),
and updated live in `eview_stream_media::onMessage` (@0x29470): state byte
`[0x39]==1 → screenOriginY = step*10`, `==2 → screenOriginY_Rcw = step*10`.
The **front** one is consumed — `mydraw_ai_adas` (@0x26db2) applies it as
`drawY = coordY - screenOriginY`. The **rear** one, `screenOriginY_Rcw`, is
computed and kept live but **never applied to the backline**. That is the whole
bug: cardv shifts the rear crop by `BackCaroffset` while euiapp draws the lines
from fixed coords with no matching shift.

## 14. The binary-patch attempt (status: stalled, instructive)
`../parkline-fix/` injects a code cave (new R+X segment via repurposed PT_NOTE)
that subtracts `screenOriginY_Rcw` from the carback points' Y in `ToScreen`,
mirroring the front ADAS path. Pure-Python Thumb assembly (no keystone),
version-tolerant (symbols + disasm), extracts euiapp from the `.bin`, runs the
patched copy from /tmp. On-device findings:
- Patching **branch 0** moved the **full** reverse lines (good proof it runs), but
  not the **zoom** reverse lines the user cares about, and the live
  `screenOriginY_Rcw` appeared ~0 at test time.
- Patching **branch 1** moved lines but **broke touch** (shared with `HitTest`).

Conclusion: the zoom-reverse lines likely come from a third place / different crop,
and the draw-vs-hit-test coupling makes in-place patching fragile.

## 15. Recommendation — draw the lines in our own UI (M4)
Reimplementing the whole euiapp (a custom C++ UI toolkit, ~1.2MB) is weeks of work
and pointless — our own UI already replaces it. But drawing **correct parklines in
our own UI** is moderate and sidesteps every problem above: we control both the
drawing and the pan offset (we send the `0xa1e` deltas, so we know the cumulative
Y directly — no cardv read, no shared hit-test).
Steps: read default vertices (`app_setting 0x34`, 16 bytes = 4 points) + the scale
factors; draw the 4-point guides when reversing + zoomed; offset Y by our own pan
state; optionally make points draggable.

### M4 design (own UI) — decided
- On reverse (GPIO47, as now), default to the **normal/full** rear view, **not**
  forced zoom. The user chooses zoom or full (the existing view buttons). The
  reverse *state* still comes from the GPIO pin.
- Our UI draws **only the guide lines as an overlay** on top of the (cardv-driven)
  video — it does not touch cardv's point sets or the stock `ToScreen`/`HitTest`,
  so nothing breaks touch. The lines are ours, in our framebuffer layer.
- Line **calibration is its own mode/feature** in the own UI: a dedicated screen to
  adjust the 4 line points, persisted (e.g. to our own config, or back to
  `app_setting 0x34`). Keeps calibration out of the live reverse view.
- Because the lines are ours and we know the pan offset (we send the `0xa1e`
  deltas), tracking is correct by construction — no cardv read, no shared state.

This is why the stock-binary patch was dropped: in the stock UI the drawn and
hit-test coordinates are the same field, so shifting lines broke touch; in our own
UI the lines are a separate overlay with no such coupling.

## 16. Key addresses
**euiapp**: `EBackline::ToScreen` 0x2fdd8 · `app_coord_toScreen` 0x56d94 ·
`app_coord_toVideo` 0x56b0c · `EBackline::Load` 0x2fda8 · `EBackline::HitTest`
0x2fc8c · `EBackline::CalcSegment` 0x30470 · `onMSG_BackCar` 0x34f74 ·
`app_pip_tpmoveX` 0x579cc · `app_pip_tpmoveY` 0x57c15 · `app_disp_small_carback`
0x57d45 · `app_disp_small_carback_parkline` 0x57d75 · `Check_Screen_location`
0x29bbc · `eview_stream_media::onMouseMove` 0x29c78 · `::onMessage` 0x29470 ·
`mydraw_ai_adas` 0x26db2 · `Carimpl_isCarBack` 0x4cd43 · `app_carback_info` 0x57da4
· `screenOriginY` 0x84238 · `screenOriginY_Rcw` 0x8423c · backline vertices setting
id `0x34`.
**cardv**: `cardv_car_back_det(_init)` (GPIO47) · `cardv_gpio_get_val` 0x81c04 ·
`SetFcam_Offset`/`setFFullOffset`/`setRFullOffset`/`setBackCarOffset` ·
`video_pipe_process_cmd` 0x623cc · crop structs `stCropWinRect_*` 0xecd80-0xecd98.

## 17. Open questions / next steps
- Where the **zoom-reverse** guide lines are actually projected (third source?).
- Whether `screenOriginY_Rcw` updates during a zoom-reverse vertical adjust, or a
  different global holds the zoom crop offset.
- Front vertical offset via the `Foffset` setting path (safe, non-live).
- **M4**: draw parklines in our own UI (recommended home for the fix).
