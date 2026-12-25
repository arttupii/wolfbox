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

Dependencies (keystone-engine, capstone, pyelftools, ubi_reader) auto-install on
first run; set PARKLINE_NO_INSTALL=1 to manage them yourself.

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
    need = {  # import-name -> pip-name
        "keystone": "keystone-engine",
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

    # keystone-engine imports distutils, which Python 3.12+ removed. setuptools
    # (<81) ships a distutils-precedence.pth that re-provides it, but the .pth only
    # runs at interpreter start — so install it, then re-exec once in a fresh
    # interpreter where the shim is active.
    if importlib.util.find_spec("distutils") is None:
        if os.environ.get("PARKLINE_REEXEC") != "1":
            print("providing distutils for keystone (setuptools<81)")
            _pip_install(["setuptools<81"])
            os.environ["PARKLINE_REEXEC"] = "1"
            os.execv(sys.executable, [sys.executable, *sys.argv])  # restart once
        sys.exit("ERROR: keystone needs distutils (removed in Python 3.12+).\n"
                 "  Fix: pip install 'setuptools<81'  (or run this with Python 3.11),\n"
                 "  or set SETUPTOOLS_USE_DISTUTILS=local.")


_ensure_deps()

from keystone import Ks, KS_ARCH_ARM, KS_MODE_THUMB
import capstone
from elftools.elf.elffile import ELFFile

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
    """Disassemble ToScreen's carback branch; return (detour_va, join_va,
    base_reg, store_offsets[4])."""
    ts = img.sym(SYM_TOSCREEN) & ~1
    # size from symtab if present, else a safe window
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
        if x.mnemonic != "str" or len(x.operands) != 2:
            return None
        o0, o1 = x.operands
        if (o0.type == capstone.arm.ARM_OP_REG and o1.type == capstone.arm.ARM_OP_MEM
                and o1.mem.index == 0):
            return (md.reg_name(o0.reg), md.reg_name(o1.mem.base), o1.mem.disp)
        return None

    # ToScreen stores the 4 projected points twice: carback group then normal
    # group. The carback group ends with `str r3,[r4,#imm]` immediately followed by
    # an unconditional `b <join>` that jumps over the normal group. That str;b is
    # our 4-byte detour. Find the first such str;b after >=4 point stores.
    stores = []       # (va, val_reg, base_reg, disp)
    for i, x in enumerate(ins):
        st = is_pt_store(x)
        if st:
            stores.append((x.address, st[0], st[1], st[2]))
            continue
        if x.mnemonic in ("b", "b.w") and x.op_str.startswith("#") and len(stores) >= 4:
            prev = ins[i - 1]
            if stores and prev.address == stores[-1][0]:      # b right after a store
                join_va = int(x.op_str.lstrip("#"), 0)
                detour_va = stores[-1][0]
                last4 = stores[-4:]
                base = last4[-1][2]; val = last4[-1][1]
                if base != "r4" or val != "r3":
                    die(f"unexpected store form ({val},[{base}]) — send the binary")
                if any(s[2] != base for s in last4):
                    die("carback stores use mixed base regs — send the binary")
                return detour_va, join_va, base, [s[3] for s in last4]
    die(f"couldn't delimit the carback branch (point stores found={len(stores)})")


def build_cave(va, origin_va, base, offs, last_off, sign, shift, join_va):
    op = "subs" if sign == "-" else "adds"
    sh = f"    asrs r1, r1, #{shift}\n" if shift else ""
    asm = f"""
    str  r3, [{base}, #{last_off}]
    movw r0, #{origin_va & 0xffff}
    movt r0, #{(origin_va >> 16) & 0xffff}
    ldr  r1, [r0]
{sh}"""
    for o in offs:
        y = o + 2
        asm += (f"    ldrsh r2, [{base}, #{y}]\n"
                f"    {op} r2, r2, r1\n"
                f"    strh r2, [{base}, #{y}]\n")
    asm += f"    b    #{join_va}\n"
    ks = Ks(KS_ARCH_ARM, KS_MODE_THUMB)
    code, _ = ks.asm(asm, va)
    return bytes(code)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("euiapp")
    ap.add_argument("-o", "--out", default="euiapp.patched")
    ap.add_argument("--sign", choices=["+", "-"], default="-")
    ap.add_argument("--shift", type=int, default=0)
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
    detour_va, join_va, base, offs = locate(img)
    last_off = offs[-1]
    print(f"located: ToScreen={img.sym(SYM_TOSCREEN)&~1:#x} "
          f"screenOriginY_Rcw={origin_va:#x}")
    print(f"  detour @ {detour_va:#x}  join @ {join_va:#x}  base={base}  "
          f"point offsets={[hex(o) for o in offs]}")

    # confirm the 4 bytes we steal are str(2)+b(2)
    sig = img.read(detour_va, 4)
    md = capstone.Cs(capstone.CS_ARCH_ARM, capstone.CS_MODE_THUMB)
    dd = list(md.disasm(sig, detour_va))
    if not (len(dd) == 2 and dd[0].mnemonic == "str" and dd[1].mnemonic == "b"):
        die(f"detour site is not str;b ({sig.hex()}) — aborting to avoid corruption")

    # choose cave vaddr above everything, page aligned
    top = 0
    for off, vaddr, fsz, fl in [(s["p_offset"], s["p_vaddr"], s["p_memsz"], s["p_flags"])
                                for s in img.elf.iter_segments() if s["p_type"] == "PT_LOAD"]:
        top = max(top, vaddr + fsz)
    CAVE_VA = (top + 0x10000) & ~0xfff
    CAVE_VA = (CAVE_VA + 0xfff) & ~0xfff

    cave = build_cave(CAVE_VA, origin_va, base, offs, last_off, a.sign, a.shift, join_va)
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
    ks = Ks(KS_ARCH_ARM, KS_MODE_THUMB)
    det, _ = ks.asm(f"b.w #{CAVE_VA}", detour_va)
    det = bytes(det)
    assert len(det) == 4
    doff = img.foff(detour_va)
    buf[doff:doff + 4] = det

    open(a.out, "wb").write(buf)

    print(f"\ncave @ {CAVE_VA:#x} (file {cave_foff:#x}), {len(cave)} bytes; "
          f"PT_NOTE[{note_idx}] -> PT_LOAD R+X")
    for ins in md.disasm(det, detour_va):
        print(f"  detour {ins.address:#x}: {ins.mnemonic} {ins.op_str}")
    for ins in md.disasm(cave, CAVE_VA):
        print(f"  cave   {ins.address:#x}: {ins.mnemonic} {ins.op_str}")
    print(f"\nwrote {a.out} (sign={a.sign} shift={a.shift})")


if __name__ == "__main__":
    main()
