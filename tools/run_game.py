"""Runs the recompiled game on a device over adb, without an app, and saves what it draws.

Usage: python tools/run_game.py --serial DEVICE [--push-rom] [--push-textures] [--push-wide] [--seconds N] [--runs N] [-- LOADER OPTIONS]

It needs build/runtime/game, which tests/runtime/run.py leaves built. --push-rom copies the game
data (3.9 GB), only needed once per device. --push-textures replaces its textures with the ones
converted by tools/assets/textures.mjs, for devices without BC7. --push-wide adds the interface for a
wide screen, from tools/assets/wide.py. The log goes to build/game.log and the last frame
to build/frame.png.
"""
import argparse
import re
import struct
import subprocess
import sys
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
REMOTE = "/data/local/tmp/plutoandroid"
PROBLEMS = re.compile(r"^(FAILED|CRASH|UNIMPLEMENTED |INVALID USE|UNCAUGHT|std::terminate)")


def png(ppm):
    header, pixels = ppm.split(b"\n", 1)
    width, height = map(int, header.split()[1:3])
    rows = b"".join(b"\0" + pixels[y * width * 3:(y + 1) * width * 3] for y in range(height))

    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))

    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">2I5B", width, height, 8, 2, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b""))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--serial", required=True, help="device, as adb devices shows it")
    ap.add_argument("--rom", type=Path, default=ROOT / "game/romfs")
    ap.add_argument("--push-rom", action="store_true")
    ap.add_argument("--push-textures", action="store_true")
    ap.add_argument("--push-wide", type=Path, metavar="FOLDER", help="for example generated/wide2400")
    ap.add_argument("--textures", type=Path, default=ROOT / "build/textures")
    ap.add_argument("--seconds", type=int, default=45,
                    help="the game is stopped after this long; on the emulator it takes about 30 to draw")
    ap.add_argument("--runs", type=int, default=1)
    ap.add_argument("options", nargs="*", help="more options for the loader, after --")
    args = ap.parse_args()

    def adb(*command, **kwargs):
        return subprocess.run(["adb", "-s", args.serial, *map(str, command)], capture_output=True, **kwargs)

    built = [ROOT / "build/runtime/game" / name for name in ("loader", "libruntime.so", "libgame.so")]
    adb("shell", f"mkdir -p {REMOTE}/rom {REMOTE}/data", check=True)
    if args.push_rom:
        for entry in sorted(args.rom.iterdir()):
            adb("push", entry, f"{REMOTE}/rom/", check=True)
        adb("shell", f"rm -f {REMOTE}/rom/textures.astc {REMOTE}/rom/incomplete", check=True)
    if args.push_textures:
        # The marker goes last: it tells the runtime that all of them are converted.
        if not (args.textures / "textures.astc").exists():
            sys.exit("error: the converted textures are missing or incomplete")
        adb("push", args.textures / "Content", f"{REMOTE}/rom/", check=True)
        adb("push", args.textures / "textures.astc", f"{REMOTE}/rom/", check=True)
    if args.push_wide:
        # Next to the originals, which stay as they are. The name says for which width it is.
        if not re.fullmatch(r"wide\d+", args.push_wide.name) or not (args.push_wide / "Content").is_dir():
            sys.exit("error: --push-wide needs a folder wideNNNN written by tools/assets/wide.py")
        adb("shell", f"rm -rf {REMOTE}/rom/{args.push_wide.name}", check=True)
        adb("push", args.push_wide, f"{REMOTE}/rom/", check=True)
    adb("push", *built, f"{REMOTE}/", check=True)
    # Without sync, a crash of the emulator leaves these files empty.
    adb("shell", f"chmod +x {REMOTE}/loader; sync", check=True)

    failed = False
    for run in range(args.runs):
        adb("shell", f"rm -f {REMOTE}/frame.ppm")
        command = (f"cd {REMOTE} && timeout -s KILL {args.seconds} ./loader ./libgame.so --rom rom --data data "
                   f"--window game --controls data --capture frame.ppm {' '.join(args.options)} --start --call nnMain 2>&1")
        try:
            done = adb("shell", command, timeout=args.seconds + 20)
            code, log = done.returncode, done.stdout
        except subprocess.TimeoutExpired as stuck:
            code, log = "no answer", stuck.stdout or b""
        (ROOT / "build/game.log").write_bytes(log)
        lines = log.decode(errors="replace").splitlines()
        frames = [line for line in lines if line.endswith("frames shown")]
        # 137: it was still running when its time ended.
        good = code == 137 and bool(frames) and not any(PROBLEMS.match(line) for line in lines)
        failed |= not good
        print(f"run {run + 1}: {'ok' if good else 'FAILED'}, exit {code}, {frames[-1] if frames else 'no frames'}")
        if not good:
            print("\n".join(lines[-15:]))
            break
        frame = adb("exec-out", f"cat {REMOTE}/frame.ppm").stdout
        (ROOT / "build/frame.png").write_bytes(png(frame))
    sys.exit(failed)


if __name__ == "__main__":
    main()
