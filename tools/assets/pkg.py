"""Catalogs the textures of the .pkg files: formats, counts and size.

Usage: python pkg.py PKG_FOLDER

A .pkg is a 4-byte header and a series of blocks: mark (1 = LZ4), big-endian size and
data. Inside there are XNB resources; here they are found by their signature, without
interpreting the rest of the container.
"""
import argparse
import re
import struct
import sys
from collections import Counter
from multiprocessing import Pool
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "nso"))
from nso import lz4_block  # noqa: E402

FORMATS = {0: "RGBA8", 12: "A8", 28: "BC7"}


def blocks(raw):
    i = 4
    while i < len(raw):
        if raw[i] != 1:
            raise ValueError(f"block of type {raw[i]} at {i:#x}")
        size = struct.unpack_from(">I", raw, i + 1)[0]
        i += 5
        if i + size > len(raw):
            raise ValueError("truncated block")
        yield lz4_block(raw[i:i + size])
        i += size


def textures(block):
    """(format, width, height, bytes) of each 2D texture in the block."""
    for m in re.finditer(rb"XNBw\x06", block):
        if m.start() + 30 > len(block):
            continue
        fmt, w, h, _, size = struct.unpack_from("<5I", block, m.start() + 10)
        # 3D tables use another layout: the third field is the depth.
        yield (fmt, w, h, size)


def catalog(path):
    count, size = Counter(), Counter()
    for block in blocks(Path(path).read_bytes()):
        for fmt, _, _, n in textures(block):
            count[fmt] += 1
            size[fmt] += n
    return count, size


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("folder", type=Path)
    files = sorted(ap.parse_args().folder.glob("*.pkg"), key=lambda p: -p.stat().st_size)
    if not files:
        sys.exit("error: there are no .pkg files")
    count, size = Counter(), Counter()
    with Pool(min(6, len(files))) as pool:
        for c, s in pool.imap_unordered(catalog, files):
            count += c
            size += s
    for fmt, n in count.most_common():
        print(f"{FORMATS.get(fmt, fmt)}: {n} textures, {size[fmt] / 2**20:.0f} MiB")


if __name__ == "__main__":
    main()
