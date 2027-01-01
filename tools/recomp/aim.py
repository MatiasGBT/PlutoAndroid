"""Lets the right stick aim, so that aiming does not make the character walk.

main reads the left stick both to walk and to choose where an attack goes, and nothing in play reads
the right one. Here the places that aim take the right stick when it is pushed, and the left one
otherwise, as before. The one that walks is not touched. The offsets are those of version 1.0.38233.
"""
import struct

PAD = 0x23F54C8        # pointer to the state of the controller
RIGHT_X, RIGHT_Y = 0x1C, 0x24
DPAD = 0x3E3C50        # the direction of the d-pad, that main adds to the left stick of the handler
STICK = 0x58           # the left stick in that handler: x, y
# bl DPAD, with the handler in x0, just after loading its stick: one for each way of attacking.
ADDED = (0x5DAE7C, 0x5DB6B8, 0x5DC4C4, 0x5DC6D0)
WALKS = 0x5DD180       # the same call, for walking
DIRECT = 0x5DC640      # ldp s1, s0, [x20, #STICK], to look for a target
DIRECT_WORD = 0x2D4B0281


def branch(src, dst, link=False):
    return (0x94000000 if link else 0x14000000) | (dst - src) >> 2 & 0x3FFFFFF


def adrp(reg, src, dst):
    pages = (dst >> 12) - (src >> 12)
    return 0x90000000 | (pages & 3) << 29 | (pages >> 2 & 0x7FFFF) << 5 | reg


def applies(image):
    """Whether `image`, the NSO, is the known version of main."""
    if len(image) < WALKS + 4:
        return False
    word = lambda at: struct.unpack_from("<I", image, at)[0]  # noqa: E731
    return word(DIRECT) == DIRECT_WORD and all(word(at) == branch(at, DPAD, True) for at in (*ADDED, WALKS))


def push(at):
    """s2, s3 = right stick; the flags say `lt` if it is less than half way."""
    return [adrp(8, at, PAD),
            0xF9400108 | (PAD & 0xFFF) // 8 << 10,    # ldr x8, [x8, #PAD]
            0xBD400102 | RIGHT_X // 4 << 10,          # ldr s2, [x8, #RIGHT_X]
            0xBD400103 | RIGHT_Y // 4 << 10,          # ldr s3, [x8, #RIGHT_Y]
            0x1E220844,                               # fmul s4, s2, s2
            0x1F031064,                               # fmadd s4, s3, s3, s4
            0x1E2A1005,                               # fmov s5, #0.25
            0x1E252080]                               # fcmp s4, s5


def code(at):
    """The two routines, to be placed at `at`: (words, address of the second)."""
    first = push(at)
    first += [0x5400004A,                             # b.ge, over the next one
              branch(at + 4 * 9, DPAD),
              0x2D400400 | STICK // 4 << 15,          # ldp s0, s1, [x0, #STICK]
              0x1E203840,                             # fsub s0, s2, s0: main adds that stick
              0x1E213861,                             # fsub s1, s3, s1
              0xD65F03C0]
    second_at = at + 4 * len(first)
    second = push(second_at)
    second += [DIRECT_WORD,
               0x1E21AC41,                            # fcsel s1, s2, s1, ge
               0x1E20AC60,                            # fcsel s0, s3, s0, ge
               0xD65F03C0]
    return first + second, second_at


SIZE = 4 * len(code(0)[0])


def install(image, at):
    """Changes `image` to use the routines at `at`, an offset like the others, and returns them."""
    words, second = code(at)
    for site in ADDED:
        struct.pack_into("<I", image, site, branch(site, at, True))
    struct.pack_into("<I", image, DIRECT, branch(DIRECT, second, True))
    return words
