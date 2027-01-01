"""Builds the native part, with the NDK: the runtime, the loader, the recompiled NSO and the converter of textures."""
import os
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools" / "recomp"))
import recomp  # noqa: E402

EXE = ".exe" if os.name == "nt" else ""


def run_cmake(ndk, cmake, source, out, jobs, *options):
    # The output is only shown on failure: several builds may run at once.
    for command in (
            [cmake / f"bin/cmake{EXE}", "-Wno-deprecated", "-S", source, "-B", out, "-G", "Ninja",
             f"-DCMAKE_MAKE_PROGRAM={(cmake / f'bin/ninja{EXE}').as_posix()}",
             f"-DCMAKE_TOOLCHAIN_FILE={(ndk / 'build/cmake/android.toolchain.cmake').as_posix()}",
             "-DANDROID_ABI=arm64-v8a", "-DANDROID_PLATFORM=android-29", "-DANDROID_STL=c++_static",
             "-DANDROID_SUPPORT_FLEXIBLE_PAGE_SIZES=ON", *options],
            [cmake / f"bin/cmake{EXE}", "--build", out, "--parallel", str(jobs)]):
        done = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        if done.returncode:
            raise SystemExit(f"{out.name}: does not build\n" + done.stdout.decode("utf-8", "replace"))


def build_runtime(ndk, cmake, imports, out, extra="", jobs=4):
    """`imports` is the NSO that will use it, or runtime/imports.txt."""
    run_cmake(ndk, cmake, ROOT / "runtime", out, jobs, "-DCMAKE_BUILD_TYPE=RelWithDebInfo",
              f"-DPython3_EXECUTABLE={Path(sys.executable).as_posix()}",
              f"-DRECOMP_NSO={imports.resolve().as_posix()}", f"-DRECOMP_EXTRA_SOURCES={extra}")


def build_converter(ndk, cmake, astcenc, out, jobs=4):
    """`astcenc` is the folder with its source. It leaves `out`/libconvert.so."""
    run_cmake(ndk, cmake, ROOT / "android/convert", out, jobs, "-DCMAKE_BUILD_TYPE=Release",
              f"-DASTCENC={astcenc.resolve().as_posix()}")


def build(ndk, cmake, nso_path, out, name, extra="", width=1920, jobs=4):
    """Builds the runtime with the stubs of that NSO, recompiles the NSO to `out`/lib`name`.so and
    returns it parsed. `cmake` is the folder of a CMake of the SDK, which brings Ninja."""
    nso = recomp.Nso(nso_path.read_bytes())
    elf = recomp.recompile(nso, f"lib{name}.so", width=width)[0]
    build_runtime(ndk, cmake, nso_path, out, extra, jobs)
    (out / f"lib{name}.so").write_bytes(elf)
    return nso
