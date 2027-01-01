"""Widens the space main draws in, 1920x1080, for screens wider than 16:9.

main has that size as constants: each place that uses the width is here, by its offset in the NSO.
They belong to version 1.0.38233; with another one nothing is changed and it is an error. The files
of the interface have to match: see tools/assets/wide.py.
"""
import struct

NATIVE, HEIGHT = 1920, 1080
PIXELS = 720  # height of the image the game draws


def real(value):
    return struct.unpack("<I", struct.pack("<f", value))[0]


def move(register, value, wide=False):
    """movz"""
    return (0xD2800000 if wide else 0x52800000) | value << 5 | register


def width_for(screen_width, screen_height):
    """Width of the space of the game, whose height is 1080, for a screen of that size: the nearest one
    that can be written in main and is not wider. Patches.java has the same."""
    width = min(1080 * max(screen_width, screen_height) // min(screen_width, screen_height), 3984)
    while width > 1920 and width % (24 if width < 2048 else 48):
        width -= 1
    return max(width, 1920)


def patches(width):
    """(offset, word that has to be there, new word)"""
    pixels = width * PIXELS // HEIGHT
    top = real(width) >> 16
    # Constants that hold the width as a float. Everything that loads them deals with the screen.
    yield 0x6A1F5C, real(NATIVE), real(width)
    yield 0x6A1ECC, real(-NATIVE), real(-width)
    yield 0x6A1E18, real(NATIVE / 2), real(width / 2)
    yield 0x6A20D0, real(2 / NATIVE), real(2 / width)
    # movz wN, #0x44f0, lsl #16
    for at, register in ((0x364948, 9), (0x38A788, 8)):
        yield at, 0x52A00000 | 0x44F0 << 5 | register, 0x52A00000 | top << 5 | register
    # orr wN, wzr, #0x780. Only these three are the width; the others are the size of a structure.
    for at, register in ((0x416EA8, 9), (0x4172A4, 10), (0x417C18, 8)):
        yield at, 0x321907E0 | 3 << 10 | register, move(register, width)
    # The camera has a width of its own, the upper half of x8 here. Things out of it are not drawn.
    yield 0x5EC648, 0xB2590FE8, 0xD2C00000 | width << 5 | 8
    # The screen of the display settings, which the console hides: cbz to b, in both menus with it.
    yield 0x42FBE4, 0x340000E8, 0x14000007
    yield 0x44FBFC, 0x340000E8, 0x14000007
    # Choosing one of its rows only writes its two numbers before the start of the list, which the
    # runtime owns (game_menu.cpp): ldr x8, [x8, #0x200]; stp w20, w21, [x8, #-8]; b to the end.
    yield 0x44E50C, 0x90005508, 0xF9410108
    yield 0x44E510, 0xF9400017, 0x293F5514
    yield 0x44E514, 0xD00054F8, 0x1400017C
    # The main menu: the button to quit, which the console hides, stays: strb wzr, [x0, #0xc], and no call
    # to the method that disables it.
    yield 0x41F394, 0x39003015, 0x3900301F
    yield 0x41F39C, 0xD63F0100, 0xD503201F
    # That one and the one of the cross-saves only write a number for the runtime (game_menu.cpp), in an
    # option nothing uses: adrp x8, 0xeee000; mov w9, #number; str w9, [x8, #0xcb8]; ret.
    page = 0xEEE000 - 0x420000 >> 12
    for at, number, old in ((0x420370, 0x4801, (0xD10143FF, 0xA9034FF4, 0xA9047BFD, 0x910103FD)),
                            (0x4216D0, 0x4802, (0xD10143FF, 0xA901D7FF, 0xA9034FF4, 0xA9047BFD))):
        pages = page - (at - 0x420000 >> 12)
        new = 0x90000008 | (pages & 3) << 29 | pages >> 2 << 5, move(9, number), 0xB90CB909, 0xD65F03C0
        for i in range(4):
            yield at + 4 * i, old[i], new[i]
    # The size of the window, which is what the game draws.
    yield 0x2492D8, move(9, 1280, wide=True), move(9, pixels, wide=True)


def widen(image, width):
    """Changes `image`, a bytearray with the NSO, and returns the width in pixels."""
    if not NATIVE <= width <= 4000 or width % 6 or real(width) & 0xFFFF:
        raise ValueError(f"width {width}: it must be a multiple of 6 between {NATIVE} and 4000")
    for at, old, new in patches(width):
        found = struct.unpack_from("<I", image, at)[0] if at + 4 <= len(image) else None
        if found != old:
            raise ValueError(f"the width cannot be changed: this is not the known version of main ({at:#x})")
        struct.pack_into("<I", image, at, new)
    return width * PIXELS // HEIGHT
