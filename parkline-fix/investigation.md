# Original-binary parkline fix — investigation

**Question:** is fixing the reverse guide lines in stock euiapp a 1–2 instruction
flip (re-enable dead `BackCaroffset` code), or a code-cave job?

**Verdict: code-cave job (Option B).** There is **no dead offset path to re-enable** —
the projection simply has no offset term at all. Effort is moderate (small Thumb
stub + detour), not a trivial flip. Details below.

## How the stock line projection works (euiapp, verified by disasm)

`EBackline::ToScreen()` @ `0x2fdd8`:
- Reads `app_carback_info()` as a **boolean** (reversing or not).
- Reversing → projects the **carback point set** at object fields `+0x00,+0x04,+0x08,+0x0c`.
- Not reversing → projects the **normal point set** at `+0x10,+0x14,+0x18,+0x1c`.
- Each point goes through `app_coord_toScreen`; results stored at `+0x28..+0x34`.
- **The reverse Y crop offset is never read here.** `app_carback_info` is used only
  as a 0/1 selector, not as an offset.

`app_coord_toScreen()` @ `0x56d94`:
```
screen_x = (coord_x * cfg[+0x64]) >> 11      // rounded
screen_y = (coord_y * cfg[+0x68]) >> 11      // rounded
return pack(x_lo16, y_hi16)
```
Pure linear scale on **both** axes. **No offset slot, no additive term, nothing
gated off.** So there is nothing to "switch on".

`EBackline::Load()` @ `0x2fda8`:
- `app_setting_get(0x34)` → the saved backline vertices (16 bytes) → copied to the
  **normal** point set (`+0x10..`). Then calls `ToScreen`.
- The carback point set (`+0x00..`) is a separate copy; it is **not** offset by the
  reverse crop.

`onMSG_BackCar(reversing, …)` @ `0x34f74`:
- Only creates/destroys the rear_vp view (`view_set_rear_vp`); it does **not** feed a
  crop offset into the backline. The helper it calls (`0x36670`) is the generic view
  registrar ("view is existed! exception"), unrelated to line geometry.

## Why the lines don't track
cardv shifts the **camera crop** vertically by `Camera.Menu.BackCaroffset` /
`Roffset` (see `../STATUS.md`). euiapp draws the lines from fixed model coordinates
scaled by `>>11` with **no matching vertical shift**, so the image moves under the
lines. The offset exists only on the cardv side; euiapp's projection never consumes it.

## The dead wiring — found precisely

euiapp keeps two vertical-origin globals, front and rear, exactly parallel:
- `screenOriginY`     @ `0x84238`  (front)
- `screenOriginY_Rcw` @ `0x8423c`  (rear / reverse)

**Both are computed and kept live:**
- `Check_Screen_location` @ `0x29bbc` initialises them from settings:
  `screenOriginY = 0x258 - Foffset`, `screenOriginY_Rcw = 0x258 - Roffset` (0x258 = 600).
- `eview_stream_media::onMessage` @ `0x29470` updates them when the user adjusts the
  vertical view: state byte `[0x39]==1` → `screenOriginY = step*10`; `==2` →
  `screenOriginY_Rcw = step*10`.

**The front one is consumed; the rear one is not:**
- `mydraw_ai_adas` @ `0x26db2` applies the front origin to the ADAS overlay:
  `drawY = coordY - screenOriginY`. The front overlay tracks correctly.
- **No function applies `screenOriginY_Rcw`.** `EBackline::ToScreen` projects the
  carback points with no reference to it. So the reverse guide lines never shift —
  that is the whole bug. The rear origin is computed, updated live, and ignored.

This is the "dead BackCaroffset": not a disabled branch to flip, but a live value
that was never wired into the backline projection. The matching front path proves
the intended formula (`coord - origin`).

## The fix (Option B — code cave + detour)
Mirror the ADAS path for the backline: in `EBackline::ToScreen`'s **carback branch**,
apply `screenOriginY_Rcw` to each of the 4 carback points' Y.
Inject a vertical offset into the **carback** branch of `ToScreen`, before each
point is projected:
```
for each carback point p (fields +0x00..+0x0c):
    p.y += rearOffset        // model-space Y, same space as the stored vertices
    screen = app_coord_toScreen(p)   // existing >>11 scale then handles it
```
Adding the offset in **model space** (before the scale) is cleanest: one add per
point, same units as the saved vertices.

### The offset value is already in memory
No settings lookup needed at draw time: use **`screenOriginY_Rcw` @ `0x8423c`**
(kept live by `onMessage`). This removes the earlier open question about the Roffset
`app_setting` id.

