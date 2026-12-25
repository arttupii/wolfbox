#!/usr/bin/env bash
#
# RunAndWatch.sh — deploy the UI and stream its stdout/stderr to THIS terminal.
# Like UploadAndTry.sh, but runs the binary in the foreground over telnet so you
# see fb:/touch:/ev lines live, without opening telnet yourself. Ctrl-C stops it.
#
#   ./RunAndWatch.sh [./euiapp]
#   DASHCAM_SSID=... HOME_SSID="MiniMe" ../tools/wifi-run.sh ../tools/RunAndWatch.sh ./euiapp
#
set -euo pipefail

DEV="${DEV:-192.168.1.1}"
LOCAL="${1:-./euiapp}"
REMOTE_DIR="/oneed_cust/UI/ol_ui"
TMP="/tmp/euiapp"
HTTP_PORT="${HTTP_PORT:-8099}"
TELNET_PORT="${TELNET_PORT:-23}"

# resolve the binary relative to the current dir (try common spots)
if [ ! -f "$LOCAL" ]; then
  for c in ./euiapp ui/euiapp ../ui/euiapp; do [ -f "$c" ] && { LOCAL="$c"; break; }; done
fi
[ -f "$LOCAL" ] || { echo "ERROR: binary not found: $LOCAL (build it with ui/build.sh first)"; exit 1; }

IFACE="$(route -n get "$DEV" 2>/dev/null | awk '/interface:/{print $2}')"
MACIP="${MACIP:-$(ipconfig getifaddr "$IFACE" 2>/dev/null || true)}"
[ -n "${MACIP:-}" ] || { echo "ERROR: couldn't find this Mac's IP on the dashcam network"; exit 1; }

SERVE_DIR="$(mktemp -d)"
cp "$LOCAL" "$SERVE_DIR/euiapp"
( cd "$SERVE_DIR" && exec python3 -m http.server "$HTTP_PORT" --bind "$MACIP" ) >/dev/null 2>&1 &
HTTP_PID=$!
disown "$HTTP_PID" 2>/dev/null || true
trap 'kill "$HTTP_PID" 2>/dev/null || true; rm -rf "$SERVE_DIR"' EXIT
sleep 1

echo ">> Mac: $MACIP:$HTTP_PORT   Laite: $DEV   (Ctrl-C lopettaa)"

# kill old, fetch new, then exec in the FOREGROUND so output streams back over nc
RUN_CMD="killall euiapp 2>/dev/null; kill -9 \$(ps | grep '[e]uiapp' | awk '{print \$1}') 2>/dev/null; sleep 1; wget -q http://$MACIP:$HTTP_PORT/euiapp -O $TMP && chmod 755 $TMP && cd $REMOTE_DIR && echo __RUN__ && exec $TMP 2>&1"

{
  sleep 2
  printf 'root\n'; sleep 2
  printf '\n';     sleep 2
  printf '%s\n' "$RUN_CMD"
  tail -f /dev/null              # hold the connection open so output keeps streaming
} | nc "$DEV" "$TELNET_PORT" 2>/dev/null | LC_ALL=C tr -cd '\11\12\15\40-\176'
