"""Run every test: PC unit tests, recompiler, runtime and converter of textures. Builds everything first.

Usage: python run_all.py [--serial DEVICE] [--ndk FOLDER]

The suites use separate folders, on the PC and on the device, so they run at once.
"""
import argparse
import os
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve().parent


def run(suite):
    name, command = suite
    done = subprocess.run([sys.executable, *command], stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                          cwd=HERE.parent, env={**os.environ, "PYTHONIOENCODING": "utf-8"})
    return name, done.returncode, done.stdout.decode("utf-8", "replace")


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--serial")
    ap.add_argument("--ndk")
    args = ap.parse_args()
    extra = [a for key in ("serial", "ndk") if getattr(args, key) for a in (f"--{key}", getattr(args, key))]
    suites = [("unit", ["-m", "unittest", "discover", "-s", "tests"]),
              ("recomp", ["tests/recomp/run.py", *extra]),
              ("runtime", ["tests/runtime/run.py", *extra]),
              ("convert", ["tests/convert/run.py", *extra])]
    with ThreadPoolExecutor() as pool:
        results = list(pool.map(run, suites))
    for name, code, output in results:
        print(f"== {name}: {'ok' if code == 0 else f'FAILED (exit code {code})'}\n{output.rstrip()}")
    failed = [name for name, code, _ in results if code]
    print(f"\nFAILED: {', '.join(failed)}" if failed else "\nALL PASSED")
    return bool(failed)


if __name__ == "__main__":
    sys.exit(main())
