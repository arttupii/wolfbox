#!/usr/bin/env bash
#
# build.sh — build the custom UI (euiapp) for the WOLFBOX G850 Pro (armhf).
#
# Auto-detects an installed ARM Linux cross-compiler, builds a STATIC binary
# (M1 uses only libc, so static avoids any glibc-version mismatch with the device),
# and emits ./euiapp ready for ../tools/UploadAndTry.sh.
#
# Usage:
#   ./build.sh                      # auto-detect toolchain
#   ./build.sh arm-linux-gnueabihf- # force a toolchain prefix
#   CROSS=... ./build.sh            # same, via env
#
# macOS deps (Homebrew, prebuilt — recommended):
#   brew tap messense/macos-cross-toolchains
#   brew install arm-unknown-linux-gnueabihf     # -> arm-unknown-linux-gnueabihf-gcc
#   # musl variant also works: brew install arm-unknown-linux-musleabihf
#   # (Homebrew removed formula --with-* options, so musl-cross --with-arm-hf no longer works.)
#
# Linux deps (Debian/Ubuntu):
#   sudo apt install gcc-arm-linux-gnueabihf
#
set -euo pipefail
cd "$(dirname "$0")"

CANDIDATES=(
  "${CROSS:-}"
  "${1:-}"
  arm-unknown-linux-musleabihf-
  arm-linux-musleabihf-
  arm-unknown-linux-gnueabihf-
  arm-linux-gnueabihf-
  armv7-unknown-linux-gnueabihf-
)

CROSS_PREFIX=""
for c in "${CANDIDATES[@]}"; do
  [ -n "$c" ] || continue
  if command -v "${c}gcc" >/dev/null 2>&1; then CROSS_PREFIX="$c"; break; fi
done

if [ -z "$CROSS_PREFIX" ]; then
  cat >&2 <<'EOF'
ERROR: no ARM Linux cross-compiler found.

Install one (macOS, pick ONE):
  brew install FiloSottile/musl-cross/musl-cross --with-arm-hf      # static musl (recommended)
  # or, prebuilt glibc:
  brew tap messense/macos-cross-toolchains && brew install arm-unknown-linux-gnueabihf

Then re-run ./build.sh  (or: ./build.sh <prefix-> to force one).
EOF
  exit 1
fi

CC="${CROSS_PREFIX}gcc"
echo ">> toolchain: $CC"

CFLAGS="-O2 -Wall -Wextra -marm -march=armv7-a -mfpu=neon -mfloat-abi=hard"
LDFLAGS="-static"

$CC $CFLAGS src/main.c src/fb.c src/bl.c src/input.c src/cardv.c -o euiapp $LDFLAGS
echo ">> built ./euiapp"
file euiapp 2>/dev/null || true
echo ">> deploy:  ../tools/UploadAndTry.sh ./euiapp"
