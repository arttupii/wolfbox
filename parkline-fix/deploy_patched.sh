#!/usr/bin/env bash
#
# deploy_patched.sh — patch the stock euiapp and run the patched copy from /tmp
# with live output, so you can test / calibrate the parkline fix.
#
#   # one-off:
#   parkline-fix/deploy_patched.sh <stock-euiapp>
#
#   # over Wi-Fi hop, with calibration args passed to the patcher:
#   DASHCAM_SSID="WOLFBOX-G850pro-9749" DASHCAM_PASS="12345678" \
#     HOME_SSID="MiniMe" HOME_PASS="<minime>" \
#     tools/wifi-run.sh parkline-fix/deploy_patched.sh <stock-euiapp> -- --sign - --shift 0
#
# Get <stock-euiapp> from the firmware extraction, or off the device:
#   (telnet) cp /oneed_cust/UI/ol_ui/euiapp /tmp/euiapp.stock   # then pull it
#
# This replaces the FULL stock UI with the patched stock UI (not our custom UI).
# Revert = reboot, or run the original euiapp. Original file untouched.
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
STOCK="${1:?usage: deploy_patched.sh <stock-euiapp> [-- patcher args]}"; shift || true
# allow optional "--" then extra patcher args (e.g. --sign + --shift 1)
[ "${1:-}" = "--" ] && shift || true
OUT="/tmp/euiapp.patched"

python3 "$HERE/patch_parkline.py" "$STOCK" -o "$OUT" "$@"
exec "$HERE/../tools/RunAndWatch.sh" "$OUT"
