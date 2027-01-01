"""Tests with a synthetic NSO of our own; they use no game data."""
import hashlib
import struct
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools" / "nso"))
from nso import Nso, NsoError, group, lz4_block, uses_register  # noqa: E402


def lz4_literals(data):
    n = len(data)
    if n < 15:
        return bytes([n << 4]) + data
    q, r = divmod(n - 15, 255)
    return b"\xf0" + b"\xff" * q + bytes([r]) + data


TEXT = (0x14000002, 0x1000, 0xD4000421, 0xD53BD060, 0xD503201F)


def build(compress=True, corrupt=False, words=TEXT, reloc=0x2100):
    # text: b, pointer to MOD0, svc 0x21, mrs x0 tpidrro_el0, nop
    text = struct.pack("<5I", *words)
    strs = b"\0_ZN2nn2fs8OpenFileEv\0local\0"
    syms = bytes(24) + struct.pack("<IBBHQQ", 1, 0x12, 0, 0, 0, 0)
    syms += struct.pack("<IBBHQQ", strs.index(b"local"), 0x12, 0, 1, 8, 4)
    ro = struct.pack("<4s6i", b"MOD0", 0x1000, 0, 0, 0, 0, 0).ljust(0x20, b"\0")
    ro += syms + struct.pack("<QQq", reloc, 1 << 32 | 1026, 0) + strs
    sym, rela = 0x1020, 0x1020 + len(syms)
    data = b"".join(struct.pack("<qQ", *t) for t in
                    ((6, sym), (5, rela + 24), (23, rela), (2, 24), (0, 0)))
    head = bytearray(0x100)
    struct.pack_into("<4sIII", head, 0, b"NSO0", 0, 0, 0x3F if compress else 0x38)
    struct.pack_into("<I", head, 0x3C, 0x40)
    struct.pack_into("<I", head, 0x9C, len(syms))
    body = b""
    for i, (mem, seg) in enumerate(((0, text), (0x1000, ro), (0x2000, data))):
        blob = lz4_literals(seg) if compress else seg
        struct.pack_into("<3I", head, 0x10 + i * 16, 0x100 + len(body), mem, len(seg))
        struct.pack_into("<I", head, 0x60 + i * 4, len(blob))
        head[0xA0 + i * 32:0xC0 + i * 32] = hashlib.sha256(seg).digest()
        body += blob
    if corrupt:
        body = body[:-1] + bytes([body[-1] ^ 1])
    return bytes(head) + body


class Lz4(unittest.TestCase):
    def test_overlapping_match(self):
        self.assertEqual(lz4_block(b"\x24ab\x02\x00\x10c", 11), b"ababababab" + b"c")

    def test_non_overlapping_match(self):
        self.assertEqual(lz4_block(b"\x40abcd\x04\x00\x10e", 9), b"abcdabcde")

    def test_long_literals(self):
        data = bytes(range(256)) * 3
        self.assertEqual(lz4_block(lz4_literals(data), len(data)), data)

    def test_errors(self):
        for bad in (b"\x50ab", b"\x10a\x05\x00\x10b", b"\x10a\x00\x00\x10b", b"\xf0", b"\x10a\x01"):
            with self.subTest(bad), self.assertRaises(NsoError):
                lz4_block(bad, 10)


class Parser(unittest.TestCase):
    def test_parse(self):
        for compress in (True, False):
            with self.subTest(compress=compress):
                n = Nso(build(compress))
                self.assertEqual(n.imports, ["_ZN2nn2fs8OpenFileEv"])
                self.assertEqual(n.relocations, [(0x2100, 1026, 1, 0)])
                self.assertEqual(n.bss_size, 0x40)
                self.assertEqual(n.special_instructions(),
                                 [(8, "svc 0x21"), (12, "mrs S3_3_C13_C0_3")])

    def test_rejects_bad_input(self):
        for bad in (b"", b"PFS0" + bytes(0x200), build()[:-20], build(corrupt=True)):
            with self.subTest(len(bad)), self.assertRaises(NsoError):
                Nso(bad)

    def test_group(self):
        self.assertEqual(group("_ZN2nn2fs8OpenFileEv"), "nn::fs")
        self.assertEqual(group("_ZNSt3__16threadD1Ev"), "std")
        self.assertEqual(group("nvnBootstrapLoader"), "nvn")
        self.assertEqual(group("malloc"), "c / others")


class Registers(unittest.TestCase):
    def test_uses_x18(self):
        for word, text in ((0x91000412, "add x18, x0, #1"), (0xF9400240, "ldr x0, [x18]"),
                           (0xA9404801, "ldp x1, x18, [x0]"), (0xD61F0240, "br x18"),
                           (0xB4000012, "cbz x18"), (0x9B124820, "madd x0, x1, x18, x18"),
                           (0x9E620240, "scvtf d0, x18"), (0xD53BD052, "mrs x18, tpidr_el0")):
            with self.subTest(text):
                self.assertTrue(uses_register(word, 18))

    def test_ignores_other_fields_with_18(self):
        for word, text in ((0xD503201F, "nop"), (0x3DC00012, "ldr q18, [x0]"),
                           (0xD2800240, "mov x0, #18"), (0xFA520800, "ccmp x0, #18, #0, eq"),
                           (0x1E604012, "fmov d18, d0"), (0x14000012, "b +72")):
            with self.subTest(text):
                self.assertFalse(uses_register(word, 18))


if __name__ == "__main__":
    unittest.main()
