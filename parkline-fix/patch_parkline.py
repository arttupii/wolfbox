#!/usr/bin/env python3
"""patch_parkline.py — fix the reverse guide lines in stock euiapp (version-tolerant).

Locates everything from the binary itself (symbols + disassembly), so it adapts
across firmware builds instead of using hard-coded addresses:

  * EBackline::ToScreen and screenOriginY_Rcw come from the symbol table.
  * The carback branch of ToScreen is disassembled to find, dynamically:
      - the 4 projected-point store offsets (this+0x28.. in the analysed build),
      - the detour point (the last store + the `b` to the join),
      - the join address to return to.
  * A code cave is appended and mapped R+X by repurposing the PT_NOTE phdr.

The cave subtracts the live rear vertical origin `screenOriginY_Rcw` from each
carback point's Y, mirroring how mydraw_ai_adas applies screenOriginY to the front
overlay. Stock binary untouched; output is euiapp.patched, run from /tmp.

Input may be either the euiapp ELF, or the SigmaStar SD-image firmware .bin — the
patcher parses the U-Boot script, carves the oneed_cust UBIFS, and extracts euiapp
with ubireader automatically (offsets read from the script, so any version works).

Thumb code is hand-assembled in pure Python (verified against capstone), so there
is no native-assembler dependency. Deps (capstone, pyelftools, ubi_reader)
auto-install on first run; set PARKLINE_NO_INSTALL=1 to manage them yourself.

Usage:  python3 patch_parkline.py <euiapp|firmware.bin> [-o out] [--sign +|-] [--shift N]
"""
import sys, struct, argparse, hashlib, re, subprocess, tempfile, os, shutil
import importlib.util


def _pip_install(pkgs):
    if os.environ.get("PARKLINE_NO_INSTALL"):
        sys.exit("ERROR: missing %s (PARKLINE_NO_INSTALL set). pip install %s"
                 % (pkgs, " ".join(pkgs)))
    for flags in ([], ["--user"], ["--break-system-packages"]):
        try:
            subprocess.check_call([sys.executable, "-m", "pip", "install", *flags, *pkgs])
            importlib.invalidate_caches()
            return True
        except subprocess.CalledProcessError:
            continue
    return False


def _ensure_deps():
    """Auto-install missing Python deps and work around keystone's distutils use."""
    need = {  # import-name -> pip-name  (Thumb is hand-assembled, so no keystone)
        "capstone": "capstone",
        "elftools": "pyelftools",
        "ubireader": "ubi_reader",
    }
    missing = [pip for mod, pip in need.items() if importlib.util.find_spec(mod) is None]
    if missing:
        print("installing missing deps: %s" % " ".join(missing))
        if not _pip_install(missing):
            sys.exit("ERROR: could not auto-install %s — pip install %s"
                     % (missing, " ".join(missing)))


_ensure_deps()

import capstone
from elftools.elf.elffile import ELFFile


# --- minimal Thumb-2 encoder (pure Python; every instruction is verified against
# --- capstone before use, so there is no native-assembler dependency) ----------
def _u16(x):
    return struct.pack("<H", x & 0xFFFF)

def th_ldr_lit(rt, words):              # ldr rt,[pc,#words*4]   (T1)
    return _u16(0x4800 | rt << 8 | words)
