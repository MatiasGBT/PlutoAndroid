package io.github.matiasgbt.plutoandroid.convert;

import java.nio.ByteBuffer;

/**
 * The changes to main: aiming with the right stick, and a space wider than 16:9. Why each one is
 * there, and what it does, is in tools/recomp/aim.py and tools/recomp/wide.py: this has to give
 * the same bytes. The offsets are those of version 1.0.38233.
 */
final class Patches {
    static final int NATIVE = 1920, HEIGHT = 1080, PIXELS = 720;

    private static final int PAD = 0x23F54C8, RIGHT_X = 0x1C, RIGHT_Y = 0x24, DPAD = 0x3E3C50, STICK = 0x58;
    private static final int[] ADDED = {0x5DAE7C, 0x5DB6B8, 0x5DC4C4, 0x5DC6D0};
    private static final int WALKS = 0x5DD180, DIRECT = 0x5DC640, DIRECT_WORD = 0x2D4B0281;
    static final int AIM_WORDS = 26;

    static int branch(int from, int to, boolean link) {
        return (link ? 0x94000000 : 0x14000000) | (to - from) >> 2 & 0x3FFFFFF;
    }

    static int adrp(int register, long from, long to) {
        int pages = (int) ((to >> 12) - (from >> 12));
        return 0x90000000 | (pages & 3) << 29 | (pages >> 2 & 0x7FFFF) << 5 | register;
    }

    /** Whether it is the known version of main. */
    static boolean known(ByteBuffer image) {
        if (image.capacity() < WALKS + 4 || image.getInt(DIRECT) != DIRECT_WORD) return false;
        for (int at : ADDED) if (image.getInt(at) != branch(at, DPAD, true)) return false;
        return image.getInt(WALKS) == branch(WALKS, DPAD, true);
    }

    private static int push(int[] out, int n, int at) {
        int[] words = {adrp(8, at + 4 * n, PAD), 0xF9400108 | (PAD & 0xFFF) / 8 << 10, 0xBD400102 | RIGHT_X / 4 << 10,
                       0xBD400103 | RIGHT_Y / 4 << 10, 0x1E220844, 0x1F031064, 0x1E2A1005, 0x1E252080};
        System.arraycopy(words, 0, out, n, words.length);
        return n + words.length;
    }

    /** Changes main to use the two routines that go at `at`, and returns them. */
    static int[] aim(ByteBuffer image, int at) {
        int[] out = new int[AIM_WORDS];
        int n = push(out, 0, at);
        out[n++] = 0x5400004A;
        out[n] = branch(at + 4 * n, DPAD, false);
        n++;
        out[n++] = 0x2D400400 | STICK / 4 << 15;
        out[n++] = 0x1E203840;
        out[n++] = 0x1E213861;
        out[n++] = 0xD65F03C0;
        int second = at + 4 * n;
        n = push(out, n, at);
        out[n++] = DIRECT_WORD;
        out[n++] = 0x1E21AC41;
        out[n++] = 0x1E20AC60;
        out[n] = 0xD65F03C0;
        for (int site : ADDED) image.putInt(site, branch(site, at, true));
        image.putInt(DIRECT, branch(DIRECT, second, true));
        return out;
    }

    private static int real(double value) {
        return Float.floatToRawIntBits((float) value);
    }

    private static int move(int register, int value, boolean wide) {
        return (wide ? 0xD2800000 : 0x52800000) | value << 5 | register;
    }

    /** The widest space that can be written in main and fits in a screen of that size, up to 3984. */
    static int widthFor(int screenWidth, int screenHeight) {
        int width = Math.min(HEIGHT * Math.max(screenWidth, screenHeight) / Math.min(screenWidth, screenHeight), 3984);
        while (width > NATIVE && width % (width < 2048 ? 24 : 48) != 0) width--;
        return Math.max(width, NATIVE);
    }

    /** Changes main for a space of that width, and returns the width in pixels. */
    static int widen(ByteBuffer image, int width) throws ConvertException {
        if (width < NATIVE || width > 4000 || width % 6 != 0 || (real(width) & 0xFFFF) != 0)
            throw new ConvertException("width " + width + ": it must be a multiple of 6 between 1920 and 4000");
        int pixels = width * PIXELS / HEIGHT, top = real(width) >>> 16, page = 0xEEE000 - 0x420000 >> 12;
        int[][] changes = {
            {0x6A1F5C, real(NATIVE), real(width)},
            {0x6A1ECC, real(-NATIVE), real(-width)},
            {0x6A1E18, real(NATIVE / 2.0), real(width / 2.0)},
            {0x6A20D0, real(2.0 / NATIVE), real(2.0 / width)},
            {0x364948, 0x52A00000 | 0x44F0 << 5 | 9, 0x52A00000 | top << 5 | 9},
            {0x38A788, 0x52A00000 | 0x44F0 << 5 | 8, 0x52A00000 | top << 5 | 8},
            {0x416EA8, 0x321907E0 | 3 << 10 | 9, move(9, width, false)},
            {0x4172A4, 0x321907E0 | 3 << 10 | 10, move(10, width, false)},
            {0x417C18, 0x321907E0 | 3 << 10 | 8, move(8, width, false)},
            {0x5EC648, 0xB2590FE8, 0xD2C00000 | width << 5 | 8},
            {0x42FBE4, 0x340000E8, 0x14000007},
            {0x44FBFC, 0x340000E8, 0x14000007},
            {0x44E50C, 0x90005508, 0xF9410108},
            {0x44E510, 0xF9400017, 0x293F5514},
            {0x44E514, 0xD00054F8, 0x1400017C},
            {0x41F394, 0x39003015, 0x3900301F},
            {0x41F39C, 0xD63F0100, 0xD503201F},
            {0x420370, 0xD10143FF, button(page, 0x420370)}, {0x420374, 0xA9034FF4, move(9, 0x4801, false)},
            {0x420378, 0xA9047BFD, 0xB90CB909}, {0x42037C, 0x910103FD, 0xD65F03C0},
            {0x4216D0, 0xD10143FF, button(page, 0x4216D0)}, {0x4216D4, 0xA901D7FF, move(9, 0x4802, false)},
            {0x4216D8, 0xA9034FF4, 0xB90CB909}, {0x4216DC, 0xA9047BFD, 0xD65F03C0},
            {0x2492D8, move(9, 1280, true), move(9, pixels, true)},
        };
        for (int[] change : changes) {
            if (change[0] + 4 > image.capacity() || image.getInt(change[0]) != change[1])
                throw new ConvertException("the width cannot be changed: this is not the known version of main (0x" + Integer.toHexString(change[0]) + ")");
            image.putInt(change[0], change[2]);
        }
        return pixels;
    }

    private static int button(int page, int at) {
        int pages = page - (at - 0x420000 >> 12);
        return 0x90000008 | (pages & 3) << 29 | pages >> 2 << 5;
    }

    private Patches() {}
}
