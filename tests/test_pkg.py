"""Tests with a synthetic .pkg of our own; they use no game data."""
import struct
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools" / "assets"))
from pkg import blocks, textures  # noqa: E402

XNB = b"XNBw\x06\x00" + struct.pack("<6I", 0, 28, 4, 4, 1, 16) + bytes(16)


def pkg(kind=1):
    lz4 = b"\xf0" + bytes([len(XNB) - 15]) + XNB
    return b"\x20\0\0\x07" + bytes([kind]) + struct.pack(">I", len(lz4)) + lz4


class Pkg(unittest.TestCase):
    def test_reads_texture(self):
        found = [t for b in blocks(pkg()) for t in textures(b)]
        self.assertEqual(found, [(28, 4, 4, 16)])

    def test_rejects_bad_blocks(self):
        for raw in (pkg(kind=0), pkg()[:-1]):
            with self.assertRaises(ValueError):
                list(blocks(raw))


if __name__ == "__main__":
    unittest.main()
