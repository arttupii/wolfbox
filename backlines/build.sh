#!/bin/sh
# Build the reverse-guide-line overlay (glibc armhf, via Zig). Reuses the UI's
# fb/canvas/gpio/config modules. Output: backlines  -> deploy to /tmp, run as root.
set -e
HERE=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
UI="$HERE/../ui/src"
if [ -z "$ZIG" ]; then
    if command -v zig >/dev/null 2>&1; then ZIG="zig"
    elif python3 -c "import ziglang" >/dev/null 2>&1; then ZIG="python3 -m ziglang"
    else echo "error: no zig ('brew install zig' or 'pip install ziglang')" >&2; exit 1; fi
fi
$ZIG cc -target arm-linux-gnueabihf.2.30 -O2 -I"$UI" \
    "$HERE/backlines.c" "$UI/fb.c" "$UI/canvas.c" "$UI/gpio.c" "$UI/config.c" \
    -lm -o "$HERE/backlines"
echo "built: $HERE/backlines"
