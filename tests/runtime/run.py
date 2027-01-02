"""Builds the runtime and tests it over adb: loader, stubs, crashes and the C++ library.

Usage: python run.py [--serial DEVICE] [--ndk FOLDER] [--cmake FOLDER] [--build-only]

It uses the synthetic program of tests/recomp and, if it is there, also game/exefs/main.
Of the game, it runs the startup: nninitStartup and the constructors.
"""
import argparse
import os
import re
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path[:0] = [str(ROOT / "tests" / "recomp"), str(ROOT / "tools" / "recomp"), str(ROOT / "tools")]
import native  # noqa: E402
import recomp  # noqa: E402
from elf2nso import convert  # noqa: E402
from run import build_guest, find_clang  # noqa: E402

REMOTE = "/data/local/tmp/plutoandroid_runtime"


# Masks of ctype inlined in main (see runtime/src/cxx_locale.cpp).
CTYPE = {"_ISupper": 0x100, "_ISlower": 0x200, "_ISalpha": 0x400, "_ISdigit": 0x800,
         "_ISxdigit": 0x1000, "_ISspace": 0x2000, "_ISprint": 0x4000, "_ISblank": 1,
         "_IScntrl": 2, "_ISpunct": 4}


def game_like_headers(clang, out):
    """Headers of the installed NDK, adjusted to generate code like that of main:
    namespace std::__1 and a 16-bit ctype."""
    system = Path(clang).parents[1] / "sysroot/usr/include/c++/v1"
    out.mkdir(parents=True, exist_ok=True)
    for name, changes in {
        "__config_site": [("_LIBCPP_ABI_NAMESPACE __ndk1", "_LIBCPP_ABI_NAMESPACE __1")],
        "__locale": [("#if defined(_LIBCPP_PROVIDES_DEFAULT_RUNE_TABLE)\n  typedef", "#if 0\n  typedef"),
                     ("#elif defined(__GLIBC__)\n  typedef", "#elif 1\n  typedef"),
                     ("static_cast<mask>(_ISbit(15))", "0x80")],
    }.items():
        text = (system / name).read_text(encoding="utf-8")
        for old, new in changes:
            if text.count(old) != 1:
                raise SystemExit(f"{name}: this version of the NDK does not have what was expected: {old!r}")
            text = text.replace(old, new)
        (out / name).write_text(text, encoding="utf-8", newline="\n")
    return ["-nostdinc++", "-isystem", str(out), "-isystem", str(system)]


def build_cxx_guest(clang, out, name):
    """Builds a synthetic C++ program with a library like the one of main."""
    headers = game_like_headers(clang, out / f"{name}_include")
    subprocess.run(
        [clang, "--target=aarch64-linux-android29", "-std=c++20", "-O2", "-Wall", "-Werror",
         "-fPIC", "-shared", "-nostdlib", "-fno-builtin", "-fno-stack-protector",
         "-mno-outline-atomics",
         "-fvisibility=hidden", *headers, *(f"-D{k}={v}" for k, v in CTYPE.items()),
         f"-Wl,-T,{ROOT / 'tests/recomp/guest.ld'}",
         "-Wl,-z,norelro,-z,now,--eh-frame-hdr,--build-id=none,--hash-style=sysv",
         "-Wl,-init,start_module",  # DT_INIT, only in the program that defines it
         str(HERE / f"{name}.cpp"), "-o", str(out / f"{name}.elf")], check=True)
    raw = convert((out / f"{name}.elf").read_bytes(),
                  lambda n: n.startswith(("_ZTI", "_ZTV")) or n.endswith("2idE")
                  or n in ("stdin", "stdout", "stderr")
                  or n.endswith("SampleIntervalE"))
    path = out / f"{name}.nso"
    path.write_bytes(raw)
    return path


def build(args, name, nso_path, extra="", width=1920):
    out = ROOT / "build" / "runtime" / name
    nso = native.build(args.ndk, args.cmake, nso_path, out, name, extra, width)
    return nso, [out / "loader", out / "touch_test", out / "libruntime.so", out / f"lib{name}.so"]


def weak_words(nso):
    """Words of main that point to an undefined weak symbol."""
    return [off for off, _, sym, _ in nso.relocations
            if sym and not nso.symbols[sym]["defined"] and nso.symbols[sym]["bind"] == 2]


