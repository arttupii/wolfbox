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

## Confirmed from euiapp (unstripped) — exact fix point

euiapp draws the backline itself via a symboled `EBackline` class:
`EBackline::Render(canvas)` ← `EBackline::ToScreen()` ← `app_coord_toScreen()`.

`EBackline::ToScreen` (`0x2fdd8`) maps each stored vertex to screen coordinates by
calling `app_coord_toScreen(1, coord)` per vertex (4 vertices, two layouts chosen
by `app_carback_info`) and storing the results at object offsets `0x28`–`0x34`.

`app_coord_toScreen` (`0x56d94`) is a **pure linear scale**, no offset:

```
sx = (coord.x * displaycfg[+0x64]) >> 11      ; rounded (+0x7ff), Q11 fixed-point
sy = (coord.y * displaycfg[+0x68]) >> 11
return pack(sx, sy)
```

There is **no additive term** — the Y mapping is scale-only. The vertical view
adjustment is a video **crop-Y** applied in cardv (`MI_SCL_SetInputPortCrop`,
rear_vp / `Roffset`), which this transform never sees. So the lines scale to fixed
screen positions while the video pans beneath them → they drift off the ground.
Confirmed from **both** binaries: two subsystems, no shared offset; the bridge
field `BackCaroffset` is dead in cardv.

**Fix location:** in euiapp, add the current rear vertical offset (as screen px) to
the Y produced for the backline — either after each `app_coord_toScreen` call in
`EBackline::ToScreen`, or in a backline-specific wrapper (don't touch the shared
`app_coord_toScreen` directly; it's used elsewhere). euiapp already holds the
rear-vp value (it implements `set rear_vp`), so the whole fix stays in euiapp and
is hot-swappable via `tools/UploadAndTry.sh`.

Implementation note: we have no euiapp source, so this is a binary patch (insert a
`sub`/`add` on the Y result in `ToScreen`).

## Full mechanism (euiapp draw/recompute path)

```
EBackline::Load()      = app_setting_get(0x34) -> this+0x10 (4 model vertices) ; then ToScreen
EBackline::ToScreen()  = per vertex: app_coord_toScreen() = (model*scale)>>11, NO offset
EBackline::Render()    = draws cached screen coords this+0x28..0x34
```

Reversing view handlers (anonymous view with `onZoom`/`onInitialize`/`onDrawView`):

- `onDrawView` -> `app_parkline_render` -> `EBackline::Render`
- `onInitialize` -> `app_parkline_load` + `app_parkline_toScreen`
- **`onZoom(int)`** toggles a global view-state flag (0/1), then:
  - `app_disp_small_carback_parkline(flag)` -> sends cardv IPC cmd **`0xa21`** (flag=1)
    or **`0xa04`** (flag=0) via the IPC sender at `0x13c08`; cardv applies the
    matching SCL crop-Y.
  - `app_parkline_load` + `app_parkline_toScreen` (recompute) + `ef_update_unit` (redraw).

So the vertical view in reverse is a **two-position toggle** (not a continuous
pan), and **the recompute + redraw path is already wired** on every toggle. The
lines don't move only because `ToScreen` ignores the offset.

## Fix spec (B, live-correct, minimal)

In `EBackline::ToScreen` (or its wrapper `app_parkline_toScreen`): after
`app_coord_toScreen` returns each packed `(x,y)`, add `ΔY` to the Y half when the
view-state flag = 1, else add 0, before storing to `this+0x28..0x34`.

- The view-state flag global is readable from `onZoom`'s GOT reference.
- `ΔY` = the screen-pixel crop difference between cardv positions `0xa04` and
  `0xa21`. Obtain by one on-device measurement, or by reading cardv's `0xa21`/
  `0xa04` handlers.
- Because `onZoom` already calls `toScreen` + `ef_update_unit` on every toggle, the
  lines shift **live** when the view changes. No daemon, no per-frame hook; option
  A is unnecessary.

Patch placement: `ToScreen` (`0x2fdd8`, 0xd0 bytes) is full → use a trampoline /
code cave to add the flag-conditional Y add.
