"""Tests of the recompiler without a device. For the real run: tests/recomp/run.py."""
import struct
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / "tools" / "recomp"), str(ROOT / "tests")]
from recomp import BASE, Nso, RecompError, branch, recompile  # noqa: E402
from test_nso import TEXT, build  # noqa: E402

# b, pointer to MOD0, mrs x3 tpidr_el0, mrs x4 cntvct_el0, nop
GOOD = (0x14000002, 0x1000, 0xD53BD043, 0xD53BE044, 0xD503201F)


class Elf:
    def __init__(self, raw):
        self.raw = raw
        phoff, count = struct.unpack_from("<Q", raw, 32)[0], struct.unpack_from("<H", raw, 56)[0]
        self.phdrs = [struct.unpack_from("<IIQQQQQQ", raw, phoff + i * 56) for i in range(count)]

    def word(self, addr, fmt="<I"):
        for kind, _, off, vaddr, _, size, _, _ in self.phdrs:
            if kind == 1 and vaddr <= addr < vaddr + size:
                return struct.unpack_from(fmt, self.raw, off + addr - vaddr)[0]
        raise AssertionError(f"{addr:#x} is not loaded")


def target(addr, word):
    assert word >> 26 == 5
    return addr + ((word & 0x3FFFFFF ^ 0x2000000) - 0x2000000) * 4


class Recomp(unittest.TestCase):
    def convert(self, **kw):
        raw, stats = recompile(Nso(build(**{"words": GOOD, "reloc": 0x2048, **kw})))
        return Elf(raw), stats

    def test_tls_access_goes_through_stub(self):
        elf, stats = self.convert()
        site = BASE + 8
        stub = target(site, elf.word(site))
        self.assertEqual(elf.word(stub), 0xD53BD043)  # same register as the original
        self.assertEqual(elf.word(stub + 4), 0xF9400863)  # ldr x3, [x3, #16]
        self.assertEqual(target(stub + 8, elf.word(stub + 8)), site + 4)
        self.assertEqual(stats["tls_sites"], 1)

    def test_rest_of_text_is_untouched(self):
        elf, _ = self.convert()
        for i in (0, 1, 3, 4):
            self.assertEqual(elf.word(BASE + i * 4), GOOD[i])

    def test_imports_are_renamed(self):
        elf, stats = self.convert()
        self.assertEqual(stats["functions"], ["hle__ZN2nn2fs8OpenFileEv"])
        self.assertIn(b"\0game_local\0", elf.raw)

    def test_segments_are_loadable(self):
        elf, _ = self.convert()
        end = 0
        for kind, flags, off, addr, _, size, mem, alignment in elf.phdrs:
            if kind != 1:
                continue
            self.assertEqual((addr - off) % alignment, 0)
            self.assertGreaterEqual(addr & -0x1000, end)
            self.assertNotEqual(flags & 3, 3, "writable and executable segment")
            self.assertLessEqual(off + size, len(elf.raw))
            end = addr + mem

    def test_rejects_what_it_cannot_convert(self):
        with self.assertRaisesRegex(RecompError, "svc 0x21"):
            self.convert(words=TEXT)
        with self.assertRaisesRegex(RecompError, "outside of data"):
            self.convert(reloc=0x1000)

    def test_branch_range(self):
        self.assertEqual(branch(0x100, 0xFC), 0x17FFFFFF)
        with self.assertRaises(RecompError):
            branch(0, 1 << 27)


if __name__ == "__main__":
    unittest.main()
