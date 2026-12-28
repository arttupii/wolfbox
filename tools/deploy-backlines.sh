#!/usr/bin/env bash
#
# deploy-backlines.sh — push the reverse-guide-line overlay to the dash cam over
# its Wi-Fi and (optionally) run it. Unlike deploy-ownui.sh this does NOT kill
# euiapp: backlines runs ALONGSIDE the stock app and only draws on fb0 while
# reversing. The ORIGINAL is never touched — the binary lives in /tmp, reboot
# reverts everything. No Wi-Fi switching — join the cam's AP yourself first.
#
#   tools/deploy-backlines.sh            # transfer to /tmp/backlines, print next steps
#   tools/deploy-backlines.sh test       # transfer + run `backlines test` (stream, Ctrl-C)
#   tools/deploy-backlines.sh daemon      # transfer + start the daemon in background
#   tools/deploy-backlines.sh path/to/bin # transfer a specific binary
#   DEV=192.168.1.1 tools/deploy-backlines.sh ...  # override cam IP
#
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/.." && pwd)"

DEV="${DEV:-192.168.1.1}"
TELNET_PORT="${TELNET_PORT:-23}"
HTTP_PORT="${HTTP_PORT:-8099}"
TMP="/tmp/backlines"
LDPATH="/lib"

# 1) action + binary.  NOTE: don't append shell comments after the command in zsh
# (macOS default) — zsh doesn't treat '#' as a comment interactively, so it lands
# in $1. Pass only a real action (test|daemon) or a binary path, or nothing.
ACTION="deploy"
LOCAL="$ROOT/backlines/backlines"
EXPLICIT=0
case "${1:-}" in
  test)   ACTION="test" ;;
  daemon) ACTION="daemon" ;;
  "" )    ACTION="deploy" ;;
  *)      LOCAL="$1"; EXPLICIT=1 ;;     # explicit path
esac
if [ "$EXPLICIT" = 0 ]; then
  # rebuild when missing OR any source is newer than the binary (avoids shipping
  # a stale build after a git pull)
  NEWEST_SRC="$(ls -t "$ROOT/backlines/backlines.c" "$ROOT/backlines/build.sh" \
                   "$ROOT"/ui/src/*.c "$ROOT"/ui/src/*.h 2>/dev/null | head -1)"
  if [ ! -f "$LOCAL" ] || { [ -n "$NEWEST_SRC" ] && [ "$NEWEST_SRC" -nt "$LOCAL" ]; }; then
    echo ">> building with Zig (source newer than binary or binary missing)"
    ZIG="${ZIG:-}" sh "$ROOT/backlines/build.sh"
  fi
elif [ ! -f "$LOCAL" ]; then
  echo "ERROR: '$LOCAL' not found (pass test|daemon, a binary path, or nothing)"; exit 1
fi
[ -f "$LOCAL" ] || { echo "ERROR: no binary to deploy ($LOCAL)"; exit 1; }
echo ">> binary: $LOCAL ($(du -h "$LOCAL" | cut -f1)), action: $ACTION"

# 2) this Mac's IP on the cam network
IFACE="$(route -n get "$DEV" 2>/dev/null | awk '/interface:/{print $2}')"
MACIP="${MACIP:-$(ipconfig getifaddr "$IFACE" 2>/dev/null || true)}"
[ -n "${MACIP:-}" ] || { echo "ERROR: this Mac has no IP on $DEV's network — join the cam's Wi-Fi first"; exit 1; }

# 3) serve the binary over HTTP for the cam to fetch
SERVE_DIR="$(mktemp -d)"
cp "$LOCAL" "$SERVE_DIR/backlines"
( cd "$SERVE_DIR" && exec python3 -m http.server "$HTTP_PORT" --bind "$MACIP" ) >/dev/null 2>&1 &
HTTP_PID=$!
trap 'kill "$HTTP_PID" 2>/dev/null || true; rm -rf "$SERVE_DIR"' EXIT
sleep 1
echo ">> Mac $MACIP:$HTTP_PORT  ->  cam $DEV   (reboot reverts; original untouched)"

# 4) build the remote command for the chosen action
FETCH="wget -q http://$MACIP:$HTTP_PORT/backlines -O $TMP && chmod 755 $TMP && export LD_LIBRARY_PATH=$LDPATH"
case "$ACTION" in
  deploy)
    RUN_CMD="$FETCH && echo __OK__ && ls -l $TMP; exit"
    STREAM="once" ;;
  test)
    # stream test output; Ctrl-C here closes the telnet (device clears on next run/reboot)
    RUN_CMD="$FETCH && echo __RUN__ && exec $TMP test 2>&1"
    STREAM="follow" ;;
  daemon)
    # detach so closing telnet doesn't HUP it; try setsid, then nohup, then plain
    RUN_CMD="$FETCH && { setsid $TMP >/tmp/backlines.log 2>&1 & } 2>/dev/null || { nohup $TMP >/tmp/backlines.log 2>&1 & } || ($TMP >/tmp/backlines.log 2>&1 &); sleep 1; echo __OK__ && ps | grep '[b]acklines'; exit"
    STREAM="once" ;;
esac

# 5) telnet in (root, empty pw) and run
if [ "$STREAM" = follow ]; then
  { sleep 2; printf 'root\n'; sleep 2; printf '\n'; sleep 2; printf '%s\n' "$RUN_CMD"; tail -f /dev/null; } \
    | nc "$DEV" "$TELNET_PORT" 2>/dev/null | LC_ALL=C tr -cd '\11\12\15\40-\176'
else
  { sleep 2; printf 'root\n'; sleep 2; printf '\n'; sleep 2; printf '%s\n' "$RUN_CMD"; sleep 3; } \
    | nc "$DEV" "$TELNET_PORT" 2>/dev/null | LC_ALL=C tr -cd '\11\12\15\40-\176'
  if [ "$ACTION" = deploy ]; then
    cat <<EOF

>> deployed to $TMP. next, in a telnet (root / empty pw):
     /tmp/backlines test              # bench view, Ctrl-C to stop
     /tmp/backlines zoom yoff <n>     # calibrate (hot-reload)
     /tmp/backlines zoom width <n>
     /tmp/backlines zoom up|down <n>
     /tmp/backlines &                 # run overlay daemon (zoom reverse only)
EOF
  fi
fi
