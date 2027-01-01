"""Makes the app, which has nothing from the game: it asks for it on the phone, and converts it there.

Usage: python port.py [--install [DEVICE]] [--keystore FILE --password-file FILE]

It leaves output/PlutoAndroid-vVERSION-android-arm64.apk. The player gives the app a folder with their own copy of the game, already
extracted. It downloads nothing: if a program is missing, it says which one.
"""
import argparse
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent
sys.path.insert(0, str(ROOT / "tools"))
import build_apk  # noqa: E402
import native  # noqa: E402
from toolchain import ASTCENC, Toolchain, find_astcenc_source  # noqa: E402


class PortError(Exception):
    pass


class Phone:
    def __init__(self, adb, serial):
        self.adb = adb
        if not serial:
            lines = subprocess.run([adb, "devices"], capture_output=True, text=True).stdout.splitlines()[1:]
            found = [line.split()[0] for line in lines if line.endswith("\tdevice")]
            if len(found) != 1:
                raise PortError(f"--install needs one phone with USB debugging, and there are {len(found)}: "
                                + (", ".join(found) or "connect it and accept the message on its screen"))
            serial = found[0]
        self.serial = serial
        if "arm64-v8a" not in self.shell("getprop ro.product.cpu.abilist64"):
            raise PortError(f"{serial}: it is not connected, or its processor is not arm64")
        if int(self.shell("getprop ro.build.version.sdk")) < 29:
            raise PortError(f"{serial}: it needs Android 10 or later")

    def run(self, *command):
        done = subprocess.run([self.adb, "-s", self.serial, *map(str, command)], capture_output=True)
        if done.returncode:
            raise PortError(f"adb {command[0]}: " + (done.stderr or done.stdout).decode("utf-8", "replace").strip()[-600:])
        return done.stdout.decode("utf-8", "replace")

    def shell(self, command):
        try:
            return self.run("shell", command).strip()
        except PortError:
            return ""


def port(args):
    tools, source = Toolchain(), find_astcenc_source(args.astcenc_source)
    missing = tools.missing(phone=args.install is not None)
    if not source:
        missing.append(f"the source of astcenc {ASTCENC}, extracted in build/astcenc-src or with --astcenc-source: "
                       "https://github.com/ARM-software/astc-encoder")
    if missing:
        raise PortError("these programs are missing:\n  " + "\n  ".join(missing))
    for text in tools.untested():
        print(f"  not tested with {text}")
    phone = Phone(tools.adb, args.install) if args.install is not None else None
    args.work.mkdir(parents=True, exist_ok=True)
    print("Building the app", flush=True)
    runtime, converter = args.work / "native-setup", args.work / "convert"
    native.build_runtime(tools.ndk, tools.cmake, ROOT / "runtime/imports.txt", runtime, jobs=args.jobs)
    native.build_converter(tools.ndk, tools.cmake, source, converter, args.jobs)
    apk = args.output / f"PlutoAndroid-v{build_apk.version()}-android-arm64.apk"
    key, password = args.keystore, f"file:{args.password_file}"
    if not key:
        key, password = build_apk.debug_key(tools, args.work / "debug.keystore"), "pass:android"
    build_apk.pack(tools, runtime, converter, source, apk, key, password=password)
    if phone:
        phone.run("install", "-r", apk)
        print(f"Installed on {phone.serial}. Open it there: it asks for the folder with the extracted game.")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--install", nargs="?", const="", metavar="DEVICE", help="the only one connected, if it is not said")
    ap.add_argument("--astcenc-source", type=Path, metavar="FOLDER", help="if it is not in build/astcenc-src")
    ap.add_argument("--output", type=Path, default=ROOT / "output")
    ap.add_argument("--work", type=Path, default=ROOT / "build/port", help="what is kept for the next time")
    ap.add_argument("--jobs", type=int, default=4)
    ap.add_argument("--keystore", type=Path, help="to sign a release; without it, the debug key of this PC")
    ap.add_argument("--password-file", type=Path, help="with the password of that key")
    args = ap.parse_args()
    if bool(args.keystore) != bool(args.password_file):
        ap.error("--keystore and --password-file go together")
    try:
        port(args)
    except (PortError, OSError) as error:
        sys.exit(f"error: {error}")
    except subprocess.CalledProcessError as error:
        sys.exit(f"error: {Path(error.cmd[0]).name} failed (code {error.returncode})")


if __name__ == "__main__":
    main()
