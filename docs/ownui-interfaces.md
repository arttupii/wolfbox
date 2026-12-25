# Interface map for the custom UI

What a from-scratch `euiapp` replacement talks to. Derived from the symboled stock
`euiapp` and `default.ini`/`fbdev.ini`. Entries marked *(confirm)* still need
on-device verification.

## Display — Linux framebuffer (the big win)

- `/dev/fb0`, hardware-composited UI layer. **Confirmed on device** (fbdev.ini's
  ARGB1555 claim is wrong): **480×1920, 32 bpp ARGB8888** (R@16 G@8 B@0 A@24),
  stride 1920 B. Alpha 0 = transparent (video shows through), 0xFF = opaque.
- **Double-buffered** → you must `FBIOPAN_DISPLAY` (pan to yoffset 0) to present,
  otherwise writes land in the hidden buffer and nothing shows. See `ui/src/fb.c`
  (`fb_flush`). Map the whole virtual area (`yres_virtual`).
- **Rotated**: the fb is 480×1920 (portrait) but the mirror is physically
  landscape → our coords appear rotated 90°. Add a rotation in the fb layer for M4.
- Query geometry/stride/bitfields at runtime (`FBIOGET_VSCREENINFO/FSCREENINFO`),
  don't hardcode.
- Stock UI confirms this path: opens `/dev/fb0`, mmaps it; `MI_GFX_QuickFill` is
  only an accelerated-fill helper (optional for us).

## Backlight — PWM (keep the screen on)

- Panel backlight is a PWM: `/sys/class/pwm/pwmchip0/pwm3/` — `enable` (0/1),
  `period` (50000 ns), `duty_cycle` (e.g. 35000 = 70%). **`echo 1 > enable` wakes
  the screen**; brightness is `duty_cycle`.
- cardv runs an idle timer (`LcdSaveTime` / `LCDPowerSaveDetection` → `Lcd_BL_Off`)
  and sets `enable=0`; stock euiapp reset it on activity. Our UI re-asserts
  `enable=1` (`ui/src/bl.c`, ~2 Hz) — one re-assert is enough, no flicker. cardv
  also exposes `lcdbri <0-100>` / `bri <0-100>` and `Lcd_BL_ForceOn`.

## Video layers (cardv-owned)

- cardv drives the camera video on separate MI_DISP layers beneath our fb layer.
- Show/hide/clear a video port: `MI_DISP_ShowInputPort` / `MI_DISP_HideInputPort` /
  `MI_DISP_ClearInputPortBuffer` (used by stock euiapp).
- Preview layouts (`default.ini`, `PreviewModeNum=5`): rear = `InChn 5`.
  Preview2 = rear full-height 1:1 (`InCropH=1920`) panned via `InCropY`;
  Preview3 = rear 2:1 compressed into `H=960` ("whole view fits"). The 3 reverse
  view states switch among these. *(confirm exact mode per state)*

## Touch — evdev

- `/dev/input/event0` (Goodix). Standard `struct input_event` (EV_ABS
  ABS_X/ABS_Y/ABS_MT_*, EV_KEY BTN_TOUCH).
- TP resolution from `Carimpl_GetTouchPanelResolution` / `app_getTouchPanelResolution`;
  scale raw → panel (480×1920). *(confirm axis ranges on device)*

## cardv control — IPC + fifo

Two channels (see `../docs/parkline-offset-bug.md` and cardv analysis):

- **Text fifo** `/tmp/cardv_fifo`: `rec 1` / `rec 0`, `rtsp 1`, `adas_enable <n>`,
  `tt <n>`, `quit`.
- **Message codes** via `IPC_MsgToCardv_SendMsg` (libIPC_msg). Reversed transport
  — a **System V message queue**, replicable from our own musl binary with raw
  SysV IPC (no vendor lib needed):

  ```c
  key_t k = ftok("/tmp/Cardv_Recv", 0x112);   // proj id 0x112
  int   q = msgget(k, 0);                      // cardv created it (IPC_CREAT|0660)
  struct { long mtype; int32_t code; int32_t len; char data[128]; } m;
  m.mtype = 1; m.code = <code>; m.len = <n>;   // view switch: len 0
  msgsnd(q, &m, 8 + m.len, 0);                 // msgsz = 8 + len
  ```

  Codes: record on `0x0301`, off `0x0302`; capture `0x0401`; lock `0x0601`;
  reverse view `0xa04` (full rear) / `0xa21`; pan `0xa1c` / `0xa1d` / `0xa1e`.
  Preview cam-index cycle (front/rear/both) goes a different path
  (`carimpl_GeneralFunc_SetPreviewCamIdx` → `carimpl_ExecCmdHandler` text cmd) —
  map those codes by testing on device.
  Reverse state is readable (`Carimpl_isCarBack` → a byte global).

The fifo (`rec`/`rtsp`/image params) is still the trivial shell path; the SysV
queue above drives view switching and the rest.

## Settings

- Stock uses `app_setting_get(id)` / `app_setting_set` (nvconf-backed).
  Known id: **`0x34` = backline vertices** (16 bytes = 4 points, int16 x,y),
  read by `EBackline::Load`.
- nvconf keys `Camera.Menu.*` (e.g. `BackLineVal`, `BacklineStatus`, `Roffset`).
  `nvconf get 0 <key>` / `nvconf set 0 <key> <v>` at runtime.
- For our UI: reuse the same nvconf keys so stock and custom interoperate, or keep
  our own store.

## Coordinate transform (for M4 backline)

Stock `app_coord_toScreen`: `screen = (model * displaycfg[+0x64/+0x68]) >> 11`
(Q11 scale, no offset). For our UI we compute line screen coords directly from the
live view transform (crop-Y + scale per state), which fixes the stock parkline bug
for free.
