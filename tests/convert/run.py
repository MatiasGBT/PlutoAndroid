"""Converts a made-up package on the device and on the PC, and compares them: android/convert.

Usage: python run.py [--serial DEVICE]

It needs the source of astcenc, in build/astcenc-src; without it, or without Node.js, it says so and passes.
Measured in the game: on the phone 45 of 112 million blocks are not those of the PC, and are as good.
"""
import argparse
import random
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import native  # noqa: E402
from toolchain import Toolchain, find_astcenc_source  # noqa: E402

REMOTE = "/data/local/tmp/plutoandroid_convert"
NAME = "Content/Win/Packages/720p/Test.pkg"


def literal(data):
    """An LZ4 block that does not compress."""
    if len(data) < 15:
        return bytes([len(data) << 4]) + data
    left = len(data) - 15
    return b"\xf0" + b"\xff" * (left // 255) + bytes([left % 255]) + data


def unpack(data):
    """Of LZ4, as simple as possible: it is what the other two are checked with."""
    out, at = bytearray(), 0

    def length(n):
        nonlocal at
        while n >= 15 and data[at] == 255:
            n, at = n + 255, at + 1
        if n >= 15:
            n, at = n + data[at], at + 1
        return n

    while at < len(data):
        token, at = data[at], at + 1
        n = length(token >> 4)
        out += data[at:at + n]
        at += n
        if at < len(data):
            distance, at = data[at] | data[at + 1] << 8, at + 2
            for _ in range(length(token & 15) + 4):
                out.append(out[-distance])
    return bytes(out)


def texture(width, height, rng):
    """Smooth blocks of mode 6, and some of the others at random."""
    blocks = bytearray()
    for i in range(width * height // 16):
        if i % 50 == 0:
            mode = rng.randrange(8)
            blocks += bytes([rng.randrange(256) >> (mode + 1) << (mode + 1) & 255 | 1 << mode]) + rng.randbytes(15)
        else:
            a = [rng.randrange(40, 60) for _ in range(8)]
            value, at = 1 << 6, 7
            for end in a:
                value, at = value | end << at, at + 7
            blocks += (value | rng.getrandbits(128 - at) << at).to_bytes(16, "little")
    return b"XNBw\x06" + bytes(5) + struct.pack("<5I", 28, width, height, 1, len(blocks)) + blocks


def package(blocks):
    return b"\x07\0\0\0" + b"".join(b"\1" + struct.pack(">I", len(p)) + p for p in map(literal, blocks))


def read(raw):
    at, blocks = 4, []
    while at < len(raw):
        size = struct.unpack_from(">I", raw, at + 1)[0]
        blocks.append(unpack(raw[at + 5:at + 5 + size]))
        at += 5 + size
    return raw[:4], blocks


def check(ok, text):
    print(f"{'ok' if ok else 'FAILED'}: {text}")
    return ok


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--serial")
    ap.add_argument("--ndk", type=Path)
    args = ap.parse_args()
    tools, source = Toolchain(), find_astcenc_source()
    if not (source and tools.node and tools.astcenc):
        print("skipped: the source of astcenc, the program or Node.js is missing")
        return 0
    out = ROOT / "build/convert"
    native.build_converter(args.ndk or tools.ndk, tools.cmake, source, out)
    adb = [tools.adb, *(["-s", args.serial] if args.serial else [])]

    def run(*packages):
        return subprocess.run([*adb, "shell", f"cd {REMOTE} && ./convert_textures 4 {' '.join(packages)}"],
                              capture_output=True, text=True).stdout

    rng = random.Random(1)
    original = [b"before" + texture(128, 64, rng) + b"between" + texture(64, 256, rng) + b"after", b"nothing here" * 9]
    with tempfile.TemporaryDirectory() as folder:
        folder = Path(folder)
        file = folder / "rom" / NAME
        file.parent.mkdir(parents=True)
        file.write_bytes(package(original))
        subprocess.run([tools.node, ROOT / "tools/assets/textures.mjs", "--astcenc", tools.astcenc, "--rom", folder / "rom",
                        "--out", folder / "pc"], check=True, capture_output=True)
        (folder / "bad.pkg").write_bytes(package(original)[:-20])
        subprocess.run([*adb, "shell", f"rm -rf {REMOTE}; mkdir -p {REMOTE}"], check=True)
        subprocess.run([*adb, "push", out / "convert_textures", file, folder / "bad.pkg", f"{REMOTE}/"], check=True, capture_output=True)
        subprocess.run([*adb, "shell", f"chmod 755 {REMOTE}/convert_textures"], check=True)
        text, bad = run("Test.pkg", "out.pkg"), run("bad.pkg", "bad.out")
        files = subprocess.run([*adb, "shell", f"ls {REMOTE}"], capture_output=True, text=True).stdout.split()
        phone = folder / "phone.pkg"
        subprocess.run([*adb, "pull", f"{REMOTE}/out.pkg", phone], capture_output=True)
        subprocess.run([*adb, "shell", f"rm -rf {REMOTE}"], check=True)
        results = [check("2 textures" in text and phone.exists(), "the package is converted"),
                   check("too short" in bad and not any(n.startswith("bad.out") for n in files), "a cut package leaves nothing")]
        if phone.exists():
            (head, mine), (_, pc), (_, now) = (read(p) for p in (phone.read_bytes(), (folder / "pc" / NAME).read_bytes(), package(original)))
            results.append(check(head == b"\x07\0\0\0" and [len(b) for b in mine] == [len(b) for b in pc] and mine[1] == now[1],
                                 "the sizes and what is not a texture are the same"))
            first = len(b"before") + 30
            spans = [(first, 128 * 64), (first + 128 * 64 + len(b"between") + 30, 64 * 256)]
            different = sum(mine[0][k:k + 16] != pc[0][k:k + 16] for at, size in spans for k in range(at, at + size, 16))
            results.append(check(different <= 15, f"{different} of {sum(s for _, s in spans) // 16} blocks are not those of the PC"))
            a, b = bytearray(mine[0]), bytearray(now[0])
            for at, size in spans:
                a[at:at + size] = b[at:at + size] = bytes(size)
            results.append(check(a == b, "nothing but the textures changed"))
    return 0 if all(results) else 1


if __name__ == "__main__":
    sys.exit(main())