def guest_cases(nso):
    symbols = {s["name"]: s for s in nso.symbols}

    def inside(name):
        s = symbols[name]
        return lambda text: any(
            s["value"] <= int(m, 16) <= s["value"] + s["size"]
            for m in re.findall(r"(?:pc|from) main\+0x([0-9a-f]+) \(text\)", text))

    return [
        ("an implemented import replaces its stub", ["--list", "--call-import", "scale"], True,
         ["loaded: 20 imports", "PASSED"],
         lambda text: not re.search(r"^  (scale|host_table)$", text, re.M)),
        ("stub called by the program", ["--call", "guest_main"], False,
         ["UNIMPLEMENTED IMPORT: add_numbers"], inside("guest_main")),
        ("crash inside the program", ["--call", "guest_crash"], False,
         ["CRASH: Segmentation fault", "x18 0000000000001234"], inside("guest_crash")),
        ("data import", ["--call", "guest_data"], False,
         ["UNIMPLEMENTED DATA IMPORT: host_value"], inside("guest_data")),
    ]


def missing_function(adb, name, nso):
    """A function import that is still not implemented, or None if there are none left."""
    text = shell(adb, name, ["--list"]).stdout
    functions = {s["name"] for s in nso.symbols if not s["defined"] and s["type"] == 2}
    return next((n for n in re.findall(r"^  (\S+)$", text, re.M) if n in functions), None)


# abort_* functions of the synthetic programs, with what they have to report.
ABORTS = {
    "abort_result": ["THE GAME ABORTS: value 7 text 2.5\n", "condition cond, function func, file.cpp:12",
                     "module 123, description 45"],
    "abort_format": ["THE GAME ABORTS: number 42\n"],
    "abort_plain": ["THE GAME ABORTS: -\n", "condition cond, function func, file.cpp:12"],
    "abort_relock": ["INVALID USE: the thread already has mutex"],
    "abort_assert": ["GAME ASSERTION: a == b", "file.c:34, function func"],
    "abort_call": ["the game calls abort"],
    "abort_uncaught": ["UNCAUGHT EXCEPTION: GameError: from the game\n"],
    "abort_uncaught_thread": ["UNCAUGHT EXCEPTION: GameError: from the game\n"],
    "abort_noexcept": ["UNCAUGHT EXCEPTION: std::length_error: game length\n"],
    "abort_terminate": ["std::terminate without an active exception\n"],
    "abort_closed_file": ["fs: GetFileSize on a file that is not open"],
    "abort_tls_template": ["TLS template: 0 bytes of data, 0x5000 in total"],
    "abort_unknown_user": ["OpenUser on an unknown user"],
    "abort_no_audio_input": ["StartAudioIn, and there is no audio input"],
    "abort_closed_audio": ["StartAudioOut on an output that is not open"],
    "abort_no_window": ["recomp_set_window was not called"],
    "abort_thread": ["CRASH: Segmentation fault", "pc main+0x"],
}


# Loader actions each synthetic program needs before its tests, and the tests that go without.
SETUP = {"start_guest": ["--start"], "vk_guest": ["--window", "640x360", "--rom", "astc"],
         "services_guest": ["--language", "es-419"]}
NO_SETUP = {"abort_no_window"}


def cxx_cases(nso, setup=lambda name: []):
    """One test per function: check_* returns 0 if all is well, and abort_* aborts.
    `setup` gives the loader actions that go before each one."""
    names = [s["name"] for s in nso.symbols if s["defined"]]
    return ([(n, [*setup(n), "--call", n], True, [f"{n} = 0\n", "PASSED"], None)
             for n in names if n.startswith("check_")]
            + [(n, [*setup(n), "--call", n], False, [*ABORTS[n], " main+0x"], None) for n in names if n.startswith("abort_")])


def game_cases(nso):
    """The startup of the real game: the first code of main that runs."""
    count = nso.dynamic[recomp.DT_INIT_ARRAYSZ] // 8
    return [("startup and constructors", ["--start"], True,
             [f"start: {count} constructors\n", "TLS template: 0 bytes of data, 0x439 in total\n",
              "start: constructors done\n", "PASSED"], None)]


