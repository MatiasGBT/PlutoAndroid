# Status

Updated: 2027-01-02. Everything here was tested on one phone, a Motorola Edge 40 (Dimensity 8020, Mali-G77, Android 15).

## Works

- Converting the game on the phone: about 5 minutes (3:43 to 4:49 in three times), also with the screen off and after being killed. `libgame.so`, the interface and everything else are identical to what the converters in `tools/` make on a PC, but for a few blocks of texture: 45 out of 112 million, counted with the quality used before 2027-01-02.
- The game: menus, play, sound, saves, pause, and coming back from another app.
- Touch controls, with an editor for their place, size and opacity, and Bluetooth controllers (tried with a DualShock).
- Starting in the language of the phone (only tried in Spanish), and installing a new version over the old one.
- A screen of 20:9, 60 frames per second (30, 90 and 120 can be chosen), the size of the interface, and exporting and importing the saves.
- The saves in the files app of Android: seeing them and copying one. Also on an emulator with Android 14.

## Not tested

- **Any other phone.** Adreno and Xclipse GPUs above all, and phones that read BC7 textures, where these are left as they are. Some maker could forbid loading a library from the data of the app.
- The game from start to finish.
- Screens that are not 20:9, a game on an SD card, and little free space.
- RecompLauncher: installing and opening the app from it, and its cloud saves. A copy put back while the game is still open behind would be lost at the next save, and so would one put back after Android ended the game in the middle of saving.
- Updating the app when its converter changes: it should convert again, without copying.

## Ideas

- Reading a `.nup`, a package without encryption. It needs a zstd decoder, and joining the game with its update.
- Larger text, above all that of the boons.
- Measuring the battery, and pre-rotation of the swapchain.
