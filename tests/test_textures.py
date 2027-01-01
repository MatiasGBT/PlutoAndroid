"""Runs the tests of the texture converter, which is written for Node."""
import subprocess
import unittest
from pathlib import Path


class Textures(unittest.TestCase):
    def test_converter(self):
        done = subprocess.run(["node", "--test", str(Path(__file__).with_name("textures.test.mjs"))],
                              stdout=subprocess.PIPE, stderr=subprocess.STDOUT, encoding="utf-8")
        self.assertEqual(done.returncode, 0, done.stdout)


if __name__ == "__main__":
    unittest.main()