ROM_FILES = {"a.txt": "hill", "b.txt": "seconds", "sub/inner.txt": "inside",
             # Of our own, with what fs.cpp looks for in the pause menu.
             "sub/Game/GUI/Platform/NX/PauseScreen.sjson":
                 "'{\\n    GiveUpButton =\\n    { AttachTo = \"DisplaySettingsButton\" OffsetY = 78 }\\n    Other = { OffsetY = 62 }\\n}'",
             "sub/Game/GUI/Platform/NX/Other.sjson": "'GiveUpButton OffsetY = 62'"}


def test_fs(adb, name, nso):
    """File tests: a small RomFS, and an empty data folder for each function."""
    def folders(function):
        return ["--rom", "rom", "--data", f"data/{function.split('_')[0]}"
                if function.startswith("restart_") else f"data/{function}"]

    functions = [s["name"] for s in nso.symbols if s["defined"]
                 and s["name"].startswith(("check_", "abort_"))]
    commands = [f"cd {REMOTE}/{name}", "rm -rf rom data", "mkdir -p rom/sub/Game/GUI/Platform/NX data/restart "
                + " ".join(f"data/{f}" for f in functions)]
    commands += [f"printf {text} > rom/{path}" for path, text in ROM_FILES.items()]
    subprocess.run([*adb, "shell", " && ".join(commands)], check=True)
    failures = run_cases(adb, name, cxx_cases(nso, folders))
    # In order and in separate processes: the second one sees what the first one left.
    for function in ("restart_first", "restart_second"):
        failures += run_cases(adb, name, [(function, [*folders(function), "--call", function], True,
                                           [f"{function} = 0\n", "PASSED"], None)])
    return failures


def common_cases(nso, stub):
    zero = [a for off in weak_words(nso) for a in ("--zero", hex(off))]
    assert zero, "no weak symbols to check"
    rodata = nso.segments["rodata"][0]
    call = [("call to a stub", ["--call-import", stub], False,
             [f"UNIMPLEMENTED IMPORT: {stub}\n"], None)] if stub else []
    return call + [
        ("load, and weak symbols at 0", zero, True, ["not implemented", "PASSED"], None),
        ("jump to a zone that is not executable", ["--jump", hex(rodata)], False,
         ["CRASH: Segmentation fault", f"pc main+{rodata:#x} (rodata)"], None),
    ]


def install(adb, name, files):
    folder = f"{REMOTE}/{name}"
    subprocess.run([*adb, "shell", f"mkdir -p {folder}"], check=True)
    subprocess.run([*adb, "push", "--sync", *map(str, files), folder], check=True,
                   stdout=subprocess.DEVNULL)
    subprocess.run([*adb, "shell", f"chmod +x {folder}/loader {folder}/touch_test; "
                    f"mkdir -p {folder}/astc; touch {folder}/astc/textures.astc"], check=True)


def shell(adb, name, arguments):
    done = subprocess.run(
        [*adb, "shell", f"cd {REMOTE}/{name} && timeout 60 ./loader ./lib{name}.so "
         + " ".join(arguments) + " 2>&1"],
        stdout=subprocess.PIPE, encoding="utf-8", errors="replace")
    done.stdout = done.stdout.replace("\r\n", "\n")
    return done


def test_touch(adb, name):
    """The touch controls of the app: a program of its own, without the game."""
    done = subprocess.run([*adb, "shell", f"cd {REMOTE}/{name} && ./touch_test 2>&1"],
                          stdout=subprocess.PIPE, encoding="utf-8", errors="replace")
    ok = done.returncode == 0 and "PASSED touch" in done.stdout
    print(f"{'ok    ' if ok else 'FAILED'} touch controls" + ("" if ok else f"\n{done.stdout}"), flush=True)
    return int(not ok)