### Detour + stub sketch
`ToScreen` carback branch stores the 4 projected points at `[this+0x28,+0x2c,+0x30,
+0x34]` (each packed x=lo16, y=hi16), then `b 0x2fe92` at `0x2fe50`. Replace that
branch with a jump to a cave that fixes up the 4 Ys, then returns to `0x2fe92`:
```
    ldr   r5, =screenOriginY_Rcw ; r5 = &0x8423c (via GOT/pc-rel)
    ldr   r5, [r5]               ; off
    ldr   r4, [this]             ; this ptr (r7+4)
    ; for p in 0x28,0x2c,0x30,0x34:
    ldrsh r3, [r4, p+2]          ; y (hi16, signed)
    subs  r3, r3, r5             ; y - off   (sign per ADAS; calibrate)
    strh  r3, [r4, p+2]          ; write back hi16
    ...
    b     0x2fe92
```
Applying after projection (screen space) mirrors the stored-point layout; whether
the subtract should instead happen on the model-space input (before
`app_coord_toScreen`) is the one thing to confirm on device — the ADAS path
subtracts in its own draw space, so start with screen-space subtract and calibrate.

### Cave space
`ToScreen` (0xd0 B) is too tight to edit in place; detour to a cave. Candidates:
trailing padding after small functions, or an unused helper. ~15–25 Thumb insns.

### Deploy
Patch the euiapp **file**, run it from /tmp with the existing `tools/RunAndWatch.sh`
(kill stock euiapp, run patched). Stock binary and firmware image untouched;
revert = run the original. No UBI repack needed.

## Effort estimate
- RE remaining: find the Roffset `app_setting` id (or the shared carback-status
  field) and confirm the model-space add point. ~1 focused session.
- Patch: write + assemble the Thumb stub, pick a cave, detour `ToScreen`'s carback
  branch. ~1 session.
- On-device: calibrate sign/scale over a few RunAndWatch iterations.

Low risk (reversible via /tmp). Main uncertainty is the offset→Y scale, resolved by
iteration.

## Open items
- [x] offset source → `screenOriginY_Rcw` @ `0x8423c` (live; no settings lookup)
- [ ] screen-space (after projection) vs model-space (before `app_coord_toScreen`) —
      start screen-space, confirm on device
- [ ] cave address + detour encoding (replace `b 0x2fe92` at `0x2fe50`)
- [ ] on-device sign/scale calibration (ADAS uses `coord - origin`)

## Key addresses (euiapp)
| Symbol | Addr |
|---|---|
| `EBackline::ToScreen` | `0x2fdd8` |
| `app_coord_toScreen` | `0x56d94` |
| `app_coord_toVideo` (inverse) | `0x56b0c` |
| `EBackline::Load` | `0x2fda8` |
| `EBackline::CalcSegment` | `0x30470` |
| `EBackline::LineProjX` | `0x30406` |
| `onMSG_BackCar` | `0x34f74` |
| `view_set_rear_vp` (thunk) | `0x83bcc` |
| `screenOriginY` (front, used) | `0x84238` |
| `screenOriginY_Rcw` (rear, **dead for backline**) | `0x8423c` |
| `Check_Screen_location` (inits origins) | `0x29bbc` |
| `eview_stream_media::onMessage` (updates origins live) | `0x29470` |
| `mydraw_ai_adas` (applies front origin: `coord - origin`) | `0x26db2` |
| backline vertices setting id | `0x34` (`app_setting_get`) |
| detour point (`b 0x2fe92`) | `0x2fe50` |

## UPDATE — the zoom-reverse lines are drawn by CARDV, not euiapp
On-device the euiapp `ToScreen` patch moved the FULL-reverse lines but NOT the
zoom-reverse lines. Reason found: **cardv draws its own guide lines** into the
video via MI_RGN — strings in cardv: `DrawLine`, `MI_RGN_Create/UpdateCanvas/
AttachToChn`, `OSD_DrawVideoStamp`, `MenuSettingConfig()->uiBackLineStatus`,
`Camera.Menu.BacklineStatus`, and a backcar window log `BackCar WIN: %d, %d,
MOVE UP %d` with `getBackCarOffset`/`setBackCarOffset`/`BackCaroffset`/`Roffset`,
`R_BackCar_FULL`.

So the parkline fix is really TWO drawers:
1. **Full-reverse lines** = euiapp `EBackline` (OSD fb). Fix = the `ToScreen`
   carback-branch patch using `screenOriginY_Rcw` (above). Confirmed to move them.
2. **Zoom-reverse lines** = cardv MI_RGN `DrawLine`, drawn on the video. cardv also
   shifts the backcar crop window ("MOVE UP") by `BackCaroffset`. The zoom lines
   don't track because the line draw and the crop shift use different offsets (or
   the lines aren't shifted at all). This is the view the user actually uses.

### Next for the zoom view
- Quick empirical check (no reversing): vary `Camera.Menu.BackCaroffset` via
  `/customer/wifi/nvconf set 0 Camera.Menu.BackCaroffset <N>` and watch whether the
  zoom crop and/or the lines move. If both move together → settings-only fix. If
  only the crop moves → cardv patch needed on the DrawLine Y.
- RE: find the function behind `BackCar WIN …MOVE UP` (ADR-referenced @ rodata
  0xc1890) and the backcar `DrawLine` calls; check whether the line Y already
  includes the offset. Then either set the value or code-cave cardv like euiapp.
