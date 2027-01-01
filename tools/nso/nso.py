"""NSO reader: segments, dynamic table, imports and instructions to rewrite.

Usage: python nso.py NSO_PATH [--json OUTPUT]
"""
import argparse
import hashlib
import json
import struct
import sys
from array import array
from collections import Counter

SEGMENTS = ("text", "rodata", "data")
DT_PLTRELSZ, DT_STRTAB, DT_SYMTAB, DT_RELA, DT_RELASZ, DT_JMPREL = 2, 5, 6, 7, 8, 23


class NsoError(ValueError):
    pass


def lz4_block(src, size=None):
    """Decompresses a raw LZ4 block; if `size` is given, requires that final size."""
    out, i, n = bytearray(), 0, len(src)

    def extended(length, i):
        if length == 15:
            while True:
                b = src[i]
                i += 1
                length += b
                if b != 255:
                    break
        return length, i

    try:
        while i < n:
            token = src[i]
            literals, i = extended(token >> 4, i + 1)
            if i + literals > n:
                raise NsoError("LZ4: truncated literals")
            out += src[i:i + literals]
            i += literals
            if i == n:
                break
            offset = src[i] | src[i + 1] << 8
            length, i = extended(token & 15, i + 2)
            length += 4
            start = len(out) - offset
            if offset == 0 or start < 0:
                raise NsoError("LZ4: invalid offset")
            if size is not None and len(out) + length > size:
                raise NsoError("LZ4: output larger than declared")
            if offset >= length:
                out += out[start:start + length]
            else:
                out += (out[start:] * (length // offset + 1))[:length]
    except IndexError:
        raise NsoError("LZ4: truncated block") from None
    if size is not None and len(out) != size:
        raise NsoError(f"LZ4: size {len(out)}, expected {size}")
    return bytes(out)


class Nso:
    def __init__(self, raw):
        if len(raw) < 0x100 or raw[:4] != b"NSO0":
            raise NsoError("not an NSO (still encrypted, or another file?)")
        flags = struct.unpack_from("<I", raw, 0xC)[0]
        self.build_id = raw[0x40:0x60].hex()
        self.bss_size = struct.unpack_from("<I", raw, 0x3C)[0]
        stored = struct.unpack_from("<3I", raw, 0x60)
        self.segments = {}
        for i, name in enumerate(SEGMENTS):
            file_off, mem_off, size = struct.unpack_from("<3I", raw, 0x10 + i * 0x10)
            compressed = flags >> i & 1
            length = stored[i] if compressed else size
            blob = raw[file_off:file_off + length]
            if len(blob) != length:
                raise NsoError(f"{name}: truncated segment")
            if compressed:
                blob = lz4_block(blob, size)
            if flags >> (i + 3) & 1:
                expected = raw[0xA0 + i * 0x20:0xC0 + i * 0x20]
                if hashlib.sha256(blob).digest() != expected:
                    raise NsoError(f"{name}: the hash does not match")
            self.segments[name] = (mem_off, blob)
        image = bytearray(max(o + len(b) for o, b in self.segments.values()))
        for off, blob in self.segments.values():
            image[off:off + len(blob)] = blob
        self.image = bytes(image)
        self.dynsym_size = struct.unpack_from("<I", raw, 0x9C)[0]
        self.dynamic = self._dynamic()
        self.symbols = self._symbols()
        self.relocations = self._relocations()

    def _unpack(self, fmt, off):
        if off < 0 or off + struct.calcsize(fmt) > len(self.image):
            raise NsoError(f"address outside of the image: {off:#x}")
        return struct.unpack_from(fmt, self.image, off)

    def _dynamic(self):
        mod = self._unpack("<I", self.segments["text"][0] + 4)[0]
        magic, dyn = self._unpack("<4si", mod)
        if magic != b"MOD0":
            raise NsoError("the MOD0 header is missing")
        tags, off = {}, mod + dyn
        while True:
            tag, value = self._unpack("<qQ", off)
            if tag == 0:
                return tags
            tags.setdefault(tag, value)
            off += 16

    def _symbols(self):
        symtab, strtab = self.dynamic.get(DT_SYMTAB), self.dynamic.get(DT_STRTAB)
        if symtab is None or strtab is None:
            return []
        result = []
        for i in range(self.dynsym_size // 24):
            name, info, _, shndx, value, size = self._unpack("<IBBHQQ", symtab + i * 24)
            start = strtab + name
            end = self.image.find(b"\0", start)
            if end < 0:
                raise NsoError("unterminated symbol name")
            result.append({"name": self.image[start:end].decode("utf-8", "replace"),
                           "type": info & 15, "bind": info >> 4,
                           "defined": shndx != 0, "value": value, "size": size})
        return result

    def _relocations(self):
        result = []
        for tag, size_tag in ((DT_RELA, DT_RELASZ), (DT_JMPREL, DT_PLTRELSZ)):
            base = self.dynamic.get(tag)
            if base is None:
                continue
            for i in range(self.dynamic.get(size_tag, 0) // 24):
                off, info, addend = self._unpack("<QQq", base + i * 24)
                result.append((off, info & 0xFFFFFFFF, info >> 32, addend))
        return result

    @property
    def imports(self):
        return sorted(s["name"] for s in self.symbols if s["name"] and not s["defined"])

    def text_words(self):
        base, blob = self.segments["text"]
        words = array("I", blob[:len(blob) & ~3])
        if sys.byteorder == "big":
            words.byteswap()
        return base, words

    def register_uses(self, reg=18):
        """Addresses that name `reg`. Linear sweep, like the one below."""
        base, words = self.text_words()
        return [base + i * 4 for i, w in enumerate(words) if uses_register(w, reg)]

    def special_instructions(self):
        """Linear sweep of text: embedded data may give false positives."""
        base, words = self.text_words()
        found = []
        for i, w in enumerate(words):
            if w >> 24 not in (0xD4, 0xD5):
                continue
            if w & 0xFFE0001F == 0xD4000001:
                found.append((base + i * 4, f"svc {w >> 5 & 0xFFFF:#x}"))
            elif w & 0xFFD00000 == 0xD5100000:
                reg = "S{}_{}_C{}_C{}_{}".format(
                    2 + (w >> 19 & 1), w >> 16 & 7, w >> 12 & 15, w >> 8 & 15, w >> 5 & 7)
                found.append((base + i * 4, ("mrs " if w >> 21 & 1 else "msr ") + reg))
        return found


def uses_register(w, reg):
    """Whether the A64 instruction `w` names the general register `reg` (0-30)."""
    rd, rn, ra, rm = w & 31, w >> 5 & 31, w >> 10 & 31, w >> 16 & 31
    op = w >> 25 & 15
    if op in (8, 9):  # data processing with an immediate
        kind = w >> 23 & 7
        if kind in (0, 1, 5):  # adr/adrp, movz/movn/movk
            return rd == reg
        return reg in (rd, rn) or kind == 7 and rm == reg  # 7: extr
    if op in (10, 11):  # branches and system
        if w >> 25 & 0x3F in (0x1A, 0x1B):  # cbz/cbnz, tbz/tbnz
            return rd == reg
        if w >> 25 == 0x6B:  # br, blr, ret
            return rn == reg
        return w >> 22 == 0x354 and rd == reg  # mrs/msr
    if op in (5, 13):  # data processing with registers
        if w >> 24 & 31 == 0x1B:  # madd and its family
            return reg in (rd, rn, rm, ra)
        kind = w >> 21 & 0xFF
        if kind == 0xD2:  # ccmp/ccmn: Rd is flags and Rm may be an immediate
            return rn == reg or not w >> 11 & 1 and rm == reg
        if kind == 0xD6 and w >> 30 & 1:  # a single operand
            return reg in (rd, rn)
        return reg in (rd, rn, rm)
    if op in (4, 6, 12, 14):  # loads and stores
        simd, kind = w >> 26 & 1, w >> 27 & 7
        prefetch = w >> 30 == 3 and w >> 22 & 3 == 2 and not simd
        if kind == 3:  # literal, without a base register
            return not simd and w >> 30 != 3 and rd == reg
        if rn == reg:
            return True
        if kind == 1:
            if simd:  # ld1/st1 and the like, with post-increment
                return bool(w >> 23 & 1) and rm == reg
            return reg in (rd, ra, rm)  # exclusives
        if kind == 5:  # pairs
            return not simd and reg in (rd, ra)
        if not w >> 24 & 1 and w >> 21 & 1 and rm == reg:  # index or atomic
            return True
        return not simd and not prefetch and rd == reg
    # FP/SIMD: only conversions and moves touch general registers.
    if w >> 24 & 0x7F == 0x1E and w >> 21 & 1 and ra == 0 or \
            w >> 24 & 0x7F == 0x1E and not w >> 21 & 1:
        to_general = w >> 16 & 7 not in (2, 3, 7)
        return (rd if to_general else rn) == reg
    if w >> 21 & 0x1FF == 0x70 and w >> 10 & 1 and not w >> 29 & 1:
        kind = w >> 11 & 15
        if kind in (1, 3):  # dup, ins from a general register
            return rn == reg
        if kind in (5, 7):  # smov, umov
            return rd == reg
    return False


def group(name):
    if name.startswith("nvn"):
        return "nvn"
    if name.startswith("vk"):
        return "vulkan"
    if name.startswith("EOS_"):
        return "eos"
    for prefix in ("nnos", "nnsocket", "nnssl"):
        if name.startswith(prefix):
            return "nn::" + prefix[2:]
    if name.startswith("_ZN"):
        rest = name[3:].lstrip("KVrRO")
        parts = []
        if rest.startswith("St"):
            return "std"
        while rest[:1].isdigit() and len(parts) < 2:
            digits = len(rest) - len(rest.lstrip("0123456789"))
            n = int(rest[:digits])
            parts.append(rest[digits:digits + n])
            rest = rest[digits + n:]
        if parts:
            return "::".join(parts) if parts[0] == "nn" else parts[0]
    return "c++ (others)" if name.startswith("_Z") else "c / others"


def report(nso):
    return {
        "build_id": nso.build_id,
        "segments": {k: {"offset": o, "size": len(b)} for k, (o, b) in nso.segments.items()},
        "bss_size": nso.bss_size,
        "imports_by_group": dict(Counter(map(group, nso.imports)).most_common()),
        "relocations_by_type": dict(Counter(r[1] for r in nso.relocations)),
        "special_instructions": dict(Counter(t for _, t in nso.special_instructions())),
        "x18_uses": len(nso.register_uses(18)),
        "imports": nso.imports,
    }


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("nso")
    ap.add_argument("--json")
    args = ap.parse_args()
    try:
        with open(args.nso, "rb") as f:
            data = report(Nso(f.read()))
    except (OSError, NsoError) as e:
        sys.exit(f"error: {e}")
    if args.json:
        with open(args.json, "w", encoding="utf-8") as f:
            json.dump(data, f, indent=2, ensure_ascii=False)
    print(json.dumps({**data, "imports": len(data["imports"])}, indent=2, ensure_ascii=False))


if __name__ == "__main__":
    main()
