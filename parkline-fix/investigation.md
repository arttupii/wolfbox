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

## The fix (Option B — code cave + detour)
Inject a vertical offset into the **carback** branch of `ToScreen`, before each
point is projected:
```
for each carback point p (fields +0x00..+0x0c):
    p.y += rearOffset        // model-space Y, same space as the stored vertices
    screen = app_coord_toScreen(p)   // existing >>11 scale then handles it
```
Adding the offset in **model space** (before the scale) is cleanest: one add per
point, same units as the saved vertices.

### What the stub needs
1. **The live offset value.** euiapp already references `Camera.Menu.Roffset` /
   `Camera.Menu.Foffset`; read the reverse offset via `app_setting_get(<id>)`
   (the vertices use id `0x34`; the Roffset id is TODO) or from cardv's carback
   status. Must be the value cardv actually crops by.
2. **Sign + scale calibration** on device (which direction, and whether the offset
   is 1:1 with the stored-vertex Y units or needs a factor).
3. **Cave space.** `ToScreen` (0xd0 B) is too tight to edit in place; detour to a
   cave. Candidates: trailing padding after small functions, or dead carback
   helpers (`app_disp_small_carback_parkline` path). ~15–25 Thumb instructions.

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
- [ ] exact `app_setting_get` id (or cardv status field) for the reverse crop offset
- [ ] model-space vs screen-space add point (prefer model space, before `>>11`)
- [ ] cave address + detour encoding
- [ ] on-device sign/scale calibration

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
| backline vertices setting id | `0x34` (`app_setting_get`) |
