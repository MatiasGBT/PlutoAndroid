# Decisions

## 2026-12-29: the NVN → Vulkan layer is discarded

`main` uses Vulkan directly and its shaders are already SPIR-V ([analysis](analysis.md)). Phase 4 becomes a thin adapter: surface, extensions and Mali differences. The Maxwell shader translator and `tools/shaders/` are removed.

## 2026-12-29: design of the recompiler

- **ELF written by hand**, without a linker: the image of the NSO goes in whole, moved by `0x10000`, and the trampolines after the bss.
- **TLS of the game in bionic's `TLS_SLOT_APP`** (`tpidr_el0 + 16`), a slot reserved for applications. If another library of the process used it, there would be a conflict.
- **Imports with the `hle_` prefix**: nothing is resolved by accident with bionic, whose types are not compatible with those of the game.
- **`x18` is restored on entering Android**, the game is not rewritten: there it is a temporary that does not survive a call. From Android to the game, it always goes through `recomp_call`.
- **The constructors do not run on loading**: the runtime launches them once the TLS exists.
- A system instruction without a known conversion stops the recompiler.

## 2026-12-29: phase 3 starts without closing phase 2

An exception to the rule of moving forward in order: the phone does not connect yet and the recompiler already passes its tests on the emulator. A failure on the phone would affect mostly the trampolines, not the runtime. Phase 2 stays open until `tests/recomp/run.py` runs on it.

## 2026-12-29: stubs and build system of the runtime

- **Weak stubs generated from the NSO** (`tools/recomp/stubs.py`): a strong definition replaces them when linking, without lists kept by hand.
- **Unimplemented data imports point to pages without permissions**, so that reading them fails with their name instead of returning zeros.
- **`libruntime.so` only exports `hle_*` and `recomp_*`**, with the NDK's libc++ linked statically and a minimum API of 29.
- **ABI 2:** `recomp_info` adds the position of the trampolines and of their slots, to be able to call an import the same way the game does. A library generated with ABI 1 is rejected at startup.
- **The crash handler puts back Android's `x18`** before calling bionic, and when it finishes it lets Android make its own report.

## 2026-12-29: libc++ and C++ ABI

- **Only what the ABI fixes is forwarded to the NDK**: exceptions, RTTI, guards and exception classes, with linker aliases (`runtime/cxx_aliases.ld`). They are the same objects, not copies: `catch` compares addresses.
- **`locale`, `ctype`, `collate` and `mutex` are our own.** The `regex` code built into `main` reads the `ctype` table with 16-bit masks different from those of bionic; forwarding it would have failed silently.
- **`string` uses the NDK's class with the game's allocator.** The layout matches; the `malloc` does not.
- **`operator new` calls the `malloc` that `main` exports**, as on the console.
- `recomp_init` receives the opened library, and also takes `malloc` and `free` from it.

## 2026-12-29: threads, memory and time

