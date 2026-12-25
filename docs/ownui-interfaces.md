# Interface map for the custom UI

What a from-scratch `euiapp` replacement talks to. Derived from the symboled stock
`euiapp` and `default.ini`/`fbdev.ini`. Entries marked *(confirm)* still need
on-device verification.

## Display — Linux framebuffer (the big win)

- `/dev/fb0`, hardware-composited UI layer. From `fbdev.ini`:
  `FB_WIDTH=480 FB_HEIGHT=1920`, `FB_HWWIN_FORMAT=5` → **ARGB1555**, `HWLAYER_ID=1`,
  z-order table present. 2 bytes/px, ~1.8 MB.
- Draw by mmap: alpha bit (0x8000) = opaque, else transparent (video shows through).
- Query real geometry/stride at runtime via `FBIOGET_VSCREENINFO/FSCREENINFO`
  (don't hardcode) — see `ui/src/fb.c`.
- Stock UI confirms this path: opens `/dev/fb0`, mmaps it (`frameBuffer`,
  "cannot open framebuffer device"), uses `MI_GFX_QuickFill` only for accelerated
  fills (optional for us).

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
- **Message codes** via the IPC sender (stock euiapp calls a send wrapper at
  `blx 0x13c08`; cardv side sends via `0x4e66c`). Codes seen:
  - record on `0x0301`, off `0x0302`; capture `0x0401`; lock `0x0601`
  - reverse view (onZoom 2-state): `0xa04` / `0xa21`
  - reverse view (pip tpmoveY, 3-state): `0xa1c` / `0xa1d` / `0xa1e`
  *(confirm the wire format of the send wrapper: code in r0, args r1/r2)*

Start with the fifo (trivial from a shell) for M3; reverse the wrapper for the
binary IPC later.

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
