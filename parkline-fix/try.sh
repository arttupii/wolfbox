#!/usr/bin/env bash
#
# try.sh — test / calibrate the parkline fix. No Wi-Fi switching: connect your
# Mac to the dash cam's AP (WOLFBOX-G850pro-...) yourself first, then run this.
# It patches euiapp from the firmware .bin, deploys it to /tmp, and streams the
# UI's output live. Ctrl-C stops it. Original binary untouched (reboot to revert).
#
#   parkline-fix/try.sh <firmware.bin> [sign] [shift]
#     sign   - (default) | +      flip if the lines move the wrong way
#     shift  0 (default) | 1 | 2   right-shift the offset if they move too far
#
#   parkline-fix/try.sh SigmastarUpgradeSD_SSC8838G.bin
#   parkline-fix/try.sh fw.bin + 0
#   parkline-fix/try.sh fw.bin - 1
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
BIN="${1:?usage: try.sh <firmware.bin> [sign +|-] [shift N]}"
SIGN="${2:--}"
SHIFT="${3:-0}"

echo ">> parkline try: bin=$BIN  sign=$SIGN  shift=$SHIFT"
echo ">> make sure your Mac is on the dash cam's Wi-Fi (WOLFBOX-G850pro-...)."
echo ">> engage reverse and adjust the vertical view; the lines should track."
echo ">> wrong way -> rerun with '+' ; moves too far -> rerun with shift 1 or 2"
echo

BRANCH="${BRANCH:-0}"   # 0 = carback/full reverse, 1 = normal/zoom
echo ">> branch=$BRANCH (0=carback/full, 1=normal/zoom)"

if [ -n "${CONST:-}" ]; then
  echo ">> DEBUG const=$CONST (ignores screenOriginY_Rcw). If the reverse guide"
  echo ">> lines JUMP, we're patching the branch that's actually drawn."
  echo
  exec "$HERE/deploy_patched.sh" "$BIN" -- \
       --branch "$BRANCH" --sign "$SIGN" --shift "$SHIFT" --const "$CONST"
fi

exec "$HERE/deploy_patched.sh" "$BIN" -- \
     --branch "$BRANCH" --sign "$SIGN" --shift "$SHIFT"
