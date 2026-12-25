#!/usr/bin/env python3
"""patch_parkline.py — fix the reverse guide lines in stock euiapp.

Injects a code cave (via PT_NOTE -> PT_LOAD) that subtracts the live rear
vertical origin `screenOriginY_Rcw` from the 4 carback backline points in
EBackline::ToScreen, mirroring how mydraw_ai_adas applies screenOriginY to the
front ADAS overlay. Original binary untouched; output is euiapp.patched, run from
/tmp. See investigation.md.

Usage:  python3 patch_parkline.py <euiapp> [-o euiapp.patched] [--sign +|-] [--shift N]
Needs:  pip install keystone-engine capstone
"""
import sys, struct, argparse
from keystone import Ks, KS_ARCH_ARM, KS_MODE_THUMB
import capstone

EXEC_VBASE  = 0x10000      # exec PT_LOAD: file_off = vaddr - EXEC_VBASE
DETOUR_VA   = 0x2fe4e      # str r3,[r4,#0x34]; b 0x2fe92  (4 bytes we steal)
RET_VA      = 0x2fe92      # rejoin point in ToScreen
OFF_VAR     = 0x8423c      # &screenOriginY_Rcw (live rear vertical origin)
CAVE_VA     = 0x300000     # new exec segment vaddr (page aligned, free)
PHDR_NOTE   = 6            # PT_NOTE program-header index to repurpose
E_PHOFF     = 0x34
PHENT       = 32
PT_LOAD     = 1
PF_RX       = 5
PT_Y = [0x2a, 0x2e, 0x32, 0x36]   # hi16 Y of points stored at this+0x28,0x2c,0x30,0x34


def build_cave(va, sign, shift):
    op = "subs" if sign == "-" else "adds"
    sh = f"    asrs r1, r1, #{shift}\n" if shift else ""
    asm = f"""
    str  r3, [r4, #0x34]        // redo the store we overwrote
    movw r0, #{OFF_VAR & 0xffff}
    movt r0, #{(OFF_VAR >> 16) & 0xffff}
    ldr  r1, [r0]               // r1 = screenOriginY_Rcw
{sh}"""
    for y in PT_Y:
        asm += f"""    ldrsh r2, [r4, #{y}]
    {op} r2, r2, r1
    strh r2, [r4, #{y}]
"""
    asm += f"    b    #{RET_VA}\n"
    ks = Ks(KS_ARCH_ARM, KS_MODE_THUMB)
    code, _ = ks.asm(asm, va)
    return bytes(code)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("euiapp")
    ap.add_argument("-o", "--out", default="euiapp.patched")
    ap.add_argument("--sign", choices=["+", "-"], default="-",
                    help="apply origin as y-off (default '-', matching ADAS)")
    ap.add_argument("--shift", type=int, default=0,
                    help="right-shift the offset before applying (scale tuning)")
    a = ap.parse_args()

    buf = bytearray(open(a.euiapp, "rb").read())

    cave = build_cave(CAVE_VA, a.sign, a.shift)
    # append page-aligned
    while len(buf) % 0x1000:
        buf.append(0)
    cave_foff = len(buf)
    assert cave_foff % 0x1000 == CAVE_VA % 0x1000, "alignment congruence"
    buf += cave
    while len(buf) % 4:
        buf.append(0)

    # repurpose PT_NOTE -> PT_LOAD R+X covering the cave
    po = E_PHOFF + PHDR_NOTE * PHENT
    struct.pack_into("<8I", buf, po,
                     PT_LOAD, cave_foff, CAVE_VA, CAVE_VA,
                     len(cave), len(cave), PF_RX, 0x1000)

    # detour: overwrite DETOUR_VA (4 bytes) with b.w CAVE_VA
    ks = Ks(KS_ARCH_ARM, KS_MODE_THUMB)
    det, _ = ks.asm(f"b.w #{CAVE_VA}", DETOUR_VA)
    det = bytes(det)
    assert len(det) == 4, f"detour not 4 bytes: {len(det)}"
    doff = DETOUR_VA - EXEC_VBASE
    buf[doff:doff + 4] = det

    open(a.out, "wb").write(buf)

    # verify
    md = capstone.Cs(capstone.CS_ARCH_ARM, capstone.CS_MODE_THUMB)
    print(f"cave @ {CAVE_VA:#x} (file {cave_foff:#x}), {len(cave)} bytes; "
          f"PT_NOTE[{PHDR_NOTE}] -> PT_LOAD R+X")
    print("detour @ %#x:" % DETOUR_VA)
    for ins in md.disasm(det, DETOUR_VA):
        print(f"   {ins.address:#x}: {ins.mnemonic} {ins.op_str}")
    print("cave disasm:")
    for ins in md.disasm(cave, CAVE_VA):
        print(f"   {ins.address:#x}: {ins.mnemonic} {ins.op_str}")
    print(f"\nwrote {a.out} (sign={a.sign} shift={a.shift})")


if __name__ == "__main__":
    main()
