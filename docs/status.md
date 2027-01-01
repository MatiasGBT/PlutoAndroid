# Status

Updated: 2026-12-31. Everything here was tested on one phone, a Motorola Edge 40 (Dimensity 8020, Mali-G77, Android 15).

## Works

- Converting the game on the phone: 12 minutes, also with the screen off and after being killed. `libgame.so`, the interface and everything else are identical to what the converters in `tools/` make on a PC, but for 45 blocks of texture out of 112 million.
- The game: menus, play, sound, saves, pause, and coming back from another app.
- Touch controls, with an editor for their place, size and opacity, and Bluetooth controllers (tried with a DualShock).
- Starting in the language of the phone (only tried in Spanish), and installing a new version over the old one.
- A screen of 20:9, 60 frames per second (30, 90 and 120 can be chosen), the size of the interface, and exporting and importing the saves.

## Not tested

- **Any other phone.** Adreno and Xclipse GPUs above all, and phones that read BC7 textures, where these are left as they are. Some maker could forbid loading a library from the data of the app.
- The game from start to finish.
- Screens that are not 20:9, a game on an SD card, and little free space.
- Updating the app when its converter changes: it should convert again, without copying.

## Ideas

- Larger text, above all that of the boons.
- Measuring the battery, and pre-rotation of the swapchain.
