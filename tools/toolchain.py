"""Finds the programs the port needs, which it never downloads."""
import os
import re
import shutil
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
EXE = ".exe" if os.name == "nt" else ""
# The versions it was tested with. Another one is accepted, and said.
ASTCENC = "5.7.1"  # the result of the phone and that of the PC are compared
NDK, CMAKE, BUILD_TOOLS, PLATFORM = "27.3.13750724", "4.4.5", "34.0.0", "android-34"


def sdk_folder():
    places = [os.environ.get("ANDROID_HOME"), os.environ.get("ANDROID_SDK_ROOT"),
              os.environ.get("LOCALAPPDATA") and Path(os.environ["LOCALAPPDATA"]) / "Android/Sdk",
              Path.home() / "Android/Sdk", Path.home() / "Library/Android/sdk"]
    return next((Path(p) for p in places if p and Path(p).is_dir()), None)


def pick(folder, wanted, file):
    """The folder `wanted` in `folder`, or the newest one, among those that have `file`."""
    if not folder.is_dir():
        return None
    found = [f for f in folder.iterdir() if (f / file).exists()]
    return next((f for f in found if f.name == wanted),
                max(found, key=lambda f: [int(n) for n in re.findall(r"\d+", f.name)], default=None))


def find_java():
    """The bin folder of a JDK: Java 8 is not enough, and a JRE has no compiler."""
    in_path = shutil.which("javac")
    places = [os.environ.get("JAVA_HOME") and Path(os.environ["JAVA_HOME"]) / "bin",
              Path("C:/Program Files/Android/Android Studio/jbr/bin"), Path("/opt/android-studio/jbr/bin"),
              Path("/Applications/Android Studio.app/Contents/jbr/Contents/Home/bin"), in_path and Path(in_path).parent]
    for place in places:
        if place and (place / f"javac{EXE}").exists():
            done = subprocess.run([place / f"javac{EXE}", "-version"], capture_output=True, text=True)
            version = re.search(r"javac (\d+)", done.stdout + done.stderr)
            if version and int(version[1]) >= 11:
                return place
    return None


def runs(program):
    try:  # the AVX2 one does not on every computer
        return subprocess.run([program, "-version"], capture_output=True).returncode == 0
    except OSError:
        return False


def find_astcenc():
    names = [shutil.which(n) for n in ("astcenc", "astcenc-avx2", "astcenc-sse4.1", "astcenc-sse2", "astcenc-neon")]
    local = sorted((ROOT / "build/astcenc").rglob(f"astcenc*{EXE}"))
    return next((Path(p) for p in [*filter(None, names), *local] if Path(p).is_file() and runs(p)), None)


def find_astcenc_source(given=None):
    """The folder of its source, to build it into the app."""
    places = [given] if given else sorted((ROOT / "build/astcenc-src").glob("*"))
    return next((Path(p) for p in places if (Path(p) / "Source/astcenc.h").is_file()), None)


def find_node():
    node = shutil.which("node")
    if not node:
        return None
    version = subprocess.run([node, "--version"], capture_output=True, text=True).stdout
    return node if [int(n) for n in re.findall(r"\d+", version)] >= [20, 11] else None


class Toolchain:
    def __init__(self):
        self.sdk = sdk_folder()
        sdk = self.sdk or Path("no-sdk")
        self.ndk = pick(sdk / "ndk", NDK, "build/cmake/android.toolchain.cmake")
        self.cmake = pick(sdk / "cmake", CMAKE, f"bin/ninja{EXE}")
        self.build_tools = pick(sdk / "build-tools", BUILD_TOOLS, "lib/apksigner.jar")
        self.platform = pick(sdk / "platforms", PLATFORM, "android.jar")
        self.java = find_java()
        # Only for the tests, which compare the converter of the phone with that of the PC.
        self.node = find_node()
        self.astcenc = find_astcenc()
        adb = sdk / f"platform-tools/adb{EXE}"
        self.adb = adb if adb.exists() else shutil.which("adb")

    def missing(self, phone=False):
        """What has to be installed, and from where."""
        needs = [(self.sdk, "Android SDK: https://developer.android.com/studio"),
                 (self.ndk, f"Android NDK: sdkmanager \"ndk;{NDK}\""),
                 (self.cmake, f"CMake of the SDK: sdkmanager \"cmake;{CMAKE}\""),
                 (self.build_tools, f"build-tools: sdkmanager \"build-tools;{BUILD_TOOLS}\""),
                 (self.platform, f"platform: sdkmanager \"platforms;{PLATFORM}\""),
                 (self.java, "a JDK, 11 or later (Android Studio brings one), in JAVA_HOME")]
        if phone:
            needs += [(self.adb, "adb: sdkmanager \"platform-tools\"")]
        return [text for found, text in needs if not found]

    def untested(self):
        return [f"{name} {folder.name} (tested with {wanted})" for name, folder, wanted in
                (("NDK", self.ndk, NDK), ("CMake", self.cmake, CMAKE), ("build-tools", self.build_tools, BUILD_TOOLS),
                 ("platform", self.platform, PLATFORM)) if folder and folder.name != wanted]