- **Synchronization is our own, on top of `futex`**, not pthread's: the game sets the sizes, and its condition variables may be aligned to only 4 bytes.
- **`StandardAllocator` forwards to bionic** instead of managing the block it receives. It is fast with many threads and detects corruption; in exchange, the memory limit of the console is not reproduced.
- **The tagged pointers of Android 11 and later are turned off**: the game could compare or pack them.
- **Each thread uses a stack of its own**, the requested one plus 256 KiB: the game gives as little as 4 KiB, which is not enough for bionic.
- **`DestroyThread` waits for the thread to finish**: `main` calls it without waiting first and then frees the memory.
- **Invalid uses abort with their reason** (taking a non-recursive mutex twice, releasing someone else's), instead of blocking silently.

## 2026-12-29: libc

- **Forwarding through assembly jumps** (`libc_forward.S`): it also works for functions with variable arguments. A linker alias cannot point to another library.
- **`setjmp` and `longjmp` of our own**, in the 312 bytes the game reserves.
- **`qsort` of our own**, a stable merge sort: the comparator is game code and has to be called with `recomp_call`.
- **`mktime` in UTC.** `main` stores `mktime(gmtime(t))` and shows it with `ToCalendarTime`; with the local zone, the dates would come out shifted.
- **`setlocale` does not touch Android's configuration** and only accepts "C": changing it would take UTF-8 away from the whole process.
- **`getenv` always answers that there is no such variable.**
- **`iswspace` leaves out the non-breaking spaces**, because the game uses it to break lines.
- **`recomp_abort` reports the stack before aborting**, without depending on the signal handler.

## 2026-12-29: files and saves

- **The game works on a copy of the save** (`work/`), and `Commit` replaces it whole with a rename. An interruption at any moment leaves the previous version or the new one, never a mix. In exchange, it takes twice the space and each commit copies everything.
- **The rule of the console is kept:** what is not committed is lost.
- **The errors `main` does not tell apart share a code of our own** (8000), instead of making up those of the console. The reason goes to the log.
- **The size limits** of the cache and of the save are not applied.
- **Folders are listed in alphabetical order**, because Android does not guarantee any.

## 2026-12-29: `std::terminate` of our own

It is not forwarded to the NDK, unlike the rest of the exception support: the NDK's keeps no frame, and the report skipped precisely the function of the game that called it. Uncaught exceptions go through the same report.

## 2026-12-29: code in English

New code and its comments are written in English, and so is the documentation. What was in Spanish, the code up to 3.5 and part of `docs/`, was translated on 2026-12-31. The texts for the player stay in Spanish and English.

## 2026-12-29: game startup

- **The constructors are run by the startup code of `main`**, not by a loop of our own: `__nnmusl_init_dso` returns 0, and its caller does the rest.
- **The TLS template is taken from the arguments of `__nnmusl_init_dso`**, so the recompiler and its ABI do not change. The thread that starts the game gets its block before that call, and is filled during it.
- **TLS blocks keep a fixed size of 16 KiB**; a template that does not fit aborts.
- **The vibration nodes are left zeroed and hold no state**: `main` only passes their addresses around.

## 2026-12-29: Vulkan adapter

- **The allocation callbacks of the game are not used.** They are game code: the driver would call them with its own `x18` at risk. Android's allocator is used instead.
- **Functions obtained by name go through small entries of our own** (`vulkan_thunks.S`) that restore `x18`, the same as the import trampolines. If the function has a replacement, the name gives that one.
- **`VK_NN_vi_surface` is offered and translated** to `VK_KHR_android_surface`, so the game follows its normal path.
- **`VK_EXT_debug_report` functions are reported as missing**: `main` looks them up but never enables the extension.
- **The loader has an off-screen window** (`AImageReader`): the game can be tested over adb without an app.

## 2026-12-29: services without a network

- **The libraries initialize and the connections fail**, like a console that is not online: it is the case `main` is ready for.
- **Epic's module is accepted but not loaded.** It is the exception to "never return success silently": it is logged, and the failure comes right after, in `EOS_Initialize`.
- **What makes no sense without an earlier success aborts** (for example, the result of a request that was never accepted).
- **SHA-1 is our own**, written from the public standard.

## 2026-12-29: the game without an app

- **Phase 3 is tested with the loader and its off-screen window**, not with a minimal app: it needs no Gradle or signing, and the frames can be saved. The app is left for phase 7.
- **The swapchain is limited to 3 images by requesting fewer**, even below the minimum the surface reports: Android accepts it.
- **If there are still more, the extra ones are acquired and never presented.** On the phone there are 4 whatever is requested. Copying from images of our own would cost a copy per frame.
- **Phase 5 goes before phase 4**: without BC7, the game does not reach the first frame on the phone.

## 2026-12-29: BC7 textures to ASTC 4x4

- **They are replaced in place.** Both formats use 16 bytes for each 4x4 block, so sizes, headers and manifests do not change. The game still asks for BC7, and the Vulkan adapter gives the driver ASTC.
- **A marker file decides it (`textures.astc`), not the device**: the data and the format have to agree, and the emulator supports both.
- **The BC7 decoder is our own**, compared with a hardware one through a local web page: 65,536 random blocks of every mode, no differences. The test keeps the digest of that result.
- **The converter is written for Node**, already installed: in Python without libraries it would take hours. It turns off the Maglev compiler of Node 26.15, which breaks the LZ4 decoder, and checks every block it writes.

## 2026-12-29: own swapchain images, pipeline cache and app

- **The game draws on 3 images of our own, copied to the real ones on present.** It replaces the two previous ways of limiting the swapchain: the screen of the phone has 8 images whatever is requested. It costs a copy of 1280x720 per frame, the same on every device.
- **The game is told that the screen is not rotated**, and Android rotates it: `main` does not draw rotated.
- **The adapter keeps the pipeline cache**, since `main` has none. Our own header with a hash protects the driver from a damaged file.
- **The app is built with aapt2, zipalign and apksigner**, without Gradle, which would have to be downloaded. It had no Java code until the export of the saves (2026-12-31).
- **The game data is not inside the APK**: it is read where adb left it, and there is no second copy of 4 GB.
- **Losing the window ends the process** until phase 7 handles pause and resume. (Changed on 2026-12-30, see below.)

## 2026-12-29: controls

- **Touch controls and Bluetooth controllers, both**. The controllers to support are Xbox, DualShock, DualSense and generic ones.

## 2026-12-30: touch controls

- **They hide when a controller connects and come back when the screen is touched; A/B and X/Y follow the position**. Custom layouts are left for later. `main` treats the buttons by position too: it gives B, the lower one, the code of the first face button.
- **The bits of the buttons and the scale of the sticks were read in `main`**, not taken from documentation: each bit leads to a different event code, and the sticks are divided by 32767.
- **They are drawn on the real swapchain image, over the picture of the game**, so the game does not notice. Only lines and circles, computed in the shader: no fonts or images.
- **The runtime draws figures and does not know what they are**; the layout is in `android/`, without Android calls, so that the loader and the tests use the same code.
- **The shaders are built with `glslc`, from the NDK.**
- **The left stick starts where the finger lands**; a finger can slide from one button to another, except to those that aim (see below).

## 2026-12-30: menus by touch and frame rate

- **In the menus the controls are hidden and the finger is the mouse of the game**. `main` keeps the mouse support of its other versions, so the runtime writes the pointer and presses A; there is no list of buttons of ours to maintain.
- **This reads and writes variables of `main` by address**, the only place in the runtime that does. It checks the version of the binary first; with another one, it only logs it.
- **A menu of the match is recognized by `UseOcclusion`, which the scripts turn off while a screen is open.** `ZeroMouseTether` looked better, but they also turn it on when the player is idle and when entering a room, and the controls would disappear in play.
- **The finger clicks when it is lifted**, so that what is going to be activated can be seen and changed.
- **The frame rate is limited after each present, by sleeping**, and Android is asked for the same refresh rate. The wait is 0.5 % shorter than the period: at the same rate as the screen, the screen sets the pace.
- **60 frames per second unless the user chooses another.** (The button we drew for it is gone: see the display settings below.)

## 2026-12-30: performance in play

- **Render passes that go on with the same images are joined in the adapter.** `main` ends and begins a pass for almost every change of shader. A GPU that draws by tiles writes and reads the whole image each time. The end of a pass is put off until it is known what follows; anything not understood is recorded as it came. A synthetic test compares the pixels.
- **After drawing on an image, only pixel shaders wait for it**, not vertex shaders: none of the 19 vertex shaders of the game reads images.
- **A thread that asks for the time over and over is made to sleep 0.3 ms.** It is detected by the calls themselves (64 in a row, less than 20 microseconds apart), without addresses of `main`.
- **The GPU profiler stays in the runtime**, off unless an environment variable is set.

## 2026-12-30: sound

- **AAudio with a callback, not with writes.** On the Edge 40, Android only gives its fast path to a callback: bursts of 256 frames instead of 1028, and a thread with real-time priority. The callback takes a mutex for a moment; no gaps were seen.
- **The buffer starts at 15 ms and grows by one burst at each underrun.**
- **Without an output, the sound is discarded at its own pace** and it is tried again every second, so that the game never waits for it.

## 2026-12-30: pause

- **The threads that set the pace are held inside the runtime**: the main one when it reads the controller, the one that draws when it presents. `main` has nothing that stops everything.
- **`main` never learns that the window went away.** Its surface and its swapchain are handles of ours; the real ones are made again on the next window. It already drew on images of ours, so nothing of its own is lost.
- **On coming back, the runtime presses +**, so that a fight does not go on before the player is ready.
- **Closing the activity ends the process**: a new activity would find the game half way.

## 2026-12-30: wide screen

- **The width is changed in `main` when it is recompiled**, not at run time. The game computes everything from a space of 1920x1080 that the compiler left as constants in eleven places. The last one, the width of the camera, was found by playing: without it, what is near the sides is not drawn until the player goes there. Each one is checked against the word it should have, so another version of the game is rejected instead of broken.
- **The height stays at 720 (1080 for the game) and only the width grows.** The world is seen wider and nothing is stretched, at the cost of 25 % more pixels.
- **The interface is converted offline, and the originals are kept.** The changed files (scripts, menus and three lists of animations) go to a folder `wideNNNN` next to the data, and the runtime prefers them only when `main` was recompiled for that width. Going back to 16:9 only needs another `libgame.so`.
- **Menus are centered, and what is next to an edge stays there.** The picture of the main menu is enlarged to cover the screen, which cuts a little above and below.
- **The rules count what they replace**, and fail if a file does not have what was expected.

## 2026-12-30: after the first real session

- **No d-pad and no right stick on the screen**. Checked in the game: the d-pad only sends directions, which the left stick covers, and nothing in play read the right stick.
- **The attack, special and cast buttons aim when they are dragged, with the right stick.** At first they moved the left one, which is what the game aims with, but then the character walked too, which the user rejected. `main` reads that stick in different places to walk and to aim, so `tools/recomp/aim.py` makes the ones that aim take the right stick when it is pushed. The character can walk one way and attack another. A controller with a right stick will aim with it too.
- **Attack and special go down when the finger has moved 18 pixels, or after 60 ms, and stay down.** The cast comes out when the finger is lifted, so that it can be aimed first. The direction lasts 250 ms after the finger.
- **Holding repeats the hit.** The sword, its special, the special of the bow and the one of the fists only answered to each press. `tools/assets/wide.py` makes them automatic in the data, which is what the game itself does with Excalibur, instead of pressing again and again from the controls: that would break the weapons that charge while the button is held. Those (bow, shield, spear, and the special of the rail) keep charging, and the spear and the shield are still thrown once per press. Being automatic was not enough for two of them: each hit of the sword (`ForceReleaseOnSwap`) and each shot of the special of the bow (`ForceReleaseOnFire`) counted as lifting the button, so that is turned off too.
- **The settings are in a screen of the game**, "Display", which the console version hides. `main` makes a row for each resolution of a list; the runtime owns that list and writes the texts. Choosing a row, patched to do only that, leaves its number where the runtime reads it. Another screen of ours over the game would have looked foreign, and would need its own fonts.
- **The resolution changes on the next start.** This version of `main` reads its size once; the code that changes it while running belongs to the computer versions.
- **The resolution of the phone, 2400x1080, is the default**, although the textures are the ones for 720 lines.

## 2026-12-31: battery

- **The last step of a frame is one render pass**, that draws the picture of the game and the buttons on the real image. Before, it was copied and then read and written again for the buttons. The game still gets three images of its own: drawing straight on the real ones would need its framebuffers to be changed on each frame, for a small gain.
- **A menu that nobody touches for 3 seconds is drawn at 30 frames per second.** Any touch brings back the rate the player chose, which is not changed in the settings. The rule is in `android/controls.cpp`.
- **It only covers full menus.** The screens inside a match are recognized by a variable that some scenes also change, and those would be seen at 30.

## 2026-12-31: other GPUs and screens

- **The port has to work on Snapdragon and Exynos too**. Without such a phone, what stands in for it is the validation layer: what follows the specification does not depend on what the driver of the Mali forgives.
- **main only sees memory that is coherent when it can write to it.** On a Mali all of it is, so a missing flush would only show on another GPU.
- **An image with a number of samples the device does not have gets the next one it has.**
- **Black bars instead of a stretched picture, drawn in the last pass.** The limits of aspect ratio of Android were tried first, and took the strip next to the camera away from the Edge 40. Differences under 1 % are stretched.
- **Validation runs in an app of its own**, so that it never touches the saves of the player.

## 2026-12-31: aim line and controllers

- **The cast fires on release in the data of the game**, instead of the controls holding back the press: that way the game knows it is being aimed and draws its line. It is what it already does with the cast of Dionysus. Without a minimum charge, because with it a short press was lost. This also applies to controllers.
- **Controllers are read by the names Android gives their buttons**, not by model: its key layouts already even out Xbox, DualShock and DualSense.
- **They are looked for every 2 seconds while the app is in front.** The NDK does not notify when one connects, and `NativeActivity` does not pass it on.
- **The game is paused when the controller in use disconnects.**
- **On a controller, holding the cast stops the character and the left stick aims**. On the screen nothing changes: the button itself aims there.
- **The drawings of the buttons are the ones the game already has.** Its data has those of PlayStation, Xbox and Switch, and three options of `main` choose; the runtime sets them. They go by position, like our buttons. The brand comes from the vendor identifier, and an unknown one is taken for Xbox, which is what most copy.

- **A GameSir always gets the drawings of Xbox**, by its name: some of its modes say they are a controller of Switch or PlayStation, but its buttons have the letters of Xbox.

## 2026-12-31: size of the interface

- **Each part has its own size**, instead of one for everything, and it only grows: at 100 % nothing changes from the original.
- **The scripts of the game draw it, so it is changed there.** `tools/assets/hud.lua` wraps the functions that draw each part, and those that place, scale and write, instead of editing numbers all over the scripts of the game. Each part grows from the edge it is next to, and pushes the ones beside it.
- **The runtime passes the sizes in `EditorGridSize`**, an option of the editor of the game that nothing in `main` reads and that scripts can ask for by name. A bit over the sizes says that the runtime wrote it, so an old app with new data shows the normal size.
- **The list of boons opens at its normal size**, because it is drawn over the column.
- **It is a second page of "Display"**, with the same number of rows, because `main` makes its rows once, when the screen opens.

## 2026-12-31: export and import of the saves

- **A file that the player chooses, in the picker of Android** (Downloads, Documents, Drive), instead of a fixed folder. It needs no permission, and after installing again the app can still open the file: one that it had written by itself in Downloads would no longer be its own.
- **The first Java of the app.** The picker answers to an activity, and `NativeActivity` does not pass the answer to native code. It is one class, compiled with the JDK of Android Studio and `d8`, which were already on the PC.
- **It runs in a process of its own.** The game keeps its progress in memory and would write it over the imported one, so its process is ended before the files are replaced, and then the app starts again.
- **It exports what the game confirmed last** (`committed`), not the copy it is working on.
- **The buttons are the one of the cross-saves and the one to quit**, which the console hides. `tools/recomp/wide.py` makes them write a number that the runtime reads, like the rows of "Display".

## 2026-12-31: editor of the touch buttons

- **It is drawn by us, over the darkened game**, not by the game: it has to show the buttons where they are while playing. The figures of the overlay can now also be black, with a negative alpha.
- **The place is kept as a distance from the original one**, not as a position, so the same settings are good on a screen of another width.
- **What is chosen is kept at once**, not when leaving: Android can end the app at any moment. "Cancel" goes back to what there was on opening it.
- **Only place, size, opacity and hiding**. What each button does is not changed here.

## 2026-12-31: textures on a second queue

- **A thread of `main` loads textures in almost every frame and waits for them**, and the next frame is not submitted until then (verified, with the times of the calls). On its only queue, that wait of 7 or 8 ms included the whole previous frame. The copies now go to another queue of the same family.
- **Only if nothing unfinished may use the image**: `main` relies on the order of its queue. The images of the descriptor sets each command buffer binds are noted down, and a copy to one in use goes where `main` asked. In the test room 97 % go to the second queue.
- **What is submitted afterwards waits for the copy with a semaphore**, although `main` has usually waited already.
- **It only looks at what `main` imports.** Another way of writing descriptors, such as `vkUpdateDescriptorSets`, would have to be noted down too.

## 2026-12-31: what the app is given

- **The input is the extracted game, not the `.nsp`**: those files are encrypted, and reading them needs keys. If it is given one, it says so.
- **Extracting stays out**, also with keys given by whoever uses it.
- **`port.py` downloads nothing**: it looks for the programs, and says what is missing and where it comes from.
- **Every file is compared with a list of hashes**, `tools/known_files.txt`. It has no names from the game, so of a missing file only the count is known. It was made from the copy that works on the Edge 40: that its extraction was perfect is assumed.
- **The log is kept in files too** (`runtime/src/log_file.cpp`), of the last three runs and 512 KiB each. The player saves it from the settings, or from the icon of the app without starting the game, which may be what fails. It adds the phone, the settings and how Android says that the game ended. It has no name, account, serial number or saves.

## 2026-12-31: converting on the phone

- **The game is converted once, ahead of time**: nothing is translated while playing.
- **The converter of the app is in Java, not in C++**: the PC can run it too, so a test compares it byte by byte with the one in Python, and a damaged file gives an error instead of a crash. The textures are in C++, for speed.
- **There are two converters**, and a change to one has to be made in the other. The test fails if it is forgotten.
- **The game is copied into the app**, not read where it is: the picker of Android gives no paths, which the game needs, and the folder could change later. It goes to a folder `game` next to the one of the saves, so that exporting the saves does not find it.
- **Every file is checked while it is copied**, and has its name only once it is whole. That is what makes it possible to go on after an interruption without a list of what is done.
- **The textures are not the same byte by byte as those of the PC**: 45 blocks of 112 million differ, because astcenc uses other instructions. In the 15 that were looked at, the error against the original is the same. Everything else is identical.
- **astcenc is built from its source into the app.** It is not in the repo: `build/astcenc-src`, version 5.7.1, whose license goes in the APK.
- **Deleting the original folder is offered at the end, and never done alone**. A file goes only if it is one of those copied, with the size and date it had, or one of the few others that an extracted game has (`sdk`, `rtld`, `main.npdm`, `control`). Anything else stays, and so do the folders that have it.
- **The names of the imports of `main` are in the repo**, `runtime/imports.txt`, so that the app can be built without the game. They are names of functions, which the runtime already had; a test compares them with the game.

## 2026-12-31: no APK with the game

- **There is no way to make an APK with the game in it**: it would have the program of the game, and could be shared. The only app is the one that asks for the game on the phone.
- **The converters for the PC are for working on the project**: the tests compare those of the phone with them, and `tools/run_game.py` uses what they make to try the game over adb.

## 2026-12-31: names

- The app has an identifier of its own, `io.github.matiasgbt.plutoandroid`. An exported file of saves has `hades-port.txt` in it, from before the project had its name: it stays, so that the old ones can be imported.

## 2026-12-31: releases

- **The empty APK is published in the releases**, so nobody needs a PC to play. Building it gives the same app.
- **Releases are signed with a key of their own**, which is never in the repository: `python port.py --keystore FILE --password-file FILE`. Losing it means that nobody can update without uninstalling, which deletes the game and the saves. `versionCode` goes up in each one.
- **`port.py` strips the libraries and the app cannot be debugged**: the debugging data had the folders of the PC that built it, with the name of the user. `tools/build_apk.py`, for development, keeps both.

## 2027-01-01: RecompLauncher

- **There is no `recomplauncher.json`**: the launcher reads it from a release for PC, and this project only has an APK.
- **Its save door goes in unchanged** (`RecompSaveDoor.java`), as its guide asks. It gives the saves to RecompLauncher only, which it knows by its name and its certificate, and the app still does not use the network.
- **The file is under the GPL v3**, the license of its repository, so the APK as a whole is too. The rest of the code stays under MIT.
- **Only `save/committed` is offered**, what the game confirmed last; the settings are not.
- **Its guide asks for `.nsp` and `.xci` with the keys of the player. That is not done**: this project does not use keys or decrypt.
- **The APK has its version, `android` and `arm64` in its name**, which is how the launcher chooses it.

## 2027-01-01: the saves in the files app

- **They can be read and copied, not changed**: the game keeps its copy while it is open, and would write it over. Importing closes the game first.
- **Also those from before the last import**, which were kept and could not be reached.
- **Not the settings nor the converted game.**

## 2027-01-02: faster conversion of the textures

- **astcenc works at `fast`, not at `medium`.** On the Edge 40 it took 93 % of the time of the textures. In a sample of 131 megapixels it is 3 times as fast, and the PSNR against the BC7 original goes from 44.6 to 43.2 dB. In the worst areas of six textures, enlarged 4 times, no difference was seen; it was not compared while playing.
- **Blocks are not cached.** 62 % are repeated inside their texture, but almost all of those have a single color, which should cost astcenc little. Of the rest, only 13 % are repeated.
- **Who has the game converted keeps it as it is**: the original textures are deleted once converted, and the version of the converter does not go up for this.
- **The textures are converted while the rest is copied.** The packages are copied first, the large ones before, and another thread converts each one once it is whole and checked. What `copied` says does not change: the folder of the player is not needed any more.
- **Stopping it at any point still works.** A package is in `original/` or, converted, in `rom/`; what was there is looked at only before that thread starts, because it moves them.
- **The log of the preparation has the time of each step.** That of the textures is only what is left of them after copying.

## 2027-01-02: one row for each setting

- **"Display" has a row for each setting, with its value, instead of one for each value**: five rows in two groups, where there were twelve. The sizes of the interface are still a second page.
- **The side of the row that is touched says where the value goes**, and it stops at the ends. On a controller, left and right do the same, and the button that confirms goes through all the values.
- **`main` still makes twelve rows, and those left over are hidden** with the fields of the button that say whether it is shown and can be used. The spaces between groups are hidden rows. Nothing that is converted changes, so the version of the converter does not go up.
- **The whole width of a row can be touched.** `main` only takes its letters, so the runtime moves the pointer onto them.
- **The runtime keeps the selected row** for a few frames after writing the texts: `main` lets go of it when they change. While a row is selected, left and right do not reach `main`, which would select something else.

## 2027-01-02: the log is saved from the pause menu

- **"Save log" is a button of the pause menu**, under "Display". It is not a display setting.
- **The runtime makes the button**, because that menu has none to spare. When the menu opens, it calls the same functions of `main` as its constructor, and loads the definition of the menu again. The button opens the screen of the app that saves the log.
- **Its place is added when the game opens the definition of the menu** (`fs.cpp`), not in the conversion. That way those who update do not have to convert the game again. The other buttons are closer together to make room.
