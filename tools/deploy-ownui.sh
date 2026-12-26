#!/usr/bin/env bash
#
# deploy-ownui.sh — build (if needed) the glibc own UI, push it to the dash cam
# over its Wi-Fi, run it from /tmp and stream its output here. Ctrl-C stops it.
#
# The ORIGINAL is never touched: we only kill the running stock UI (euiapp) and
# run our binary from /tmp. Reboot (or rerun euiapp) reverts everything.
# No Wi-Fi switching — connect this Mac to the cam's AP (WOLFBOX-G850pro-...)
# yourself first.
#
#   tools/deploy-ownui.sh                 # builds ui/ownui if missing, deploys
#   tools/deploy-ownui.sh path/to/ownui   # deploy a specific binary
#   DEV=192.168.1.1 tools/deploy-ownui.sh # override cam IP
#
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/.." && pwd)"

DEV="${DEV:-192.168.1.1}"
TELNET_PORT="${TELNET_PORT:-23}"
HTTP_PORT="${HTTP_PORT:-8099}"
TMP="/tmp/ownui"
# device dirs that hold libc + the vendor .so's (libDCF/libmi_*/libav*)
LDPATH="/lib:/oneed_cust/UI/lib:/customer/wifi/lib"

# 1) locate or build the binary
LOCAL="${1:-$ROOT/ui/ownui}"
if [ ! -f "$LOCAL" ]; then
  echo ">> $LOCAL not found — building with Zig (ui/build-glibc.sh)"
  ( cd "$ROOT/ui" && OUT=ownui ./build-glibc.sh )
  LOCAL="$ROOT/ui/ownui"
fi
[ -f "$LOCAL" ] || { echo "ERROR: no binary to deploy ($LOCAL)"; exit 1; }
echo ">> binary: $LOCAL ($(du -h "$LOCAL" | cut -f1))"

# 2) find this Mac's IP on the cam network
IFACE="$(route -n get "$DEV" 2>/dev/null | awk '/interface:/{print $2}')"
MACIP="${MACIP:-$(ipconfig getifaddr "$IFACE" 2>/dev/null || true)}"
[ -n "${MACIP:-}" ] || { echo "ERROR: this Mac has no IP on $DEV's network — join the cam's Wi-Fi first"; exit 1; }

# 3) serve the binary over HTTP for the cam to fetch
SERVE_DIR="$(mktemp -d)"
cp "$LOCAL" "$SERVE_DIR/ownui"
( cd "$SERVE_DIR" && exec python3 -m http.server "$HTTP_PORT" --bind "$MACIP" ) >/dev/null 2>&1 &
HTTP_PID=$!
trap 'kill "$HTTP_PID" 2>/dev/null || true; rm -rf "$SERVE_DIR"' EXIT
sleep 1
echo ">> Mac $MACIP:$HTTP_PORT  ->  cam $DEV   (Ctrl-C quits; reboot reverts)"

# 4) telnet (root, empty pw): stop stock UI, fetch ours, run from /tmp, stream output.
#    cardv keeps running; we only replace the UI process. Original file untouched.
RUN_CMD="killall euiapp 2>/dev/null; kill -9 \$(ps | grep '[e]uiapp' | awk '{print \$1}') 2>/dev/null; sleep 1; \
wget -q http://$MACIP:$HTTP_PORT/ownui -O $TMP && chmod 755 $TMP && \
export LD_LIBRARY_PATH=$LDPATH && echo __RUN__ && exec $TMP 2>&1"

{
  sleep 2; printf 'root\n'
  sleep 2; printf '\n'
  sleep 2; printf '%s\n' "$RUN_CMD"
  tail -f /dev/null
} | nc "$DEV" "$TELNET_PORT" 2>/dev/null | LC_ALL=C tr -cd '\11\12\15\40-\176'
