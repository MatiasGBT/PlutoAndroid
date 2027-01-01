"""Tests of the wide screen, for main and for its interface, with files of our own."""
import struct
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / "tools" / "recomp"), str(ROOT / "tests")]
import aim  # noqa: E402
import wide  # noqa: E402
from recomp import Nso, RecompError, recompile  # noqa: E402
from test_nso import build  # noqa: E402
from test_recomp import GOOD  # noqa: E402


class WideMain(unittest.TestCase):
    def setUp(self):
        self.image = bytearray(0x700000)
        for at, old, _ in wide.patches(2400):
            struct.pack_into("<I", self.image, at, old)

    def test_changes_every_place(self):
        self.assertEqual(wide.widen(self.image, 2400), 1600)
        words = {at: struct.unpack_from("<I", self.image, at)[0] for at, _, _ in wide.patches(2400)}
        self.assertEqual(words[0x6A1F5C], 0x45160000)  # 2400.0
        self.assertEqual(words[0x416EA8], 0x52812C09)  # mov w9, #2400
        self.assertEqual(words[0x364948], 0x52A8A2C9)  # mov w9, #0x45160000
        self.assertEqual(words[0x5EC648], 0xD2C12C08)  # mov x8, #2400 << 32
        self.assertEqual(words[0x42FBE4], 0x14000007)  # b, over what hides the display settings
        self.assertEqual(words[0x420370], 0xD0005668)  # adrp x8, 0xeee000
        self.assertEqual(words[0x4216D0], 0xB0005668)  # the same, from the next page
        self.assertEqual(words[0x4216D4], 0x52890049)  # mov w9, #0x4802
        self.assertEqual(words[0x2492D8], 0xD280C809)  # mov x9, #1600

    def test_another_version_is_rejected(self):
        self.image[0x416EA8] ^= 1
        with self.assertRaisesRegex(ValueError, "not the known version"):
            wide.widen(self.image, 2400)
        with self.assertRaisesRegex(RecompError, "not the known version"):
            recompile(Nso(build(words=GOOD, reloc=0x2048)), width=2400)

    def test_widths_that_do_not_fit(self):
        for width in (1280, 2401, 2399, 6000):
            with self.assertRaises(ValueError):
                wide.widen(self.image, width)


class RightStick(unittest.TestCase):
    def setUp(self):
        self.image = bytearray(0x5DD200)
        for at in (*aim.ADDED, aim.WALKS):
            struct.pack_into("<I", self.image, at, aim.branch(at, aim.DPAD, True))
        struct.pack_into("<I", self.image, aim.DIRECT, aim.DIRECT_WORD)

    def test_only_aiming_changes(self):
        self.assertTrue(aim.applies(self.image))
        at = 0x2C30DB0
        words = aim.install(self.image, at)
        self.assertEqual(len(words) * 4, aim.SIZE)
        word = lambda site: struct.unpack_from("<I", self.image, site)[0]  # noqa: E731
        self.assertEqual([word(site) for site in aim.ADDED], [aim.branch(site, at, True) for site in aim.ADDED])
        self.assertEqual(word(aim.WALKS), aim.branch(aim.WALKS, aim.DPAD, True))
        self.assertEqual(words[9], aim.branch(at + 36, aim.DPAD))  # at rest, as before
        self.assertFalse(aim.applies(self.image))

    def test_another_main_is_left_alone(self):
        self.assertFalse(aim.applies(bytearray(0x700000)))
        self.assertFalse(recompile(Nso(build(words=GOOD, reloc=0x2048)))[1]["aims"])


if __name__ == "__main__":
    unittest.main()
