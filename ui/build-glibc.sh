#!/bin/sh
# Build the own UI as a glibc-2.30 armhf dynamic binary, using Zig as the
# cross-compiler (no vendor toolchain needed). Zig targets the device's exact
# glibc version, and we link against the device's own vendor .so's.
#
# Works the SAME on macOS and Linux — Zig is a self-contained cross-compiler that
# bundles the glibc headers/stubs for every target, so it cross-compiles from any
# host. Install it either way:
#   macOS:  brew install zig              (or download from ziglang.org)
#   any:    pip install ziglang           (then this script finds it)
#
# Build:
#   ./build-glibc.sh                      # base UI only
#   VSYS=/path/to/device/lib ./build-glibc.sh   # with browser/player
#
# VSYS must hold the device libraries (from the firmware rootfs /lib): libDCF.so,
# libmi_*.so, libavformat/avcodec/avutil (symlink the versioned names to plain
# libav*.so). Leave VSYS unset to build the base UI (no browser/player) only.
set -e
# find a zig: explicit $ZIG, else `zig` on PATH (brew), else pip's ziglang
if [ -z "$ZIG" ]; then
    if command -v zig >/dev/null 2>&1; then ZIG="zig"
    elif python3 -c "import ziglang" >/dev/null 2>&1; then ZIG="python3 -m ziglang"
    else echo "error: no zig found. 'brew install zig' or 'pip install ziglang'" >&2; exit 1
    fi
fi
TGT="arm-linux-gnueabihf.2.30"       # device runs glibc 2.30, ld-linux-armhf.so.3
OUT="${OUT:-ownui}"

CFLAGS="-O2 -Isrc -ffunction-sections -fdata-sections"
LDFLAGS="-lm -Wl,--gc-sections"

if [ -n "$VSYS" ]; then
    # Build a local link farm so -l<name> resolves, without touching $VSYS and
    # without you hand-making the libav version symlinks. Versioned vendor libs
    # (libavformat.so.58.x -> libavformat.so) get an unversioned alias here.
    FARM="${FARM:-./vsys-link}"; mkdir -p "$FARM"
    for f in "$VSYS"/lib*.so*; do [ -e "$f" ] && ln -sf "$f" "$FARM/$(basename "$f")"; done
    for base in libavformat libavcodec libavutil libswresample libswscale; do
        [ -e "$FARM/$base.so" ] && continue
        v=$(ls "$VSYS/$base.so".* 2>/dev/null | head -1) && [ -n "$v" ] && ln -sf "$v" "$FARM/$base.so"
    done
    LDFLAGS="$LDFLAGS -L$FARM -lDCF -lmi_sys -lmi_vdec -lmi_disp -lmi_ao -lmi_gfx \
             -lmi_scl -lmi_jpd -lavformat -lavcodec -lavutil \
             -Wl,--allow-shlib-undefined -Wl,-rpath,/lib"
    CFLAGS="$CFLAGS -DWITH_PLAYBACK=1"
fi

$ZIG cc -target "$TGT" $CFLAGS src/*.c $LDFLAGS -o "$OUT"
echo "built: $OUT"
