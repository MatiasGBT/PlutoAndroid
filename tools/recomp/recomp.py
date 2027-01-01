"""Turns an NSO into an arm64 ELF library for Android.

Usage: python recomp.py NSO_PATH OUTPUT_SO [--needed libruntime.so] [--width 2400]

With --width, main draws for a screen wider than 16:9: see wide.py.

The image of the NSO is copied whole, moved by BASE bytes: the distances between
segments do not change and the code is still valid. Only this is modified:

- `mrs xN, tpidr_el0` becomes a jump to a trampoline that returns the TLS of the
  game, kept in the slot of bionic that is reserved for applications.
- Imports are renamed with the prefix `hle_`, so that none is resolved with bionic
  by accident. Those of functions go through a trampoline that restores the x18
  of Android.
- Defined symbols are exported with the prefix `game_`.

The constructors of the game do not run on load: the runtime starts them with the
data in `game_recomp_info`. Contract with the runtime: runtime/recomp_abi.h.
"""
import argparse
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "nso"))
from nso import Nso, NsoError  # noqa: E402
sys.path.insert(0, str(Path(__file__).resolve().parent))
import aim  # noqa: E402
from wide import NATIVE, PIXELS, widen  # noqa: E402

BASE = 0x10000
PAGE = 0x1000
TP_SLOT = 16  # TLS_SLOT_APP of bionic: slot 2
ABI_VERSION = 3

DT_INIT, DT_FINI, DT_INIT_ARRAY, DT_FINI_ARRAY = 12, 13, 25, 26
DT_INIT_ARRAYSZ, DT_FINI_ARRAYSZ = 27, 28
R_ABS64, R_GLOB_DAT, R_JUMP_SLOT, R_RELATIVE = 257, 1025, 1026, 1027
STT_OBJECT, STT_FUNC, STB_WEAK = 1, 2, 2
READ, WRITE, EXEC = 4, 2, 1

# System registers that Android also lets an application use.
ALLOWED_READ = {"S3_3_C4_C2_0", "S3_3_C4_C4_0", "S3_3_C4_C4_1",  # nzcv, fpcr, fpsr
                "S3_3_C0_C0_1", "S3_3_C0_C0_7",  # ctr, dczid
                "S3_3_C14_C0_0", "S3_3_C14_C0_2"}  # cntfrq, cntvct
ALLOWED_WRITE = {"S3_3_C4_C2_0", "S3_3_C4_C4_0", "S3_3_C4_C4_1"}
TPIDR = "mrs S3_3_C13_C0_2"


class RecompError(ValueError):
    pass


def align(n, to=PAGE):
    return (n + to - 1) & -to


def branch(src, dst):
    delta = dst - src
    if delta & 3 or not -(1 << 27) <= delta < 1 << 27:
        raise RecompError(f"branch out of range: {src:#x} -> {dst:#x}")
    return 0x14000000 | delta >> 2 & 0x3FFFFFF


def adrp(reg, src, dst):
    pages = (dst >> 12) - (src >> 12)
    if not -(1 << 20) <= pages < 1 << 20:
        raise RecompError(f"adrp out of range: {src:#x} -> {dst:#x}")
    return 0x90000000 | (pages & 3) << 29 | (pages >> 2 & 0x7FFFF) << 5 | reg


def ldr(rt, rn, offset):
    return 0xF9400000 | offset // 8 << 10 | rn << 5 | rt


def tls_stub(reg, at, back):
    return [0xD53BD040 | reg, ldr(reg, reg, TP_SLOT), branch(at + 8, back)]


def import_stub(at, slot):
    # x16 and x17 are temporaries in every call; in the game, x18 does not survive one.
    return [adrp(16, at, slot), ldr(16, 16, slot & 0xFFF),
            0xD53BD051, ldr(17, 17, TP_SLOT), ldr(18, 17, 0), 0xD61F0200]


def sysv_hash(name):
    h = 0
    for c in name.encode():
        h = (h << 4) + c
        g = h & 0xF0000000
        h = (h ^ g >> 24) & ~g & 0xFFFFFFFF
    return h


class Strings:
    def __init__(self):
        self.blob, self.known = bytearray(b"\0"), {"": 0}

    def add(self, s):
        if s not in self.known:
            self.known[s] = len(self.blob)
            self.blob += s.encode() + b"\0"
        return self.known[s]


