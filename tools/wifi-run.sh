#!/usr/bin/env bash
#
# wifi-run.sh — on macOS: switch Wi-Fi to the dashcam AP, run a command, then
# switch back to the original network (even if the command fails).
#
# Usage:
#   DASHCAM_SSID="WOLFBOX_XXXX" ./wifi-run.sh ./UploadAndTry.sh ../ui/euiapp
#   DASHCAM_SSID=... DASHCAM_PASS=... DEV_IP=192.168.1.1 ./wifi-run.sh <cmd...>
#
# Notes:
#   - Open dashcam AP: leave DASHCAM_PASS unset.
#   - A password on the command line is visible in `ps`/shell history; prefer an
#     open AP, or accept the first-time keychain prompt instead.
#   - The first join may pop a macOS permission/keychain dialog — approve it.
#
set -euo pipefail
: "${DASHCAM_SSID:?set DASHCAM_SSID=... (the dashcam Wi-Fi name)}"
DEV_IP="${DEV_IP:-192.168.1.1}"

# locate the Wi-Fi interface (e.g. en0)
WIFI_DEV=$(networksetup -listallhardwareports \
  | awk '/Hardware Port: (Wi-Fi|AirPort)/{getline; print $2; exit}')
[ -n "$WIFI_DEV" ] || { echo "ERROR: no Wi-Fi interface found"; exit 1; }

ORIG=$(networksetup -getairportnetwork "$WIFI_DEV" | sed 's/^Current Wi-Fi Network: //')
echo ">> Wi-Fi iface: $WIFI_DEV   currently on: ${ORIG:-<none>}"

# Where to return after the command: HOME_SSID if set, else the original network.
restore() {
  local target="${HOME_SSID:-$ORIG}" cur i
  [ -n "$target" ] || return 0
  printf '%s' "$target" | grep -qi 'not associated' && return 0
  echo ">> switching back to: $target"
  for i in 1 2 3; do
    if [ -n "${HOME_PASS:-}" ]; then
      networksetup -setairportnetwork "$WIFI_DEV" "$target" "$HOME_PASS" >/dev/null 2>&1 || true
    else
      networksetup -setairportnetwork "$WIFI_DEV" "$target" >/dev/null 2>&1 || true
    fi
    sleep 3
    cur=$(networksetup -getairportnetwork "$WIFI_DEV" | sed 's/^Current Wi-Fi Network: //')
    [ "$cur" = "$target" ] && { echo ">> back on: $cur"; return 0; }
  done
  echo ">> WARNING: still on '${cur:-?}', not '$target'. If MiniMe is secured and"
  echo "   not in the keychain, pass HOME_PASS=... ; or switch Wi-Fi manually."
}
trap restore EXIT

echo ">> joining: $DASHCAM_SSID"
if [ -n "${DASHCAM_PASS:-}" ]; then
  networksetup -setairportnetwork "$WIFI_DEV" "$DASHCAM_SSID" "$DASHCAM_PASS"
else
  networksetup -setairportnetwork "$WIFI_DEV" "$DASHCAM_SSID"
fi

echo ">> waiting for dashcam at $DEV_IP ..."
ok=0
for _ in $(seq 1 25); do
  if ping -c1 -t1 "$DEV_IP" >/dev/null 2>&1; then ok=1; break; fi
  sleep 1
done
[ "$ok" = 1 ] || { echo "ERROR: dashcam $DEV_IP not reachable after join"; exit 1; }

echo ">> running: $*"
"$@"
