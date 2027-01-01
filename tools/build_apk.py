"""Packs the app with the SDK tools, without Gradle.

Usage: python tools/build_apk.py [--install DEVICE]

port.py does this and everything before it; this one alone is for working on the port. It needs
build/runtime/game, which tests/runtime/run.py --build-only leaves built. The result is build/pluto.apk.
It has nothing from the game: the app asks for it, and converts it on the phone.
"""
import argparse
import re
import shutil
import subprocess
import sys
import tempfile
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import native as native_build  # noqa: E402
from toolchain import EXE, Toolchain, find_astcenc_source  # noqa: E402

LIBRARIES = "libapp.so", "libruntime.so"
ICON = ROOT / "android/icon.xml"


def debug_key(tools, own):
    """The key of the debug builds of Android on this computer, or one made in `own` if there is none.
    An app can only be updated with the key it was installed with."""
    usual = Path.home() / ".android/debug.keystore"
    if usual.exists() or own.exists():
        return usual if usual.exists() else own
    own.parent.mkdir(parents=True, exist_ok=True)
    subprocess.run([tools.java / f"keytool{EXE}", "-genkeypair", "-keystore", own, "-storepass", "android", "-keypass",
                    "android", "-alias", "androiddebugkey", "-keyalg", "RSA", "-keysize", "2048", "-validity", "10000",
                    "-dname", "CN=Android Debug,O=Android,C=US"], check=True, capture_output=True)
    return own


def manifest(test=False, debug=False):
    text = (ROOT / "android/AndroidManifest.xml").read_text(encoding="utf-8")
    if not debug:
        text = text.replace('android:debuggable="true" ', "")
    if test:
        text = text.replace("<activity ", '<activity android:showWhenLocked="true" android:turnScreenOn="true" ')
        # aapt2 does not rename these, and two apps with the same ones cannot be installed together.
        text = text.replace('authorities="io.github.matiasgbt.plutoandroid.', 'authorities="io.github.matiasgbt.plutoandroid.test.')
    return text


def version():
    return re.search(r'android:versionName="([^"]+)"', manifest())[1]


def pack(tools, native, converter, astcenc, out, keystore, test=False, password="pass:android", debug=False):
    """Writes the APK `out`, with the libraries in the folder `native` and that of the folder `converter`.
    `astcenc` is the folder of its source. Nothing from the game goes in. `password` is
    how apksigner gets it: pass:TEXT or file:PATH. Without `debug`, it has no debugging data, which has the
    folders of this PC in it, and cannot be debugged."""
    java, aapt = tools.java / f"java{EXE}", tools.build_tools / f"aapt2{EXE}"
    platform = tools.platform / "android.jar"
    renamed = ["--rename-manifest-package", "io.github.matiasgbt.plutoandroid.test"] if test else []
    out.parent.mkdir(parents=True, exist_ok=True)
    raw = out.with_suffix(".unsigned.apk")
    with tempfile.TemporaryDirectory() as folder:
        # Android takes the name and the kind of a resource from its path.
        res = Path(folder) / "res"
        shutil.copytree(ROOT / "android/res", res)
        (res / "drawable").mkdir()
        shutil.copyfile(ICON, res / "drawable/icon_picture.xml")
        if test:
            shortcuts = res / "xml/shortcuts.xml"
            shortcuts.write_text(shortcuts.read_text(encoding="utf-8").replace(
                'targetPackage="io.github.matiasgbt.plutoandroid"', 'targetPackage="io.github.matiasgbt.plutoandroid.test"'), encoding="utf-8")
        resources = Path(folder) / "resources.zip"
        subprocess.run([aapt, "compile", "--dir", res, "-o", resources], check=True)
        (Path(folder) / "AndroidManifest.xml").write_text(manifest(test, debug), encoding="utf-8")
        subprocess.run([aapt, "link", "-I", platform, "--manifest",
                        Path(folder) / "AndroidManifest.xml", "-o", raw, *renamed, resources], check=True)
        classes = Path(folder) / "classes"
        subprocess.run([tools.java / f"javac{EXE}", "-encoding", "UTF-8", "-nowarn", "-source", "11", "-target", "11",
                        "-Xlint:-options", "-classpath", platform, "-d", classes, *(ROOT / "android/java").rglob("*.java")],
                       check=True)
        subprocess.run([java, "-cp", tools.build_tools / "lib/d8.jar", "com.android.tools.r8.D8", "--release",
                        "--min-api", "29", "--lib", platform, "--output", folder, *classes.rglob("*.class")], check=True)
        with zipfile.ZipFile(raw, "a", zipfile.ZIP_DEFLATED) as apk:
            apk.write(Path(folder) / "classes.dex", "classes.dex")
            apk.write(ROOT / "tools/known_files.txt", "assets/known_files.txt")
            apk.write(ROOT / "tools/assets/hud.lua", "assets/hud.lua")
            apk.write(astcenc / "LICENSE.txt", "assets/licenses/astcenc.txt")
            apk.write(ROOT / "android/licenses/GPL-3.0.txt", "assets/licenses/RecompSaveDoor.txt")
    libraries = [native / name for name in LIBRARIES] + [converter / "libconvert.so"]
    with tempfile.TemporaryDirectory() as folder:
        if not debug:
            strip = next((tools.ndk / "toolchains/llvm/prebuilt").glob(f"*/bin/llvm-strip{EXE}"))
            for i, library in enumerate(libraries):
                libraries[i] = Path(folder) / library.name
                subprocess.run([strip, "--strip-all", library, "-o", libraries[i]], check=True)
        # Uncompressed: Android maps them straight from the APK.
        with zipfile.ZipFile(raw, "a", zipfile.ZIP_STORED) as apk:
            for library in libraries:
                apk.write(library, f"lib/arm64-v8a/{library.name}")
    subprocess.run([tools.build_tools / f"zipalign{EXE}", "-f", "-p", "4", raw, out], check=True)
    raw.unlink()
    subprocess.run([java, "-jar", tools.build_tools / "lib/apksigner.jar", "sign", "--ks", keystore,
                    "--ks-pass", password, out], check=True)
    print(f"{out}: {out.stat().st_size / 2**20:.0f} MiB")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--keystore", type=Path, help="with the standard password of the debug keys")
    ap.add_argument("--test", action="store_true",
                    help="another app, io.github.matiasgbt.plutoandroid.test, with saves of its own, that also runs over the lock screen; "
                         "goes to build/pluto-test.apk")
    ap.add_argument("--install", metavar="DEVICE")
    args = ap.parse_args()
    tools = Toolchain()
    if missing := tools.missing(phone=bool(args.install)):
        ap.error("missing:\n  " + "\n  ".join(missing))
    out = ROOT / ("build/pluto-test.apk" if args.test else "build/pluto.apk")
    source, converter = find_astcenc_source(), ROOT / "build/convert"
    if not source:
        ap.error("the source of astcenc is missing, in build/astcenc-src")
    native_build.build_converter(tools.ndk, tools.cmake, source, converter)
    pack(tools, ROOT / "build/runtime/game", converter, source, out,
         args.keystore or debug_key(tools, ROOT / "build/debug.keystore"), args.test, debug=True)
    if args.install:
        subprocess.run([tools.adb, "-s", args.install, "install", "-r", out], check=True)


if __name__ == "__main__":
    main()