def tls_sites(nso):
    """Addresses of `mrs xN, tpidr_el0`; fails if there is something it cannot convert."""
    sites, bad = [], []
    for off, text in nso.special_instructions():
        kind, _, reg = text.partition(" ")
        if text == TPIDR:
            sites.append(off)
        elif not (kind == "mrs" and reg in ALLOWED_READ or
                  kind == "msr" and reg in ALLOWED_WRITE):
            bad.append(f"{off:#x}: {text}")
    if bad:
        raise RecompError("instructions without a conversion: " + ", ".join(bad[:10]))
    return sites


def segment_of(nso, off, size=1):
    for name, (start, blob) in nso.segments.items():
        if start <= off and off + size <= start + len(blob):
            return name
    return None


def offset_of(phdrs, addr):
    """Position in the file of an address already covered by a PT_LOAD."""
    return next(p[2] + addr - p[3] for p in phdrs
                if p[0] == 1 and p[3] <= addr < p[3] + p[4])


def recompile(nso, soname="libgame.so", needed=("libruntime.so",), width=NATIVE):
    image = bytearray(nso.image)
    screen_width = PIXELS * 16 // 9
    if width != NATIVE:
        try:
            screen_width = widen(image, width)
        except ValueError as e:
            raise RecompError(str(e)) from e
    mod = struct.unpack_from("<I", image, nso.segments["text"][0] + 4)[0]
    _, bss_start, bss_end, eh_start, _, _ = (
        mod + v for v in struct.unpack_from("<6i", image, mod + 4))
    data_off, data = nso.segments["data"]
    game_end = max(bss_end, data_off + len(data) + nso.bss_size)

    # Symbols: first the imports in use, then the defined ones.
    strings, symbols, index = Strings(), [bytes(24)], {}
    names = [""]

    def add_symbol(name, kind, section, value, size, bind=1):
        index[name] = len(symbols)
        names.append(name)
        symbols.append(struct.pack("<IBBHQQ", strings.add(name), bind << 4 | kind,
                                   0, section, value, size))

    functions, relocs, fixups = [], [], []
    for off, kind, sym, addend in nso.relocations:
        if segment_of(nso, off, 8) != "data":
            raise RecompError(f"relocation outside of data: {off:#x}")
        if kind == R_RELATIVE:
            relocs.append((off + BASE, 0, R_RELATIVE, addend + BASE))
            continue
        if kind not in (R_ABS64, R_GLOB_DAT, R_JUMP_SLOT):
            raise RecompError(f"unknown relocation type: {kind}")
        if not 0 < sym < len(nso.symbols):
            raise RecompError(f"relocation without a valid symbol: {off:#x}")
        s = nso.symbols[sym]
        if s["defined"]:
            relocs.append((off + BASE, 0, R_RELATIVE, s["value"] + addend + BASE))
            continue
        name = "hle_" + s["name"]
        if s["type"] == STT_FUNC or kind == R_JUMP_SLOT:
            if addend:
                raise RecompError(f"function import with an offset: {s['name']}")
            if name not in functions:
                functions.append(name)
            fixups.append((off, name))
        else:
            if name not in index:
                # An undefined weak symbol is 0: that is its normal meaning in ELF.
                add_symbol(name, s["type"], 0, 0, 0, s["bind"])
            relocs.append((off + BASE, name, R_ABS64, addend))
    for name in functions:
        if name in index:
            raise RecompError(f"import used both as a function and as data: {name}")
        add_symbol(name, STT_FUNC, 0, 0, 0)

    # Trampolines, right after the bss.
    sites = tls_sites(nso)
    code_at = align(BASE + game_end)
    aims = aim.applies(image)
    code_size = len(sites) * 12 + len(functions) * 24 + aims * aim.SIZE
    slots_at = align(code_at + code_size)
    code = []
    for site in sites:
        at = code_at + len(code) * 4
        reg = struct.unpack_from("<I", image, site)[0] & 31
        if reg == 31:
            raise RecompError(f"mrs on xzr at {site:#x}")
        code += tls_stub(reg, at, site + BASE + 4)
        struct.pack_into("<I", image, site, branch(site + BASE, at))
    stubs = {}
    for i, name in enumerate(functions):
        stubs[name] = code_at + len(code) * 4
        code += import_stub(stubs[name], slots_at + i * 8)
        relocs.append((slots_at + i * 8, name, R_ABS64, 0))
    relocs += [(off + BASE, 0, R_RELATIVE, stubs[name]) for off, name in fixups]
    if aims:  # offsets of the NSO, not addresses: they only matter from one to another, and by pages
        code += aim.install(image, code_at + len(code) * 4 - BASE)
    code = struct.pack(f"<{len(code)}I", *code)
    assert len(code) == code_size

    # Data for the runtime; offsets from game_image.
    dyn = nso.dynamic
    info = struct.pack("<19Q", ABI_VERSION, game_end,
                       len(nso.segments["text"][1]), nso.segments["rodata"][0],
                       len(nso.segments["rodata"][1]), data_off, bss_start, bss_end,
                       dyn.get(DT_INIT, 0), dyn.get(DT_FINI, 0),
                       dyn.get(DT_INIT_ARRAY, 0), dyn.get(DT_INIT_ARRAYSZ, 0) // 8,
                       dyn.get(DT_FINI_ARRAY, 0), dyn.get(DT_FINI_ARRAYSZ, 0) // 8,
                       len(functions), len(sites),
                       code_at + len(sites) * 12 - BASE, slots_at - BASE, screen_width)
    info_at = align(slots_at + len(functions) * 8, 16)

    # st_shndx only tells defined from undefined: 1 does not describe the real section.
    add_symbol("game_image", STT_OBJECT, 1, BASE, game_end)
    add_symbol("game_recomp_info", STT_OBJECT, 1, info_at, len(info))
    for s in nso.symbols:
        if s["defined"] and s["name"] and "game_" + s["name"] not in index:
            add_symbol("game_" + s["name"], s["type"], 1, s["value"] + BASE, s["size"])

    soname_at = strings.add(soname)
    needed_at = [strings.add(n) for n in needed]
    dynamic_at = align(info_at + len(info), 16)
    dynamic_size = (len(needed_at) + 11) * 16
    ro_at = align(dynamic_at + dynamic_size)

    buckets = max(1, len(symbols) // 2)
    heads, chain = [0] * buckets, [0] * len(symbols)
    for i, name in enumerate(names[1:], 1):
        b = sysv_hash(name) % buckets
        chain[i], heads[b] = heads[b], i
    hash_table = struct.pack(f"<{2 + buckets + len(symbols)}I",
                             buckets, len(symbols), *heads, *chain)
    relocs.sort(key=lambda r: (r[2] != R_RELATIVE, r[0]))
    rela = b"".join(struct.pack("<QQq", off, (index[s] << 32 if s else 0) | kind, add)
                    for off, s, kind, add in relocs)
    ro, at = bytearray(), {}
    for key, blob in (("sym", b"".join(symbols)), ("rela", rela),
                      ("hash", hash_table), ("str", bytes(strings.blob))):
        ro += bytes(-len(ro) % 8)
        at[key] = ro_at + len(ro)
        ro += blob

    tags = [(1, n) for n in needed_at] + [
        (14, soname_at), (4, at["hash"]), (5, at["str"]), (6, at["sym"]),
        (10, len(strings.blob)), (11, 24), (7, at["rela"]), (8, len(rela)), (9, 24),
        (24, 0), (0, 0)]  # 24: BIND_NOW
    dynamic = b"".join(struct.pack("<qQ", *t) for t in tags)
    assert len(dynamic) == dynamic_size
    rw = (bytes(len(functions) * 8).ljust(info_at - slots_at, b"\0") + info)
    rw = rw.ljust(dynamic_at - slots_at, b"\0") + dynamic

    # Loadable segments: (address, content, size in memory, permissions).
    loads = [(0, None, None, READ)]
    for name, flags in (("text", READ | EXEC), ("rodata", READ), ("data", READ | WRITE)):
        off, blob = nso.segments[name]
        if off % PAGE:
            raise RecompError(f"segment {name} is not aligned")
        mem = game_end - off if name == "data" else len(blob)
        loads.append((off + BASE, bytes(image[off:off + len(blob)]), mem, flags))
    if code:
        loads.append((code_at, code, len(code), READ | EXEC))
    loads += [(slots_at, rw, len(rw), READ | WRITE), (ro_at, bytes(ro), len(ro), READ)]
    for (a, _, size, _), (b, _, _, _) in zip(loads[1:], loads[2:]):
        if align(a + size) > b:
            raise RecompError(f"segments overlap at {b:#x}")

    headers = [(2, READ | WRITE, dynamic_at, len(dynamic), 8),
               (0x6474E551, READ | WRITE, 0, 0, 16)]  # GNU_STACK, not executable
    if eh_start > mod and segment_of(nso, eh_start, 12):
        table = struct.unpack_from("<4B", image, eh_start)
        # Standard header: version 1, table of pairs of 32 bits.
        if table == (1, 0x1B, 0x03, 0x3B):
            count = struct.unpack_from("<I", image, eh_start + 8)[0]
            headers.append((0x6474E550, READ, eh_start + BASE, 12 + count * 8, 4))
        else:
            raise RecompError(f"eh_frame_hdr with an unexpected format: {table}")

    count = len(loads) + len(headers) + 1
    head_size = 64 + count * 56
    out, phdrs = bytearray(head_size), [(6, READ, 64, 64, count * 56, count * 56, 8)]
    for addr, blob, mem, flags in loads:
        if blob is None:
            phdrs.append((1, flags, 0, 0, head_size, head_size, PAGE))
            continue
        out += bytes(-len(out) % PAGE)
        phdrs.append((1, flags, len(out), addr, len(blob), mem, PAGE))
        out += blob
    for kind, flags, addr, size, alignment in headers:
        file_off = offset_of(phdrs, addr) if size else 0
        phdrs.append((kind, flags, file_off, addr, size, size, alignment))
    # bionic requires a section table that describes .dynamic and its .dynstr.
    names_table = Strings()
    text_off, text_blob = nso.segments["text"]
    sections = [(names_table.add(name), kind, flags, addr, offset_of(phdrs, addr), size,
                 link, first, 8, entry) for name, kind, flags, addr, size, link, first, entry in (
        (".text", 1, 6, text_off + BASE, len(text_blob), 0, 0, 0),
        (".dynsym", 11, 2, at["sym"], len(symbols) * 24, 3, 1, 24),
        (".dynstr", 3, 2, at["str"], len(strings.blob), 0, 0, 0),
        (".dynamic", 6, 3, dynamic_at, len(dynamic), 3, 0, 16))]
    shstr = names_table.add(".shstrtab")
    sections.append((shstr, 3, 0, 0, len(out), len(names_table.blob), 0, 0, 1, 0))
    out += names_table.blob
    out += bytes(-len(out) % 8)
    sections_at = len(out)
    out += bytes(64) + b"".join(struct.pack("<IIQQQQIIQQ", *x) for x in sections)

    struct.pack_into("<16sHHIQQQIHHHHHH", out, 0, b"\x7fELF\x02\x01\x01", 3, 183, 1,
                     0, 64, sections_at, 0, 64, 56, count, 64, len(sections) + 1, len(sections))
    for i, (kind, flags, off, addr, filesz, memsz, alignment) in enumerate(phdrs):
        struct.pack_into("<IIQQQQQQ", out, 64 + i * 56, kind, flags, off, addr, addr,
                         filesz, memsz, alignment)
    return bytes(out), {"functions": functions, "tls_sites": len(sites),
                        "data_imports": [n for n in index if n.startswith("hle_")
                                         and n not in stubs],
                        "relocations": len(relocs), "aims": aims}


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("nso", type=Path)
    ap.add_argument("output", type=Path)
    ap.add_argument("--needed", action="append")
    ap.add_argument("--width", type=int, default=NATIVE, help="for a height of 1080; 2400 on a 20:9 screen")
    args = ap.parse_args()
    try:
        elf, stats = recompile(Nso(args.nso.read_bytes()), args.output.name,
                               args.needed or ["libruntime.so"], args.width)
        args.output.write_bytes(elf)
    except (OSError, NsoError, RecompError) as e:
        sys.exit(f"error: {e}")
    print(f"{args.output}: {len(elf)} bytes, {len(stats['functions'])} functions and "
          f"{len(stats['data_imports'])} data imports, {stats['tls_sites']} TLS "
          f"accesses, {stats['relocations']} relocations")
    if not stats["aims"]:
        print("warning: this is not the known version of main: the right stick will not aim")


if __name__ == "__main__":
    main()
