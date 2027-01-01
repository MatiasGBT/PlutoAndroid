"""Tests of the stub generator without a device. When run: tests/runtime/run.py."""
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / "tools" / "recomp"), str(ROOT / "tests")]
from recomp import Nso  # noqa: E402
from stubs import generate, imports_of, read_imports, write_list  # noqa: E402
from test_nso import build  # noqa: E402
from test_recomp import GOOD  # noqa: E402


class Stubs(unittest.TestCase):
    def setUp(self):
        self.nso = Nso(build(words=GOOD, reloc=0x2048))

    def test_function_stub_is_weak_and_named(self):
        functions, data = imports_of(self.nso)
        text = generate(functions, data)
        self.assertEqual((functions, data), (["hle__ZN2nn2fs8OpenFileEv"], []))
        self.assertIn(".weak hle__ZN2nn2fs8OpenFileEv\n", text)
        self.assertIn('.asciz "_ZN2nn2fs8OpenFileEv"', text)

    def test_weak_import_has_no_stub(self):
        next(s for s in self.nso.symbols if s["name"] == "_ZN2nn2fs8OpenFileEv")["bind"] = 2
        functions, data = imports_of(self.nso)
        self.assertEqual((functions, data), ([], []))
        self.assertNotIn(".weak", generate(functions, data))

    @unittest.skipUnless((ROOT / "game/exefs/main").exists(), "there is no game")
    def test_the_list_is_that_of_the_game(self):
        found = imports_of(Nso((ROOT / "game/exefs/main").read_bytes()))
        path = ROOT / "runtime/imports.txt"
        self.assertEqual(path.read_text(encoding="ascii"), write_list(*found))
        self.assertEqual(read_imports(path), found)


if __name__ == "__main__":
    unittest.main()
