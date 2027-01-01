# PlutoAndroid

An app for Android that converts the user's own copy of Hades (Nintendo Switch) into a native game through **static recompilation**. See [README.md](README.md), [docs/status.md](docs/status.md) and [docs/decisions.md](docs/decisions.md).

## Non-negotiable rules

1. **Only the tool gets published.** Never the game, or anything made from it: recompiled code, converted data, or an APK with the game in it, not even in a release.
2. **Nothing gets downloaded without permission**, official tools included.
3. **No keys.** Do not look for, request, include, derive or log Switch keys. The project does not decrypt: its input is the game already extracted.
4. **No leaked or third-party material:** no Nintendo SDK, no firmware, no code from emulators or other ports. The compatibility layer is written from scratch, by observing what the binary imports and how it uses it.
5. **The game stays out of the repo.** It goes in `game/` (`exefs/` and `romfs/`), and what is made from it in `generated/`, `build/` and `output/`, all ignored by git. No long disassembly, or text, scripts or art from the game, in docs, tests or commits. Tests use synthetic binaries of our own.

## Technical idea

The Switch and the phone are **both AArch64**. The recompiler turns `main` (NSO) into an ELF `.so` for Android, keeping the relative layout of the segments and rewriting only what cannot run as is (`svc`, TLS accesses, system registers, imports).

- **The boundary is the import table of `main`**, not the syscalls. Our own runtime implements the functions it imports.
- **Everything is converted once, on the phone, before the first start**; there is no JIT. `android/java/io/github/matiasgbt/plutoandroid/convert/` and `android/convert/` do it. `tools/` does the same on a PC, for the tests and for working on the game over adb: a change to one goes in both.
- **The game already uses Vulkan and SPIR-V shaders**, so graphics are a thin adapter.

```
port.py          makes the APK
tools/           native.py builds with the NDK, toolchain.py finds the programs, build_apk.py packs
tools/nso/       NSO parser, symbol and import inventory
tools/recomp/    A64 -> A64 recompiler
tools/assets/    textures and interface
runtime/         libc, os, fs, hid, audio, Vulkan adapter
android/         the app, NativeActivity without Gradle, and its few screens in Java
android/convert/ textures on the phone, with the source of astcenc (build/astcenc-src, not in git)
tests/           synthetic binaries and tests
```

## Commands

```
python port.py [--install]                     # the app
python -m unittest discover -s tests           # on the PC
python tests/run_all.py --serial DEVICE        # every test, PC and adb
python tools/build_apk.py --test --install DEVICE   # another app, with saves of its own
python tools/known_files.py game               # is the extracted game whole?
python tools/recomp/recomp.py game/exefs/main build/libgame.so --width 2400
python tools/assets/wide.py game/romfs generated
node tools/assets/textures.mjs --astcenc EXE
python tools/run_game.py --serial DEVICE       # the game over adb, without an app; see its help
```

## Way of working

- Separate what is **verified** from what is **assumed**, and say what was not tested.
- It has to work on Mali, Adreno and Xclipse: do not rely on what only one driver accepts.
- Every unimplemented import aborts and logs its name; never return success silently.
- Decisions with consequences are recorded in `docs/decisions.md`.
- Code, comments, documentation and commit messages are in English.