def th_ldr_imm(rt, rn, imm):            # ldr rt,[rn,#imm]       (T1)
    return _u16(0x6800 | (imm // 4) << 6 | rn << 3 | rt)
def th_ldrsh_w(rt, rn, imm):            # ldrsh.w rt,[rn,#imm12] (T1)
    return _u16(0xF9B0 | rn) + _u16((rt << 12) | (imm & 0xFFF))
def th_strh_imm(rt, rn, imm):           # strh rt,[rn,#imm]      (T1)
    return _u16(0x8000 | (imm // 2) << 6 | rn << 3 | rt)
def th_sub_reg(rd, rn, rm):             # subs rd,rn,rm          (T1)
    return _u16(0x1A00 | rm << 6 | rn << 3 | rd)
def th_add_reg(rd, rn, rm):             # adds rd,rn,rm          (T1)
    return _u16(0x1800 | rm << 6 | rn << 3 | rd)
def th_asr_imm(rd, rm, sh):             # asrs rd,rm,#sh         (T1)
    return _u16(0x1000 | (sh & 0x1F) << 6 | rm << 3 | rd)
def th_b_w(pc, target):                 # b.w #target            (T4)
    imm = (target - (pc + 4)) >> 1
    S = (imm >> 23) & 1; I1 = (imm >> 22) & 1; I2 = (imm >> 21) & 1
    imm10 = (imm >> 11) & 0x3FF; imm11 = imm & 0x7FF
    J1 = (~(I1 ^ S)) & 1; J2 = (~(I2 ^ S)) & 1
    return _u16(0xF000 | (S << 10) | imm10) + _u16(0x9000 | (J1 << 13) | (J2 << 11) | imm11)

SYM_TOSCREEN = "_ZN9EBackline8ToScreenEv"
SYM_ORIGIN   = "_ZL17screenOriginY_Rcw"
EUIAPP_IN_FS = "UI/ol_ui/euiapp"
UBIFS_MAGIC  = bytes.fromhex("31181006")   # 0x06101831 LE


def die(msg):
    sys.exit("ERROR: " + msg)


def _find_cli(name):
    """Locate a console script, incl. pip --user script dirs not on PATH."""
    import sysconfig
    hit = shutil.which(name)
    if hit:
        return hit
    dirs = set()
    for scheme in (None, "posix_user"):
        try:
            dirs.add(sysconfig.get_path("scripts") if scheme is None
                     else sysconfig.get_path("scripts", scheme=scheme))
        except Exception:
            pass
    dirs.add(os.path.expanduser("~/.local/bin"))
    for d in dirs:
        p = os.path.join(d or "", name)
        if os.path.isfile(p):
            return p
    return None


def extract_euiapp_from_firmware(binpath, workdir):
    """Parse the SigmaStar SD-image U-Boot script, carve the oneed_cust UBIFS,
    and extract euiapp with ubireader. Offsets are read from the script, so this
    adapts to whatever firmware version the .bin is."""
    data = open(binpath, "rb").read()
    # oneed_cust.es:  fatload mmc 0 <addr> $(SdUpgradeImage) <SIZE> <OFFSET>
    m = re.search(
        rb"# File Partition: oneed_cust\.es.*?fatload\s+mmc\s+\d+\s+\S+\s+\S+\s+"
        rb"(0x[0-9a-fA-F]+)\s+(0x[0-9a-fA-F]+)", data, re.S)
    if not m:
        die("couldn't find the oneed_cust partition in the firmware script —\n"
            "       is this a SigmaStar SD upgrade .bin? If not, extract euiapp\n"
            "       yourself (or pull it off the device) and pass that.")
    size = int(m.group(1), 16)
    off  = int(m.group(2), 16)
    blob = data[off:off + size]
    if blob[:4] != UBIFS_MAGIC:
        die(f"oneed_cust @ {off:#x} is not UBIFS (magic {blob[:4].hex()}); "
            f"firmware format differs — send me the .bin.")
    ubifs = os.path.join(workdir, "oneed_cust.ubifs")
    open(ubifs, "wb").write(blob)
    outdir = os.path.join(workdir, "fs")
    cli = _find_cli("ubireader_extract_files")
    if not cli:
        die("ubireader not on PATH after install — run:  pip install ubi_reader")
    print(f"firmware: oneed_cust UBIFS @ {off:#x} ({size:#x} bytes) -> ubireader")
    r = subprocess.run([cli, "-k", "-o", outdir, ubifs], capture_output=True, text=True)
    euiapp = os.path.join(outdir, EUIAPP_IN_FS)
    if not os.path.isfile(euiapp):
        die(f"ubireader did not produce {EUIAPP_IN_FS}\n{r.stdout}\n{r.stderr}")
    return euiapp


def resolve_euiapp(path, workdir):
    """Return a path to an euiapp ELF, extracting from firmware if needed."""
    with open(path, "rb") as f:
        head = f.read(16)
    if head[:4] == b"\x7fELF":
        return path
    if head[:1] == b"#" or b"fatload" in open(path, "rb").read(4096):
        return extract_euiapp_from_firmware(path, workdir)
    die("input is neither an ELF (euiapp) nor a SigmaStar firmware .bin")


class Img:
    def __init__(self, path):
        self.buf = bytearray(open(path, "rb").read())
        self.elf = ELFFile(open(path, "rb"))
        if self.elf.header["e_type"] != "ET_EXEC":
            die("not ET_EXEC; this patcher assumes fixed-load euiapp")
        self.segs = [(s["p_offset"], s["p_vaddr"], s["p_filesz"], s["p_flags"])
                     for s in self.elf.iter_segments() if s["p_type"] == "PT_LOAD"]
        self.syms = {}
        for sec in self.elf.iter_sections():
            if sec.name in (".symtab", ".dynsym"):
                for sym in sec.iter_symbols():
                    if sym.name and sym["st_value"]:
                        self.syms.setdefault(sym.name, sym["st_value"])

    def foff(self, va, x_only=False):
        for off, vaddr, fsz, fl in self.segs:
            if vaddr <= va < vaddr + fsz and (not x_only or (fl & 1)):
                return off + (va - vaddr)
        die(f"vaddr {va:#x} not in a loadable segment")

    def read(self, va, n):
        o = self.foff(va)
        return bytes(self.buf[o:o + n])

    def sym(self, name):
        if name not in self.syms:
            die(f"symbol {name} not found — this euiapp is stripped or a very\n"
                f"       different build. Send it and I'll locate the fix by pattern.")
        return self.syms[name]


def locate(img):
    """Disassemble ToScreen; return its two point-projection branches (carback /
    full-reverse first, then normal / zoom+forward). Each is a dict with the
    detour point, the bytes to redo at the cave, the join address, base reg and the
    4 point offsets."""
    ts = img.sym(SYM_TOSCREEN) & ~1
    size = 0
    for sec in img.elf.iter_sections():
        if sec.name == ".symtab":
            for s in sec.iter_symbols():
                if s.name == SYM_TOSCREEN:
                    size = s["st_size"]
    size = size or 0x100
    code = img.read(ts, size)
    md = capstone.Cs(capstone.CS_ARCH_ARM, capstone.CS_MODE_THUMB)
    md.detail = True
    ins = list(md.disasm(code, ts))

    def is_pt_store(x):
        # a projected-point store: str r3,[r4,#imm]  (not the prologue str r0,[r7])
        if x.mnemonic != "str" or len(x.operands) != 2:
            return None
        o0, o1 = x.operands
        if (o0.type == capstone.arm.ARM_OP_REG and o1.type == capstone.arm.ARM_OP_MEM
                and o1.mem.index == 0
                and md.reg_name(o0.reg) == "r3" and md.reg_name(o1.mem.base) == "r4"):
            return (md.reg_name(o0.reg), md.reg_name(o1.mem.base), o1.mem.disp)
        return None

    # The 4 projected points are stored twice (two groups of 4). Chunk the point
    # stores into groups and, for each, read the instruction after the 4th store to
    # find the detour: a group ending in an unconditional `b` (carback / full view)
    # steals str+b and returns to the b's target; a group falling through (normal /
    # zoom view) steals str+next and returns just past it.
    stores = [(i, x, is_pt_store(x)) for i, x in enumerate(ins) if is_pt_store(x)]
    branches, grp = [], []
    for idx, x, st in stores:
        grp.append((idx, x, st))
        if len(grp) == 4:
            last_idx, last_x, last_st = grp[-1]
            if last_st[0] != "r3" or last_st[1] != "r4" or any(g[2][1] != "r4" for g in grp):
                die("unexpected store form in ToScreen — send the binary for review")
            nxt = ins[last_idx + 1] if last_idx + 1 < len(ins) else None
            offs = [g[2][2] for g in grp]
            if nxt and nxt.mnemonic in ("b", "b.w") and nxt.op_str.startswith("#"):
                head = bytes(last_x.bytes)                    # redo the store only
                join = int(nxt.op_str.lstrip("#"), 0)
            elif nxt:
                head = bytes(last_x.bytes) + bytes(nxt.bytes) # redo store + next
                join = last_x.address + len(last_x.bytes) + len(nxt.bytes)
            else:
                die("ToScreen ends unexpectedly — send the binary")
            branches.append(dict(detour_va=last_x.address, head=head, join=join,
                                 base="r4", offs=offs))
            grp = []
    if len(branches) < 2:
        die(f"expected 2 point branches in ToScreen, found {len(branches)}")
    return branches
    die(f"couldn't delimit the carback branch (point stores found={len(stores)})")


def build_cave(va, origin_va, base_reg, offs, head_bytes, sign, shift, join_va,
               const=None):
    """Assemble the cave (bytes) at vaddr `va`. Uses r0/r1/r2 as scratch and the
    detected base reg (r4) for `this`. The Y offset is either the live
    screenOriginY_Rcw (const=None) or a fixed debug constant `const`."""
    sub = th_sub_reg if sign == "-" else th_add_reg
    c = bytearray()
    c += head_bytes                       # redo the overwritten instruction(s)
    ldr_off = len(c); c += b"\x00\x00"    # ldr rX,[pc,#?]  (backpatched)
    if const is None:
        c += th_ldr_imm(1, 0, 0)          # ldr r1,[r0] -> r1 = *screenOriginY_Rcw
        ldr_reg = 0                        # the pc-load targets r0 (the address)
        litval = origin_va
    else:
        ldr_reg = 1                        # the pc-load targets r1 (the value)
        litval = const & 0xFFFFFFFF
    if shift:
        c += th_asr_imm(1, 1, shift)
    for o in offs:
        y = o + 2                          # hi16 Y of the packed point
        c += th_ldrsh_w(2, base_reg, y)
        c += sub(2, 2, 1)
        c += th_strh_imm(2, base_reg, y)
    bw_off = len(c); c += b"\x00\x00\x00\x00"   # b.w join  (backpatched)
    while len(c) % 4:
        c += b"\x00"
    lit_off = len(c); c += struct.pack("<I", litval)   # literal pool

    pc = (va + ldr_off + 4) & ~3
    c[ldr_off:ldr_off + 2] = th_ldr_lit(ldr_reg, (va + lit_off - pc) // 4)
    c[bw_off:bw_off + 4] = th_b_w(va + bw_off, join_va)
    return bytes(c)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("euiapp")
    ap.add_argument("-o", "--out", default="euiapp.patched")
    ap.add_argument("--sign", choices=["+", "-"], default="-")
    ap.add_argument("--shift", type=int, default=0)
    ap.add_argument("--const", type=int, default=None,
                    help="DEBUG: subtract a fixed constant instead of the live "
                         "screenOriginY_Rcw, to check the branch is drawn")
    ap.add_argument("--branch", type=int, choices=[0, 1], default=0,
                    help="which ToScreen point branch to patch: 0 = carback / full "
                         "reverse (default), 1 = normal / zoom+forward")
    a = ap.parse_args()

    workdir = tempfile.mkdtemp(prefix="parkline-")
    try:
        euiapp = resolve_euiapp(a.euiapp, workdir)
        img = Img(euiapp)
        buf = img.buf
        print(f"euiapp: {euiapp}  {len(buf)} bytes  "
              f"sha1={hashlib.sha1(buf).hexdigest()[:12]}  e_type=ET_EXEC")
        run_patch(img, buf, a)
    finally:
        shutil.rmtree(workdir, ignore_errors=True)


def run_patch(img, buf, a):

    origin_va = img.sym(SYM_ORIGIN)
    branches = locate(img)
    br = branches[a.branch]
    detour_va, join_va, offs = br["detour_va"], br["join"], br["offs"]
    head_bytes = br["head"]
    base_reg = int(br["base"][1:])
    md = capstone.Cs(capstone.CS_ARCH_ARM, capstone.CS_MODE_THUMB)
    print(f"located: ToScreen={img.sym(SYM_TOSCREEN)&~1:#x} "
          f"screenOriginY_Rcw={origin_va:#x}  (branch {a.branch} = "
          f"{'carback/full' if a.branch == 0 else 'normal/zoom'})")
    print(f"  detour @ {detour_va:#x}  join @ {join_va:#x}  base=r{base_reg}  "
          f"point offsets={[hex(o) for o in offs]}")

    # confirm the 4 bytes we steal start with the point store (so head redoes it)
    sig = img.read(detour_va, 4)
    dd = list(md.disasm(sig, detour_va))
    if not (dd and dd[0].mnemonic == "str"):
        die(f"detour site is not a store ({sig.hex()}) — aborting to avoid corruption")

    # choose cave vaddr above everything, page aligned
    top = 0
    for off, vaddr, fsz, fl in [(s["p_offset"], s["p_vaddr"], s["p_memsz"], s["p_flags"])
                                for s in img.elf.iter_segments() if s["p_type"] == "PT_LOAD"]:
        top = max(top, vaddr + fsz)
    CAVE_VA = (top + 0x10000) & ~0xfff
    CAVE_VA = (CAVE_VA + 0xfff) & ~0xfff

    cave = build_cave(CAVE_VA, origin_va, base_reg, offs, head_bytes, a.sign,
                      a.shift, join_va, a.const)
    while len(buf) % 0x1000:
        buf.append(0)
    cave_foff = len(buf)
    # ensure offset ≡ vaddr (mod align); both page aligned
    assert cave_foff % 0x1000 == CAVE_VA % 0x1000
    buf += cave
    while len(buf) % 4:
        buf.append(0)

    # find the PT_NOTE phdr index and repurpose it -> PT_LOAD R+X
    e_phoff = img.elf.header["e_phoff"]
    e_phent = img.elf.header["e_phentsize"]
    note_idx = None
    for i, seg in enumerate(img.elf.iter_segments()):
        if seg["p_type"] == "PT_NOTE":
            note_idx = i
            break
    if note_idx is None:
        die("no PT_NOTE program header to repurpose")
    po = e_phoff + note_idx * e_phent
    struct.pack_into("<8I", buf, po,
                     1, cave_foff, CAVE_VA, CAVE_VA, len(cave), len(cave), 5, 0x1000)

    # detour: overwrite str+b (4 bytes) with b.w CAVE_VA
    det = th_b_w(detour_va, CAVE_VA)
    doff = img.foff(detour_va)
    buf[doff:doff + 4] = det

    # verify (capstone) before writing: detour decodes to b.w cave, cave is sane
    # and its final branch returns to the join.
    dis = list(md.disasm(det, detour_va))
    if not (len(dis) == 1 and dis[0].mnemonic == "b.w"
            and int(dis[0].op_str.lstrip("#"), 0) == CAVE_VA):
        die("detour failed to assemble to b.w cave")
    cins = list(md.disasm(cave, CAVE_VA))
    last_b = [i for i in cins if i.mnemonic == "b.w"]
    if not last_b or int(last_b[-1].op_str.lstrip("#"), 0) != join_va:
        die("cave failed to assemble (return branch wrong)")

    open(a.out, "wb").write(buf)

    print(f"\ncave @ {CAVE_VA:#x} (file {cave_foff:#x}), {len(cave)} bytes; "
          f"PT_NOTE[{note_idx}] -> PT_LOAD R+X  (no keystone; hand-assembled)")
    for ins in dis:
        print(f"  detour {ins.address:#x}: {ins.mnemonic} {ins.op_str}")
    for ins in cins:
        print(f"  cave   {ins.address:#x}: {ins.mnemonic} {ins.op_str}")
    print(f"\nwrote {a.out} (sign={a.sign} shift={a.shift})")


if __name__ == "__main__":
    main()
