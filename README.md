<p align="center"><img src="docs/images/logo.svg" alt="The symbol of Pluto"></p>

# PlutoAndroid

**English** · [Español](README.es.md)

<p align="center"><a href="https://recomplauncher.com"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a></p>

An app for Android that turns **your own copy** of Hades for the Nintendo Switch into a native game, on your phone.

It is not an emulator. The Switch and your phone have the same kind of processor, so the app converts the program of the game once, before the first start (*static recompilation*), and from then on it runs by itself. The parts of the console that the game expects are written again from scratch for Android.

> **Neither this repository nor the app contains anything from the game**: no code, art, sound, text or keys. Without your own copy, the app does nothing. See [Legal notice](#legal-notice).

**Contents:** [Features](#features) · [Screenshots](#screenshots) · [What you need](#what-you-need) · [Installation](#installation) · [If something fails](#if-something-fails) · [Building the app yourself](#building-the-app-yourself-optional) · [Contributing](#contributing) · [Respect for copyright](#respect-for-copyright) · [Legal notice](#legal-notice) · [License](#license)

## Features

**Installing**
- Everything is converted on the phone, without a PC: you choose a folder and wait. About 12 minutes on a Motorola Edge 40.
- It goes on with the screen off, and if it is interrupted it continues where it was.
- Every file is checked, so a bad copy is found before playing and not in the middle of a run.
- At the end it offers to delete the original folder, and leaves anything in it that is not of the game.

**Playing**
- Touch controls made for the game: drag the attack, special or cast button to aim, and hold it to repeat the attack.
- An editor to move each button, and change its size and opacity, or hide it.
- The menus work by touching them.
- Bluetooth controllers (Xbox, DualShock, DualSense and generic ones), with the drawings of their own buttons. The game pauses if the controller disconnects.

**Picture**
- Real wide screen, up to 20:9 and beyond: more of the room is seen, nothing is stretched, and the menus are adapted.
- Up to 2400x1080, at 30, 60, 90 or 120 frames per second, with an optional counter.
- Each part of the interface can be enlarged: health, casts, boons, objectives and more.

**The rest**
- Export and import your saves and settings in a file.
- If you use [RecompLauncher](https://recomplauncher.com), it can copy your saves for its cloud saves.
- Your saves are in the files app of Android, under **Hades**, to look at them and copy them. To bring saves back, import them from the game.
- Pause when leaving the app, and it goes on when you come back.
- No ads, no accounts and no statistics. The app does not ask for permission to use the network.
- A log that you can save if something fails. It is never sent by itself.

What was really tested, and what was not, is in [docs/status.md](docs/status.md). So far, **only on one phone**.

## Screenshots

These show what this project adds. There are none of the game on purpose: its art is not ours.

| Choosing the game | Converting it |
|---|---|
| ![The app asks for the folder with the extracted game](docs/images/start.en.png) | ![Progress of the conversion](docs/images/progress.en.png) |
| **The end, and the offer to delete the folder** | **Editor of the touch buttons** |
| ![The game is ready](docs/images/ready.en.png) | ![Each button can be moved, resized and hidden](docs/images/editor.en.png) |

Touch controls and frame counter, over a plain background:

![Touch controls](docs/images/controls.png)

## What you need

- **Your copy of the game, already extracted**, with its update applied: version **1.0.38233**. It is a folder with `exefs` (with `main` in it) and `romfs` (with `Content`). Extract the game and the update together, because the data of an update alone is only a patch. `.nsp`, `.xci` and `.nca` files are encrypted, and the app does not read or decrypt them.
- **A phone** with a 64-bit ARM processor, Android 10 or later and Vulkan 1.1, with about 5 GB free besides that folder.

The app and the conversion do not need a PC.

This project does not say where to get the game, or how to extract it, and does not give keys. Please do not ask for them.

## Installation

There are two separate things: **the app**, which is empty and can be downloaded, and **the game**, which is yours and is converted by the app, always on the phone.

### 1. Install the app

Download the `.apk` file from [Releases](https://github.com/MatiasGBT/PlutoAndroid/releases/latest) on the phone and open it. Android asks you to allow installing apps from the browser or the file manager, because it does not come from a store.

Download it only from here. An APK from another place that says it has the game in it is not from this project.

### 2. Convert the game

1. Copy the folder with your extracted game to the phone, for example inside Downloads.
2. Open the app, tap **Choose the folder** and pick it. Android does not allow choosing the Download folder itself: choose the one inside.
3. Wait. It is better to have the phone plugged in, because it gets warm.
4. Choose whether to delete the folder, and play.

The game stays inside the app: **uninstalling it deletes the game and your saves**. Export them first from the main menu.

To update, install the new APK over the old one: the game and the saves stay.

## If something fails

Hold the icon of the app and choose **Save log**, or in the game go to **Options > Display > Save error log...**. It saves a text file where you choose, with the model of the phone, its memory, the settings, and what the app did the last three times. It has no names, accounts or saves, but read it before you share it.

Then open an issue with that file and with what you were doing. No files of the game, please.

## Building the app yourself (optional)

Only if you prefer to compile it, or want to change it. **It gives the same empty app as the download: the game is not needed on the PC, and it does not go in the APK.** Then it is converted on the phone, as above.

Install these programs. Nothing is downloaded for you; if one is missing, the command says which.

- Python 3.10 or later.
- Android Studio, or the Android SDK, with:
  ```
  sdkmanager "platforms;android-34" "build-tools;34.0.0" "platform-tools" "ndk;27.3.13750724" "cmake;4.4.5"
  ```
  Set `ANDROID_HOME` if it is not in the usual folder.
- A JDK, 11 or later. The one Android Studio brings is found by itself.
- The source of [astcenc 5.7.1](https://github.com/ARM-software/astc-encoder/releases/tag/5.7.1), extracted in `build/astcenc-src`.

Then, in the folder of this repository:

```
python port.py
```

The app is left in `output`, as `PlutoAndroid-v0.1.0-android-arm64.apk`, with its version. With the phone connected and USB debugging on, `python port.py --install` installs it too. It was only tested on Windows 11.

Your app is signed with a key of your PC, and not with the one of the downloads, so **one cannot be installed over the other**. To change, export your saves, uninstall, install the other and convert the game again.

The converters for the PC in `tools/` are for development: the tests use them to check that the phone converts well. They do not make an app with the game in it.

## Contributing

Help is welcome, above all **trying it on other phones**: it has only been seen on a Mali-G77. Snapdragon (Adreno) and Xclipse are the ones most needed. An issue that says "it works on this phone" is useful too.

To change the code:

1. Read [docs/decisions.md](docs/decisions.md), with the why of each thing, and [docs/status.md](docs/status.md), with ideas.
2. Run the tests: `python -m unittest discover -s tests` on the PC, and `python tests/run_all.py --serial DEVICE` with a phone. Those that need the game are skipped without it.
3. The conversion is written twice, for the phone (`android/`) and for the PC (`tools/`), and the tests compare both. A change to one goes in the other.
4. Open a pull request in English that says what you tested, on which phone, and what you did not.

What is **not accepted**, whoever it comes from:

- Anything from the game: code, disassembly, scripts, text, art, sound or screenshots with its art.
- Keys, firmware, or ways of decrypting or downloading the game.
- Code from the SDK of Nintendo, from leaks, or from emulators and other ports. What is here was written by watching what the program asks for.

## Respect for copyright

- **Use your own copy.** This exists so that whoever bought the game can play it on their phone, not to get it for free. If you like it, buy it: the people of Supergiant Games earned it.
- **Do not share what the app makes.** The converted game is still the game. Passing it on, even for free or among friends, is distributing a copy without permission.
- **Only the tool gets published here.** No APK with the game in it will ever be in this repository or in its releases, and requests for it will be closed.
- If you own rights over something here and think there is a problem, open an issue and it will be looked at first.

## Legal notice

This is an unofficial, non-profit project made by fans. It is **not related to, sponsored or approved by** Supergiant Games or Nintendo. Hades is a trademark of Supergiant Games, and Nintendo Switch of Nintendo; they are named only to say what this is for.

Copying or extracting a game that you own, and converting it, is allowed in some countries and not in others, above all if a protection had to be avoided to do it. **You are responsible for knowing the law where you live** and for how you use this. This project does not decrypt anything, and does not include or explain ways to do it.

It comes with no warranty of any kind: make a copy of your saves. Nothing here is legal advice.

## License

[MIT](LICENSE), for what is in this repository, except [RecompSaveDoor.java](android/java/com/recomplauncher/savedoor/RecompSaveDoor.java), from [RecompLauncher](https://github.com/elripalda/RecompLauncher), under the [GPL v3](android/licenses/GPL-3.0.txt). The APK has that file in it, so the APK as a whole is distributed under the GPL v3; its source is this repository. None of this gives rights over the game.

The app is built with [astcenc](https://github.com/ARM-software/astc-encoder), by Arm, under the Apache 2.0 license, which goes inside the APK.
