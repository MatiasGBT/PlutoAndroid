"""Builds the synthetic program, recompiles it and runs it over adb.

Usage: python run.py [--serial DEVICE] [--ndk FOLDER] [--build-only]
"""
import argparse
import os
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path[:0] = [str(HERE), str(ROOT / "tools" / "recomp")]
import recomp  # noqa: E402
from elf2nso import convert  # noqa: E402

REMOTE = "/data/local/tmp/plutoandroid_recomp"


def find_clang(ndk):
    return str(next((ndk / "toolchains/llvm/prebuilt").glob("*/bin")) / "clang++")


def build_guest(clang, out):
    """Builds the synthetic program and leaves it as guest.nso."""
    # It is not an Android one: it can use x18 and has its own TLS.
    subprocess.run(
        [clang, "--target=aarch64-linux-gnu", "-O2", "-Wall", "-Werror", "-fPIC", "-shared",
         "-nostdlib", "-fexceptions", "-fuse-ld=lld", "-fvisibility=hidden",
         f"-Wl,-T,{HERE / 'guest.ld'}", "-Wl,-z,norelro,-z,now,--eh-frame-hdr,--build-id=none",
         str(HERE / "guest.cpp"), "-o", str(out / "guest.elf")], check=True)
    raw = convert((out / "guest.elf").read_bytes(), lambda n: n in ("host_value", "host_table") or n.startswith(("_ZTI", "_ZTV")))
    (out / "guest.nso").write_bytes(raw)
    return raw


def build(ndk, out):
    clang = find_clang(ndk)
    out.mkdir(parents=True, exist_ok=True)
    android = [clang, "--target=aarch64-linux-android29", "-O2", "-Wall", "-Werror",
               "-I", str(ROOT / "runtime"), "-static-libstdc++"]
    raw = build_guest(clang, out)
    subprocess.run(
        [*android, "-fPIC", "-shared", "-Wl,-soname,libruntime.so",
         f"-Wl,-T,{ROOT / 'runtime' / 'cxx_aliases.ld'}", str(HERE / "host.cpp"),
         str(ROOT / "runtime" / "recomp_abi.S"), "-o", str(out / "libruntime.so")], check=True)
    subprocess.run([*android, str(HERE / "runner.cpp"), "-L", str(out), "-lruntime",
                    "-Wl,-rpath,$ORIGIN", "-o", str(out / "runner")], check=True)
    elf, stats = recomp.recompile(recomp.Nso(raw), "libguest.so")
    (out / "libguest.so").write_bytes(elf)
    print(f"{len(stats['functions'])} functions, data {stats['data_imports']}, "
          f"{stats['tls_sites']} TLS accesses")
    return [out / n for n in ("runner", "libruntime.so", "libguest.so")]


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--serial")
    ap.add_argument("--build-only", action="store_true")
    sdk = Path(os.environ.get("LOCALAPPDATA", "")) / "Android/Sdk/ndk/27.3.13750724"
    ap.add_argument("--ndk", type=Path, default=sdk)
    args = ap.parse_args()
    files = build(args.ndk, ROOT / "build" / "recomp_test")
    if args.build_only:
        return 0
    adb = ["adb"] + (["-s", args.serial] if args.serial else [])
    subprocess.run([*adb, "shell", f"mkdir -p {REMOTE}"], check=True)
    subprocess.run([*adb, "push", *map(str, files), REMOTE], check=True,
                   stdout=subprocess.DEVNULL)
    return subprocess.run(
        [*adb, "shell", f"cd {REMOTE} && chmod +x runner && "
         "timeout 30 ./runner ./libguest.so"]).returncode


if __name__ == "__main__":
    sys.exit(main())
