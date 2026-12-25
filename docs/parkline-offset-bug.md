# Reversing guide lines vs. vertical view offset — root-cause analysis

## Symptom

The current firmware lets you shift the rear-camera view **vertically** (the
display is not tall, so it shows a cropped window of a taller sensor image). The
reversing guide lines (backline) do **not** track this adjustment — move the view
and the lines no longer line up with the ground.

## Subsystems involved

- **Vertical view offset** — menu key `Camera.Menu.Roffset` (rear) / `Foffset`
  (front). euiapp UI: `view_set_rear_vp.xml`, `set rear_vp` / `get rear vp`,
  `app_TransformPosition`, `"saving position: %d"`. In cardv it is applied at
  runtime as an **SCL/ISP input-crop Y shift** (`MI_SCL_SetInputPortCrop`,
  `MI_ISP_SetInputPortCrop`, `Disp:Preview%dWin%dInCropY`, `Set/GetRcam_OffSet`).
- **Backline overlay** — `BacklineStatus` (on/off), `BklineDisp` (display), line
  position values `BackLineVal` / `AdasLineVal` / `BsdLineVal`. Drawing uses
  `DrawLine` and the OSD/MI_RGN path in cardv, and `MI_GFX_QuickFill` in euiapp.

## Binary evidence (cardv, SSC8838G build)

`cardv` is stripped; analysed with capstone (Thumb-2) + the `.data` config table.

- `DrawLine @ 0x918f8` is a **generic 2-point line rasterizer**:
  `DrawLine(ctx, color, x0, y0, x1, y1, thickness)` (slope-interpolation loop,
  pixel-plot at `0x9189c`). It carries no knowledge of the backline itself.
- cardv registers **99** `Camera.Menu.*` keys in its `.data` config table. Of the
  relevant ones:

  | Key | Status in cardv |
  |-----|-----------------|
  | `Camera.Menu.BacklineStatus` | **registered** (.data pointer) |
  | `Camera.Menu.BklineDisp` | **registered** |
  | `Camera.Menu.BackLineVal` / `AdasLineVal` / `BsdLineVal` | **string absent** — exist only in euiapp |
  | `Camera.Menu.Roffset` / `Foffset` | string present but **orphan** — not registered, not referenced |
  | `Camera.Menu.BackCaroffset` | string present but **orphan** — dead |

## Root cause

The backline geometry and the vertical crop offset are **two decoupled
subsystems**:

1. The line **position** lives only in euiapp (`BackLineVal`); cardv does not read
   it through config.
2. The vertical offset (`Roffset`) is driven at runtime (rear_vp command +
   SCL/ISP input-crop Y), **not** through cardv's config path.
3. `Camera.Menu.BackCaroffset` — the field that looks intended to compensate the
   backline for the rear offset — is **dead code**: present as a string, never
   registered, never referenced.

Nothing propagates the crop-Y offset into the line coordinates, so shifting the
view moves the ground but not the lines.

## Fix direction

The position data (`BackLineVal`) and the transform/draw logic
(`app_TransformPosition`, `eview_set_parkline`, `MI_GFX_QuickFill`) are in
**euiapp, which is *not* stripped (debug_info)**. So the fix belongs there:
transform `BackLineVal` by the current rear vertical offset before drawing, so the
lines follow the cropped view.

This is ideal for the dev loop: euiapp is readable with symbols and hot-swappable
via `tools/UploadAndTry.sh`.

## Open / next step

Not yet pinned down (needs a proper decompile): the exact pixel-Y formula in the
stripped cardv OSD path, and whether the final reversing lines are rasterised by
cardv (OSD/`DrawLine`) or by euiapp (`MI_GFX`). The next move is to read
euiapp's `app_TransformPosition` and `eview_set_parkline::onOK` (unstripped) to
locate the exact transform and the cleanest patch point.
