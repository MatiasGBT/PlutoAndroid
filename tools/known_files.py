"""Checks that the extracted game is whole, against the hashes of the files of the version that works.

Usage: python tools/known_files.py GAME            # check
       python tools/known_files.py GAME --write    # make the list again, from a copy that works

The list, known_files.txt, has nothing from the game, not even the names of its files: each line has the
start of the SHA-256 of a path and the start of the SHA-256 of what the file contains.
"""
import argparse
import hashlib
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

LIST = Path(__file__).with_name("known_files.txt")


def path_key(name):
    return hashlib.sha256(name.encode()).hexdigest()[:16]


def content_key(file):
    digest = hashlib.sha256()
    with open(file, "rb") as stream:
        while block := stream.read(1 << 20):
            digest.update(block)
    return digest.hexdigest()[:32]


def hashes(files, jobs=4):
    """{name: (hash of the name, hash of the contents)}, None instead of the second if it cannot be read"""
    def read(file):
        try:
            return content_key(file)
        except OSError:
            return None
    with ThreadPoolExecutor(jobs) as pool:
        return {name: (path_key(name), content) for name, content in zip(files, pool.map(read, files.values()))}


def load(path=LIST):
    return dict(line.split() for line in path.read_text(encoding="ascii").splitlines())


def save(files, path=LIST):
    lines = sorted(" ".join(keys) for keys in hashes(files).values())
    path.write_text("\n".join(lines) + "\n", encoding="ascii", newline="\n")


def compare(files, known, jobs=4):
    """(names of the files that are different or cannot be read, how many are missing, names of those
    that are not in the list)"""
    found = hashes({name: file for name, file in files.items() if path_key(name) in known}, jobs)
    damaged = sorted(name for name, (key, content) in found.items() if known[key] != content)
    return damaged, len(known) - len(found), sorted(files.keys() - found.keys())


def game_files(folder):
    """{path: file} of an extracted game, with the paths of the list."""
    romfs = folder / "romfs"
    return {"exefs/main": folder / "exefs/main"} | {
        "romfs/" + f.relative_to(romfs).as_posix(): f for f in sorted(romfs.rglob("*")) if f.is_file()}


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("game", type=Path, help="folder with exefs and romfs")
    ap.add_argument("--write", action="store_true")
    args = ap.parse_args()
    files = game_files(args.game)
    if args.write:
        save(files)
    damaged, missing, unknown = compare(files, load())
    for name in unknown:
        print(f"not of the game: {name}")
    if damaged or missing:
        sys.exit(f"error: {missing} files are missing, and these are damaged or changed: " + (", ".join(damaged) or "none"))
    print("every file is right")


if __name__ == "__main__":
    main()
