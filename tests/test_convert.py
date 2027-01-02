"""The converter of the app, in Java, against the ones of the PC: both have to give the same bytes."""
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / "tools"), str(ROOT / "tools/recomp"), str(ROOT / "tests")]
import known_files  # noqa: E402
import recomp  # noqa: E402
import wide  # noqa: E402
from test_nso import build  # noqa: E402
from test_recomp import GOOD  # noqa: E402
from toolchain import EXE, find_java  # noqa: E402

JAVA, MAIN, ROMFS = find_java(), ROOT / "game/exefs/main", ROOT / "game/romfs"


def list_files(folder):
    return {f.relative_to(folder).as_posix(): f for f in folder.rglob("*") if f.is_file()}


class Java(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        folder = tempfile.TemporaryDirectory()
        cls.addClassCleanup(folder.cleanup)
        cls.root = Path(folder.name)
        subprocess.run([JAVA / f"javac{EXE}", "-encoding", "UTF-8", "-source", "11", "-target", "11", "-Xlint:-options", "-d",
                        cls.root / "classes", *(ROOT / "android/java/io/github/matiasgbt/plutoandroid/convert").glob("*.java"),
                        ROOT / "tests/convert/InstallerTest.java"], check=True)

    def run_class(self, name, *args):
        return subprocess.run([JAVA / f"java{EXE}", "-cp", self.root / "classes", f"io.github.matiasgbt.plutoandroid.convert.{name}",
                               *map(str, args)], capture_output=True, text=True)


@unittest.skipUnless(JAVA, "there is no JDK")
class Convert(Java):
    def java(self, raw, width):
        (self.root / "main").write_bytes(raw)
        done = self.run_class("Recompiler", self.root / "main", self.root / "out.so", "libgame.so", width)
        return done.stderr or (self.root / "out.so").read_bytes()

    def same(self, raw, width=1920):
        expected, found = recomp.recompile(recomp.Nso(raw), width=width)[0], self.java(raw, width)
        self.assertIsInstance(found, bytes, found)
        self.assertEqual(len(found), len(expected))
        self.assertTrue(found == expected, "the bytes are different")

    def test_synthetic(self):
        self.same(build(words=GOOD, reloc=0x2048))

    def test_what_cannot_be_converted(self):
        self.assertIn("not an NSO", self.java(b"PFS0" + bytes(0x200), 1920))
        self.assertIn("without a conversion", self.java(build(words=[*GOOD[:-1], 0xD4000021], reloc=0x2048), 1920))
        self.assertIn("not the known version", self.java(build(words=GOOD, reloc=0x2048), 2400))

    @unittest.skipUnless(MAIN.exists(), "there is no game")
    def test_the_game(self):
        for width in (1920, 2400, wide.width_for(3200, 1440), wide.width_for(2340, 1080)):
            with self.subTest(width=width):
                self.same(MAIN.read_bytes(), width)

    @unittest.skipUnless(ROMFS.exists(), "there is no game")
    def test_the_interface(self):
        for width in (2400, wide.width_for(2340, 1080), 3984):
            with self.subTest(width=width):
                out = self.root / str(width)
                subprocess.run([sys.executable, ROOT / "tools/assets/wide.py", ROMFS, out, "--width", str(width)], check=True,
                               capture_output=True)
                done = self.run_class("Interface", ROMFS, out / "java", width, ROOT / "tools/assets/hud.lua")
                self.assertEqual(done.stderr, "")
                expected, found = (list_files(out / name) for name in (f"wide{width}", "java"))
                self.assertGreater(len(expected), 50)
                self.assertEqual(sorted(found), sorted(expected))
                self.assertEqual([n for n in found if found[n].read_bytes() != expected[n].read_bytes()], [])


@unittest.skipUnless(JAVA and MAIN.exists(), "there is no JDK, or no game")
class Install(Java):
    """The whole installation, with the real main and a few made-up files. Without screens: 1920 changes nothing there."""

    def setUp(self):
        self.folder = Path(tempfile.mkdtemp(dir=self.root))
        self.home, self.source = self.folder / "home", self.folder / "chosen"
        self.game = self.source / "title"
        self.package = "Content/Win/Packages/720p/A.pkg"
        for name, data in {"exefs/main": MAIN.read_bytes(), "exefs/rtld": b"r", "exefs/main.npdm": b"n", "control/icon_X.dat": b"i",
                           "romfs/Content/a.txt": b"a" * 100, "romfs/Content/Sub/b.txt": b"b" * 200, f"romfs/{self.package}": b"p" * 300,
                           "romfs/nro/c": b"c"}.items():
            self.write(self.game / name, data)
        self.list = self.folder / "known.txt"
        known_files.save(known_files.game_files(self.game), self.list)

    def write(self, file, data):
        file.parent.mkdir(parents=True, exist_ok=True)
        file.write_bytes(data)

    def install(self, action="run", source=None):
        done = self.run_class("InstallerTest", self.home, source or self.source, self.list, ROOT / "tools/assets/hud.lua", 1920, action)
        self.assertEqual(done.stderr, "")
        return done.stdout.strip()

    def check_installed(self, astc=True):
        rom = self.home / "rom"
        self.assertEqual((rom / "Content/Sub/b.txt").read_bytes(), b"b" * 200)
        self.assertEqual((rom / self.package).read_bytes(), b"p" * 299 + (b"q" if astc else b"p"))
        self.assertEqual((rom / "textures.astc").exists(), astc)
        self.assertGreater((self.home / "libgame.so").stat().st_size, 1 << 20)
        self.assertFalse((self.home / "original").exists())
        self.assertEqual(list(self.home.rglob("*.part")), [])

    def test_the_app_looks_for_the_same_version(self):
        java = (ROOT / "android/java/io/github/matiasgbt/plutoandroid/convert/Installer.java").read_text(encoding="utf-8")
        version = java.split('String VERSION = "')[1].split('"')[0]
        self.assertIn(f'kConverter[] = "{version}"', (ROOT / "android/app.cpp").read_text(encoding="utf-8"))

    def test_whole(self):
        self.assertEqual(self.install(), "ready true opened 5")
        self.check_installed()
        self.assertEqual(self.install("again"), "ready true opened 0")  # a new version of the converter
        self.check_installed()

    def test_a_phone_that_reads_bc7(self):
        self.assertEqual(self.install("bc7"), "ready true opened 5")
        self.check_installed(astc=False)

    def test_it_goes_on_after_stopping(self):
        self.assertIn("CANCELLED", self.install("stop:250"))
        self.assertFalse((self.home / "ready").exists())
        self.assertIn("CANCELLED", self.install(f"stop:{2 ** 31 - 1}"))  # at the first texture
        self.assertTrue((self.home / "copied").exists())
        self.assertEqual(self.install("again"), "ready true opened 0")
        self.check_installed()

    def test_a_texture_is_not_converted_twice(self):
        self.install(f"stop:{2 ** 31 - 1}")
        self.write(self.home / "original" / self.package, b"p" * 300)
        self.write(self.home / "rom" / self.package, b"p" * 299 + b"q")  # it stopped before deleting the original
        self.assertEqual(self.install("again"), "ready true opened 0")
        self.check_installed()

    def test_stopping_after_converting_while_it_copies(self):
        self.assertIn("CANCELLED", self.install("after:301"))  # the package goes first, and has 300 bytes
        self.assertFalse((self.home / "copied").exists())
        self.assertFalse((self.home / "original" / self.package).exists())
        self.assertFalse((self.home / "rom/textures.astc").exists())
        self.assertEqual(self.install(), "ready true opened 3")  # main and two files: not the package
        self.check_installed()

    def test_stopping_while_it_converts_and_copies(self):
        self.assertIn("CANCELLED", self.install("held:301"))
        self.assertFalse((self.home / "copied").exists())
        self.assertEqual((self.home / "original" / self.package).read_bytes(), b"p" * 300)
        self.assertFalse((self.home / "rom" / self.package).exists())
        self.assertIn("nothing to delete", self.install("clean"))
        self.assertEqual(self.install(), "ready true opened 3")
        self.check_installed()

    def test_a_package_that_cannot_be_converted(self):
        self.assertIn("A.pkg: broken", self.install("broken"))
        self.assertFalse((self.home / "ready").exists())
        self.assertEqual((self.home / "original" / self.package).read_bytes(), b"p" * 300)
        self.install()
        self.check_installed()

    def test_what_is_wrong_with_the_folder(self):
        empty = self.folder / "empty"
        empty.mkdir()
        self.assertIn("NOT_FOUND", self.install(source=empty))
        self.write(empty / "game.NSP", b"PFS0")
        self.assertIn("ENCRYPTED", self.install(source=empty))
        (self.game / "romfs/Content/a.txt").write_bytes(b"A" * 100)
        self.assertEqual(self.install(), "DAMAGED 1 romfs/Content/a.txt")
        (self.game / "romfs/Content/a.txt").unlink()
        self.assertIn("INCOMPLETE 1", self.install())
        self.assertFalse((self.home / "copied").exists())
        (self.game / "exefs/main").write_bytes(build(words=GOOD, reloc=0x2048))
        self.assertIn("VERSION", self.install())
        shutil.copytree(self.game, self.source / "other")
        self.assertIn("SEVERAL 2", self.install())

    def test_cleaning(self):
        self.write(self.source / "photo.jpg", b"mine")
        self.install()
        self.assertEqual(self.install("clean"), "others 0")
        self.assertEqual(list(self.source.iterdir()), [self.source / "photo.jpg"])
        self.check_installed()
        self.assertIn("nothing to delete", self.install("clean"))

    def test_cleaning_keeps_what_is_not_of_the_game(self):
        self.write(self.game / "romfs/Content/Sub/mine.txt", b"mine")
        self.install()
        self.write(self.game / "notes.txt", b"mine")
        self.write(self.game / "romfs/Content/a.txt", b"changed after copying it")
        (self.game / "romfs/empty").mkdir()
        self.assertEqual(self.install("clean"), "others 3")
        self.assertEqual({p.relative_to(self.game).as_posix() for p in self.game.rglob("*") if p.is_file()},
                         {"romfs/Content/Sub/mine.txt", "notes.txt", "romfs/Content/a.txt"})
        self.assertTrue((self.game / "romfs/empty").is_dir())

    def test_cleaning_only_when_it_is_ready(self):
        self.install(f"stop:{2 ** 31 - 1}")
        self.assertIn("nothing to delete", self.install("clean"))
        self.assertTrue((self.game / "romfs/Content/a.txt").exists())


if __name__ == "__main__":
    unittest.main()
