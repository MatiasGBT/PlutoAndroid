"""Tests of what the app is made with, with files of our own."""
import hashlib
import struct
import sys
import tempfile
import unittest
import xml.etree.ElementTree as ElementTree
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / "tools"), str(ROOT / "tools/recomp")]
import build_apk  # noqa: E402
import known_files  # noqa: E402
import wide  # noqa: E402


class KnownFiles(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.game = Path(folder.name) / "game"
        for name in ("exefs/main", "romfs/Content/a", "romfs/Content/b"):
            (self.game / name).parent.mkdir(parents=True, exist_ok=True)
            (self.game / name).write_bytes(name.encode())
        self.list = Path(folder.name) / "known.txt"
        known_files.save(known_files.game_files(self.game), self.list)

    def compare(self):
        return known_files.compare(known_files.game_files(self.game), known_files.load(self.list))

    def test_whole(self):
        self.assertEqual(self.compare(), ([], 0, []))
        self.assertNotIn("Content", self.list.read_text())

    def test_damaged_missing_and_unknown(self):
        (self.game / "exefs/main").write_bytes(b"")
        (self.game / "romfs/Content/a").unlink()
        (self.game / "romfs/Content/mine").write_bytes(b"")
        self.assertEqual(self.compare(), (["exefs/main"], 1, ["romfs/Content/mine"]))


class Screen(unittest.TestCase):
    def test_widths(self):
        for screen, width in (((2400, 1080), 2400), ((1080, 2400), 2400), ((1920, 1080), 1920), ((3120, 1440), 2304),
                              ((2340, 1080), 2304), ((9000, 1080), 3984), ((1600, 1200), 1920)):
            self.assertEqual(wide.width_for(*screen), width)

    def test_main_accepts_them_all(self):
        for width in sorted({wide.width_for(long, 1080) for long in range(1920, 4100, 7)}):
            image = bytearray(0x700000)
            for at, old, _ in wide.patches(width):
                struct.pack_into("<I", image, at, old)
            wide.widen(image, width)


class App(unittest.TestCase):
    def test_the_game_does_not_go_in(self):
        self.assertNotIn("libgame.so", build_apk.LIBRARIES)

    def test_providers(self):
        android = "{http://schemas.android.com/apk/res/android}"
        for test, package in (False, "io.github.matiasgbt.plutoandroid"), (True, "io.github.matiasgbt.plutoandroid.test"):
            providers = ElementTree.fromstring(build_apk.manifest(test)).findall("application/provider")
            self.assertEqual([p.get(android + "authorities") for p in providers], [package + ".saves", package + ".recompsaves"])
        # RecompLauncher asks for the file as it is.
        door = (ROOT / "android/java/com/recomplauncher/savedoor/RecompSaveDoor.java").read_bytes()
        self.assertEqual(hashlib.sha256(door).hexdigest(), "401b65ea8b6d278cee9fca55c3143fb75f49916513821496a49e74b706153f28")


if __name__ == "__main__":
    unittest.main()