def test_log(adb, name):
    """The log in a file: what a crash says, and that of the two runs before, but not of a third one."""
    subprocess.run([*adb, "shell", f"rm -rf {REMOTE}/{name}/log && mkdir {REMOTE}/{name}/log"], check=True)
    shell(adb, name, ["--log", "log", "--call", "guest_crash"])
    crashed = shell(adb, name, ["--log", "log", "--list", "; cat log/log.1.txt; echo; ls log"]).stdout
    for _ in range(2):
        last = shell(adb, name, ["--log", "log", "--list", "; ls log; cat log/*"]).stdout
    ok = (re.search(r"^ +\d+\.\d{3} log: started on \d{4}-", crashed, re.M)
          and re.search(r"^ +\d+\.\d{3} CRASH: Segmentation fault", crashed, re.M)
          and re.search(r"^ +\d+\.\d{3}   pc main\+0x", crashed, re.M)
          and "log.2.txt" not in crashed and "log.2.txt" in last and "CRASH" not in last)
    print(f"{'ok    ' if ok else 'FAILED'} {name}: log in a file" + ("" if ok else f"\n{crashed}\n---\n{last}"), flush=True)
    return int(not ok)


def run_cases(adb, name, cases):
    failures, report = 0, []
    with ThreadPoolExecutor(2) as pool:
        results = list(pool.map(lambda case: shell(adb, name, case[1]), cases))
    for (title, _, succeeds, expected, check), done in zip(cases, results):
        text = done.stdout
        ok = ((done.returncode == 0) == succeeds and all(e in text for e in expected)
              and (check is None or check(text)))
        report.append(f"{'ok    ' if ok else 'FAILED'} {name}: {title}")
        if not ok:
            failures += 1
            report.append(f"--- output, code {done.returncode}\n{text}---")
    print("\n".join(report), flush=True)
    return failures


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--serial")
    ap.add_argument("--build-only", action="store_true")
    ap.add_argument("--width", type=int, default=2400,
                    help="of the space the game draws in, for a height of 1080: 2400 is 20:9, 1920 is 16:9")
    sdk = Path(os.environ.get("LOCALAPPDATA", "")) / "Android/Sdk"
    ap.add_argument("--ndk", type=Path, default=sdk / "ndk/27.3.13750724")
    ap.add_argument("--cmake", type=Path, default=sdk / "cmake/4.4.5")
    args = ap.parse_args()

    out = ROOT / "build" / "runtime"
    out.mkdir(parents=True, exist_ok=True)
    clang = find_clang(args.ndk)

    def guest():
        build_guest(clang, out)
        return ("guest", *build(args, "guest", out / "guest.nso",
                                (HERE / "override.cpp").as_posix()))

    def cxx(name, extra=""):
        return (name, *build(args, name, build_cxx_guest(clang, out, name), extra))

    tasks = [guest, lambda: cxx("cxx_guest", (HERE / "cxx_host.cpp").as_posix()),
             lambda: cxx("regex_guest"),
             lambda: cxx("start_guest"),
             lambda: cxx("os_guest", (HERE / "os_host.cpp").as_posix()),
             lambda: cxx("fs_guest", (HERE / "fs_host.cpp").as_posix()),
             lambda: cxx("services_guest"),
             lambda: cxx("devices_guest", (HERE / "devices_host.cpp").as_posix()),
             lambda: cxx("vk_guest", (HERE / "vk_host.cpp").as_posix()),
             lambda: cxx("libc_guest")]
    main_nso = ROOT / "game" / "exefs" / "main"
    if main_nso.exists():
        tasks.append(lambda: ("game", *build(args, "game", main_nso, width=args.width)))
    else:
        print("no game/exefs/main: only the synthetic programs are tested")
    with ThreadPoolExecutor() as pool:
        jobs = [f.result() for f in [pool.submit(t) for t in tasks]]
    if args.build_only:
        return 0
    adb = ["adb"] + (["-s", args.serial] if args.serial else [])

    def test(job):
        name, nso, files = job
        install(adb, name, files)
        if name == "fs_guest":
            return test_fs(adb, name, nso)
        if name in ("guest", "game"):
            cases = common_cases(nso, missing_function(adb, name, nso))
            cases += guest_cases(nso) if name == "guest" else game_cases(nso)
        else:
            cases = cxx_cases(nso, lambda case: SETUP.get(name, []) if case not in NO_SETUP else [])
            assert cases, f"{name} exports no tests"
        extra = test_touch(adb, name) if name == "devices_guest" else test_log(adb, name) if name == "guest" else 0
        return extra + run_cases(adb, name, cases)

    with ThreadPoolExecutor() as pool:
        failures = sum(pool.map(test, jobs))
    print("FAILED" if failures else "PASSED")
    return bool(failures)


if __name__ == "__main__":
    sys.exit(main())
