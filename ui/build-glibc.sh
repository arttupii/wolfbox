#!/bin/sh
# Build the own UI as a glibc-2.30 armhf dynamic binary, using Zig as the
# cross-compiler (no vendor toolchain needed). Zig targets the device's exact
# glibc version, and we link against the device's own vendor .so's.
#
#   pip install ziglang           # or: have `zig` on PATH
#   VSYS=/path/to/device/lib ./build-glibc.sh
#
# VSYS must hold the device libraries (from the firmware rootfs /lib): libDCF.so,
# libmi_*.so, libavformat/avcodec/avutil (symlink the versioned names to plain
# libav*.so). Leave VSYS unset to build the base UI (no browser/player) only.
set -e
ZIG="${ZIG:-python3 -m ziglang}"
TGT="arm-linux-gnueabihf.2.30"       # device runs glibc 2.30, ld-linux-armhf.so.3
OUT="${OUT:-ownui}"

CFLAGS="-O2 -Isrc -ffunction-sections -fdata-sections"
LDFLAGS="-lm -Wl,--gc-sections"

if [ -n "$VSYS" ]; then
    # browser/player build: link the vendor stack (runtime resolves from /lib)
    LDFLAGS="$LDFLAGS -L$VSYS -lDCF -lmi_sys -lmi_vdec -lmi_disp -lmi_ao -lmi_gfx \
             -lmi_scl -lmi_jpd -lavformat -lavcodec -lavutil \
             -Wl,--allow-shlib-undefined -Wl,-rpath,/lib"
    CFLAGS="$CFLAGS -DWITH_PLAYBACK=1"
fi

$ZIG cc -target "$TGT" $CFLAGS src/*.c $LDFLAGS -o "$OUT"
echo "built: $OUT"
