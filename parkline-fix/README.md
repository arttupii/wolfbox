# parkline-fix

Investigation + (eventually) a patch to fix the reverse guide lines in the
**original** euiapp, so they track the vertical view adjustment instead of
staying put. Everything here is designed to run as a patched euiapp from **/tmp**
(stock binary untouched, fully reversible).

- `investigation.md` — reverse-engineering findings and the verdict.
- `patch_parkline.py` — the binary patcher (PT_NOTE→PT_LOAD code cave + detour).
- `deploy_patched.sh` — patch the stock euiapp and run it from /tmp with live output.

## The patch
A 48-byte code cave (new R+X segment at vaddr `0x300000`, made by repurposing the
unused PT_NOTE program header) subtracts the live rear vertical origin
`screenOriginY_Rcw` from the 4 carback backline points in `EBackline::ToScreen`.
Detour: the 4 bytes at `0x2fe4e` (`str r3,[r4,#0x34]; b 0x2fe92`) become
`b.w 0x300000`; the cave redoes the store, fixes the Y of all 4 points, and returns
to `0x2fe92`. euiapp is **ET_EXEC**, so the cave uses absolute addressing. The stock
binary is never modified — output is `euiapp.patched`, run from /tmp (reversible).

## Usage
```sh
pip install keystone-engine capstone

# patch only:
python3 parkline-fix/patch_parkline.py <stock-euiapp> -o /tmp/euiapp.patched

# patch + run on device (Wi-Fi hop):
DASHCAM_SSID="WOLFBOX-G850pro-9749" DASHCAM_PASS="12345678" \
  HOME_SSID="MiniMe" HOME_PASS="<minime>" \
  tools/wifi-run.sh parkline-fix/deploy_patched.sh <stock-euiapp>
```
Get `<stock-euiapp>` from the firmware extraction, or copy it off the device
(`/oneed_cust/UI/ol_ui/euiapp`).

### Version safety — do NOT update firmware
The patch addresses are hard-coded for the analysed euiapp build. **A newer
firmware would have different addresses**, so updating would break the patch, not
help it. The patcher guards against this: it checks a byte signature at the detour
site (`0x2fe4e`) and an anchor (`0x29c0e`) and **refuses** if they don't match,
printing the input's sha1. If it refuses, pull the euiapp off *your* device and
send it — the addresses get re-derived for your exact build. Best practice: patch
the euiapp pulled from your own device; the guard confirms the match.

## Calibration
The offset source is correct; only sign and scale may need tuning on device:
- `--sign -` (default, matches the ADAS `coord - origin`) or `--sign +`
- `--shift N` right-shifts the offset before applying (if lines move too far)

Engage reverse and adjust the vertical view: the lines should now track. If they
move the wrong way, flip `--sign`; if they move too much / too little, try
`--shift 1`/`2` or report the ratio and I'll scale precisely.

See `../docs/parkline-offset-bug.md` for the original root-cause analysis and
`../STATUS.md` for overall project state.
