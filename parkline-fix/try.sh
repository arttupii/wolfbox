#!/usr/bin/env bash
#
# try.sh — one-shot runner to test / calibrate the parkline fix on the device.
# Wraps: Wi-Fi hop -> patch (from the firmware .bin) -> deploy from /tmp -> live output.
#
#   parkline-fix/try.sh <firmware.bin> [sign] [shift]
#     sign   - (default) | +      flip if the lines move the wrong way
#     shift  0 (default) | 1 | 2   right-shift the offset if they move too far
#
#   # first time, give your home Wi-Fi password:
#   HOME_PASS="mypass" parkline-fix/try.sh SigmastarUpgradeSD_SSC8838G.bin
#   # then calibrate:
#   HOME_PASS="mypass" parkline-fix/try.sh fw.bin + 0
#   HOME_PASS="mypass" parkline-fix/try.sh fw.bin - 1
#
# SSIDs/passwords can be overridden via env. Ctrl-C stops the running UI.
# Reverting: reboot the dash cam, or run the stock euiapp — original is untouched.
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
BIN="${1:?usage: try.sh <firmware.bin> [sign +|-] [shift N]}"
SIGN="${2:--}"
SHIFT="${3:-0}"

: "${DASHCAM_SSID:=WOLFBOX-G850pro-9749}"
: "${DASHCAM_PASS:=12345678}"
: "${HOME_SSID:=MiniMe}"
: "${HOME_PASS:?set HOME_PASS=your '$HOME_SSID' Wi-Fi password (not hard-coded)}"
export DASHCAM_SSID DASHCAM_PASS HOME_SSID HOME_PASS

echo ">> parkline try: bin=$BIN  sign=$SIGN  shift=$SHIFT"
echo ">> engage reverse and adjust the vertical view; the lines should track."
echo ">> wrong way -> rerun with '+' ; moves too far -> rerun with shift 1 or 2"
echo

exec "$HERE/../tools/wifi-run.sh" "$HERE/deploy_patched.sh" "$BIN" -- \
     --sign "$SIGN" --shift "$SHIFT"
