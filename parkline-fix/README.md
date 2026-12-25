# parkline-fix

Investigation + (eventually) a patch to fix the reverse guide lines in the
**original** euiapp, so they track the vertical view adjustment instead of
staying put. Everything here is designed to run as a patched euiapp from **/tmp**
(stock binary untouched, fully reversible).

- `investigation.md` — reverse-engineering findings and the verdict.
- `patch_parkline.py` — the binary patcher (PT_NOTE→PT_LOAD code cave + detour).
- `deploy_patched.sh` — patch the stock euiapp and run it from /tmp with live output.
- `try.sh` — one-shot calibration runner (Wi-Fi hop + patch + deploy + sign/shift).

## The patch
A 48-byte code cave (new R+X segment at vaddr `0x300000`, made by repurposing the
unused PT_NOTE program header) subtracts the live rear vertical origin
`screenOriginY_Rcw` from the 4 carback backline points in `EBackline::ToScreen`.
Detour: the 4 bytes at `0x2fe4e` (`str r3,[r4,#0x34]; b 0x2fe92`) become
`b.w 0x300000`; the cave redoes the store, fixes the Y of all 4 points, and returns
to `0x2fe92`. euiapp is **ET_EXEC**, so the cave uses absolute addressing. The stock
binary is never modified — output is `euiapp.patched`, run from /tmp (reversible).

## Usage
Input can be the **firmware .bin directly** (recommended) or an euiapp ELF.
Dependencies (capstone, pyelftools, ubi_reader) **install
themselves on first run** — no manual `pip` needed (set `PARKLINE_NO_INSTALL=1`
to opt out and manage them yourself).
```sh
# straight from the firmware .bin (parses the U-Boot script, carves the
# oneed_cust UBIFS, extracts euiapp with ubireader, then patches):
python3 parkline-fix/patch_parkline.py <firmware.bin> -o /tmp/euiapp.patched

# patch + run on device (Wi-Fi hop):
DASHCAM_SSID="WOLFBOX-G850pro-9749" DASHCAM_PASS="12345678" \
  HOME_SSID="MiniMe" HOME_PASS="<minime>" \
  tools/wifi-run.sh parkline-fix/deploy_patched.sh <firmware.bin>
```

### Version-tolerant — survives firmware updates
Nothing is hard-coded. The patcher reads the oneed_cust offset from the firmware
script, resolves `EBackline::ToScreen` and `screenOriginY_Rcw` from the symbol
table, and disassembles ToScreen's carback branch to find the detour point, the
four point-store offsets, and the join address dynamically. It aborts safely if
the detour site isn't the expected `str;b`, or if symbols are missing (then send
the .bin and the fix is re-derived). So updating firmware is fine — just re-run it
on the new .bin.

## Quick test / calibrate (try.sh)
```sh
# first run (give your home Wi-Fi password once):
HOME_PASS="mypass" parkline-fix/try.sh SigmastarUpgradeSD_SSC8838G.bin
# then, if needed:
HOME_PASS="mypass" parkline-fix/try.sh fw.bin + 0     # flip direction
HOME_PASS="mypass" parkline-fix/try.sh fw.bin - 1     # smaller motion
```
Args: `<firmware.bin> [sign +|-] [shift N]`. SSIDs default to the WOLFBOX AP and
`MiniMe`; override via `DASHCAM_SSID`/`HOME_SSID`/`DASHCAM_PASS` env.

## Calibration
The offset source is correct; only sign and scale may need tuning on device:
- `--sign -` (default, matches the ADAS `coord - origin`) or `--sign +`
- `--shift N` right-shifts the offset before applying (if lines move too far)

Engage reverse and adjust the vertical view: the lines should now track. If they
move the wrong way, flip `--sign`; if they move too much / too little, try
`--shift 1`/`2` or report the ratio and I'll scale precisely.

See `../docs/parkline-offset-bug.md` for the original root-cause analysis and
`../STATUS.md` for overall project state.
