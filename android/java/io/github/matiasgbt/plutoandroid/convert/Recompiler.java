package io.github.matiasgbt.plutoandroid.convert;

import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Paths;
import java.util.ArrayList;
import java.util.Collections;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

/**
 * Turns the main of the game into a library for Android, on the phone. It is tools/recomp/recomp.py,
 * where it is explained, in a language that Android has: both have to give the same bytes, and
 * tests/test_convert.py checks it.
 */
public final class Recompiler {
    private static final int BASE = 0x10000, PAGE = 0x1000, ABI_VERSION = 3, TP_SLOT = 16;
    private static final int ABS64 = 257, GLOB_DAT = 1025, JUMP_SLOT = 1026, RELATIVE = 1027;
    private static final int OBJECT = 1, FUNCTION = 2, READ = 4, WRITE = 2, EXEC = 1;

    private static final class Strings {
        final ByteArrayOutputStream blob = new ByteArrayOutputStream();
        final Map<String, Integer> known = new HashMap<>();

        Strings() {
            blob.write(0);
            known.put("", 0);
        }

        int add(String s) {
            Integer at = known.get(s);
            if (at != null) return at;
            known.put(s, blob.size());
            byte[] bytes = s.getBytes(StandardCharsets.UTF_8);
            blob.write(bytes, 0, bytes.length);
            blob.write(0);
            return known.get(s);
        }
    }

    private static final class Reloc {
        final long offset, addend;
        final int kind;
        final String symbol;  // null if it has none

        Reloc(long offset, String symbol, int kind, long addend) {
            this.offset = offset;
            this.symbol = symbol;
            this.kind = kind;
            this.addend = addend;
        }
    }

    private static final class Segment {
        final long address, memory;
        final byte[] bytes;
        final int flags;

        Segment(long address, byte[] bytes, long memory, int flags) {
            this.address = address;
            this.bytes = bytes;
            this.memory = memory;
            this.flags = flags;
        }
    }

    private final Nso nso;
    private final ByteBuffer image;
    private final Strings strings = new Strings();
    private final List<String> names = new ArrayList<>();
    private final Map<String, Integer> index = new HashMap<>();
    private final ByteArrayOutputStream symbols = new ByteArrayOutputStream();

    private Recompiler(byte[] file) throws ConvertException {
        nso = new Nso(file);
        image = nso.image;
        symbols.write(new byte[24], 0, 24);
        names.add("");
    }

    /** Whether that file is the main of the version this works with. */
    public static boolean isKnownVersion(byte[] file) throws ConvertException {
        return Patches.known(new Nso(file).image);
    }

    /** Width of the space of the game, for a height of 1080, for a screen of that size. */
    public static int widthFor(int screenWidth, int screenHeight) {
        return Patches.widthFor(screenWidth, screenHeight);
    }

    public static byte[] recompile(byte[] file, String soname, int width) throws ConvertException {
        return new Recompiler(file).run(soname, width);
    }

    private static long align(long n, int to) {
        return (n + to - 1) & -to;
    }

    private static int jump(long from, long to) throws ConvertException {
        long delta = to - from;
        if ((delta & 3) != 0 || delta < -(1 << 27) || delta >= 1 << 27) throw new ConvertException("branch out of range: 0x" + Long.toHexString(from));
        return 0x14000000 | (int) (delta >> 2) & 0x3FFFFFF;
    }

    private static int load(int to, int from, int offset) {
        return 0xF9400000 | offset / 8 << 10 | from << 5 | to;
    }

    private static int hash(String name) {
        long h = 0;
        for (byte c : name.getBytes(StandardCharsets.UTF_8)) {
            h = (h << 4) + (c & 255);
            long g = h & 0xF0000000L;
            h = (h ^ g >> 24) & ~g & 0xFFFFFFFFL;
        }
        return (int) h;
    }

    private static ByteBuffer buffer(long size) {
        return Nso.little(new byte[(int) size]);
    }

    private void addSymbol(String name, int type, int section, long value, long size, int bind) {
        index.put(name, names.size());
        names.add(name);
        ByteBuffer out = buffer(24);
        out.putInt(strings.add(name)).put((byte) (bind << 4 | type)).put((byte) 0).putShort((short) section).putLong(value).putLong(size);
        symbols.write(out.array(), 0, 24);
    }

    private boolean inData(long offset) {
        return offset >= nso.start[Nso.DATA] && offset + 8 <= (long) nso.start[Nso.DATA] + nso.size[Nso.DATA];
    }

    private boolean inImage(long offset, int size) {
        for (int i = 0; i < 3; i++)
            if (nso.start[i] <= offset && offset + size <= (long) nso.start[i] + nso.size[i]) return true;
        return false;
    }

    /** The places of `mrs xN, tpidr_el0`; fails if there is something it cannot convert. */
    private List<Integer> tlsSites() throws ConvertException {
        List<Integer> sites = new ArrayList<>();
        int from = nso.start[Nso.TEXT];
        for (int at = from; at + 4 <= from + nso.size[Nso.TEXT]; at += 4) {
            int word = image.getInt(at);
            if (word >>> 25 != 0x6A) continue;
            boolean good = true;
            if ((word & 0xFFE0001F) == 0xD4000001) good = false;  // svc
            else if ((word & 0xFFD00000) == 0xD5100000) {
                boolean read = (word >> 21 & 1) != 0;
                switch (word >> 5 & 0x7FFF) {  // op0 (its low bit), op1, CRn, CRm, op2
                    case 0x5E82: good = read; if (read) sites.add(at); break;  // tpidr_el0
                    case 0x5A10: case 0x5A20: case 0x5A21: break;              // nzcv, fpcr, fpsr
                    case 0x5801: case 0x5807:                                  // ctr, dczid
                    case 0x5F00: case 0x5F02: good = read; break;              // cntfrq, cntvct
                    default: good = false;
                }
            }
            if (!good) throw new ConvertException("instruction without a conversion at 0x" + Integer.toHexString(at));
        }
        return sites;
    }

    private byte[] run(String soname, int width) throws ConvertException {
        try {
            return convert(soname, width);
        } catch (IndexOutOfBoundsException e) {
            throw new ConvertException("damaged file");
        }
    }

    private byte[] convert(String soname, int width) throws ConvertException {
        int screenWidth = width == Patches.NATIVE ? Patches.PIXELS * 16 / 9 : Patches.widen(image, width);
        int mod = image.getInt(nso.start[Nso.TEXT] + 4);
        int bssStart = mod + image.getInt(mod + 8), bssEnd = mod + image.getInt(mod + 12), ehStart = mod + image.getInt(mod + 16);
        int dataStart = nso.start[Nso.DATA];
        long gameEnd = Math.max(bssEnd, (long) dataStart + nso.size[Nso.DATA] + nso.bssSize);

        List<String> functions = new ArrayList<>();
        Map<String, Integer> functionAt = new HashMap<>();
        List<Reloc> relocs = new ArrayList<>(), fixups = new ArrayList<>();
        for (Nso.Relocation r : nso.relocations) {
            if (!inData(r.offset)) throw new ConvertException("relocation outside of data");
            if (r.kind == RELATIVE) {
                relocs.add(new Reloc(r.offset + BASE, null, RELATIVE, r.addend + BASE));
                continue;
            }
            if (r.kind != ABS64 && r.kind != GLOB_DAT && r.kind != JUMP_SLOT) throw new ConvertException("unknown relocation type: " + r.kind);
            if (r.symbol <= 0 || r.symbol >= nso.symbols.size()) throw new ConvertException("relocation without a valid symbol");
            Nso.Symbol s = nso.symbols.get(r.symbol);
            if (s.defined) {
                relocs.add(new Reloc(r.offset + BASE, null, RELATIVE, s.value + r.addend + BASE));
                continue;
            }
            String name = "hle_" + s.name;
            if (s.type == FUNCTION || r.kind == JUMP_SLOT) {
                if (r.addend != 0) throw new ConvertException("function import with an offset: " + s.name);
                if (functionAt.putIfAbsent(name, functions.size()) == null) functions.add(name);
                fixups.add(new Reloc(r.offset, name, 0, 0));
            } else {
                if (!index.containsKey(name)) addSymbol(name, s.type, 0, 0, 0, s.bind);
                relocs.add(new Reloc(r.offset + BASE, name, ABS64, r.addend));
            }
        }
        for (String name : functions) {
            if (index.containsKey(name)) throw new ConvertException("import used both as a function and as data: " + name);
            addSymbol(name, FUNCTION, 0, 0, 0, 1);
        }

        // Trampolines, right after the bss.
        List<Integer> sites = tlsSites();
        long codeAt = align(BASE + gameEnd, PAGE);
        boolean aims = Patches.known(image);
        long codeSize = sites.size() * 12L + functions.size() * 24L + (aims ? Patches.AIM_WORDS * 4 : 0);
        long slotsAt = align(codeAt + codeSize, PAGE);
        ByteBuffer code = buffer(codeSize);
        for (int site : sites) {
            long at = codeAt + code.position();
            int register = image.getInt(site) & 31;
            if (register == 31) throw new ConvertException("mrs on xzr");
            code.putInt(0xD53BD040 | register).putInt(load(register, register, TP_SLOT)).putInt(jump(at + 8, site + BASE + 4L));
            image.putInt(site, jump(site + (long) BASE, at));
        }
        Map<String, Long> stubs = new HashMap<>();
        for (int i = 0; i < functions.size(); i++) {
            long at = codeAt + code.position(), slot = slotsAt + i * 8L;
            stubs.put(functions.get(i), at);
            code.putInt(Patches.adrp(16, at, slot)).putInt(load(16, 16, (int) (slot & 0xFFF))).putInt(0xD53BD051)
                .putInt(load(17, 17, TP_SLOT)).putInt(load(18, 17, 0)).putInt(0xD61F0200);
            relocs.add(new Reloc(slot, functions.get(i), ABS64, 0));
        }
        for (Reloc f : fixups) relocs.add(new Reloc(f.offset + BASE, null, RELATIVE, stubs.get(f.symbol)));
        if (aims) for (int word : Patches.aim(image, (int) (codeAt + code.position() - BASE))) code.putInt(word);

        // Data for the runtime; offsets from game_image.
        long[] values = {ABI_VERSION, gameEnd, nso.size[Nso.TEXT], nso.start[Nso.RODATA], nso.size[Nso.RODATA], dataStart,
                         bssStart, bssEnd, nso.dyn(12), nso.dyn(13), nso.dyn(25), nso.dyn(27) / 8, nso.dyn(26), nso.dyn(28) / 8,
                         functions.size(), sites.size(), codeAt + sites.size() * 12L - BASE, slotsAt - BASE, screenWidth};
        ByteBuffer info = buffer(values.length * 8L);
        for (long value : values) info.putLong(value);
        long infoAt = align(slotsAt + functions.size() * 8L, 16);

        addSymbol("game_image", OBJECT, 1, BASE, gameEnd, 1);
        addSymbol("game_recomp_info", OBJECT, 1, infoAt, info.capacity(), 1);
        for (Nso.Symbol s : nso.symbols)
            if (s.defined && !s.name.isEmpty() && !index.containsKey("game_" + s.name)) addSymbol("game_" + s.name, s.type, 1, s.value + BASE, s.size, 1);

        int sonameAt = strings.add(soname), neededAt = strings.add("libruntime.so");
        long dynamicAt = align(infoAt + info.capacity(), 16);
        long[][] tags = new long[12][];
        long readOnlyAt = align(dynamicAt + tags.length * 16L, PAGE);

        int count = names.size(), buckets = Math.max(1, count / 2);
        int[] heads = new int[buckets], chain = new int[count];
        for (int i = 1; i < count; i++) {
            int b = Integer.remainderUnsigned(hash(names.get(i)), buckets);
            chain[i] = heads[b];
            heads[b] = i;
        }
        ByteBuffer hashes = buffer((2L + buckets + count) * 4);
        hashes.putInt(buckets).putInt(count);
        for (int head : heads) hashes.putInt(head);
        for (int next : chain) hashes.putInt(next);
        Collections.sort(relocs, (a, b) -> {
            int first = Boolean.compare(a.kind != RELATIVE, b.kind != RELATIVE);
            return first != 0 ? first : Long.compare(a.offset, b.offset);
        });
        ByteBuffer rela = buffer(relocs.size() * 24L);
        for (Reloc r : relocs) rela.putLong(r.offset).putInt(r.kind).putInt(r.symbol == null ? 0 : index.get(r.symbol)).putLong(r.addend);

        byte[][] tables = {symbols.toByteArray(), rela.array(), hashes.array(), strings.blob.toByteArray()};
        long[] at = new long[4];
        ByteArrayOutputStream readOnly = new ByteArrayOutputStream();
        for (int i = 0; i < 4; i++) {
            pad(readOnly, 8);
            at[i] = readOnlyAt + readOnly.size();
            readOnly.write(tables[i], 0, tables[i].length);
        }
        tags = new long[][] {{1, neededAt}, {14, sonameAt}, {4, at[2]}, {5, at[3]}, {6, at[0]}, {10, tables[3].length}, {11, 24},
                             {7, at[1]}, {8, tables[1].length}, {9, 24}, {24, 0}, {0, 0}};
        ByteBuffer writable = buffer(dynamicAt + tags.length * 16L - slotsAt);
        writable.position((int) (infoAt - slotsAt));
        writable.put(info.array());
        writable.position((int) (dynamicAt - slotsAt));
        for (long[] tag : tags) writable.putLong(tag[0]).putLong(tag[1]);

        List<Segment> loads = new ArrayList<>();
        int[] permissions = {READ | EXEC, READ, READ | WRITE};
        for (int i = 0; i < 3; i++) {
            if (nso.start[i] % PAGE != 0) throw new ConvertException("segment " + Nso.NAMES[i] + " is not aligned");
            byte[] bytes = new byte[nso.size[i]];
            System.arraycopy(image.array(), nso.start[i], bytes, 0, bytes.length);
            loads.add(new Segment(nso.start[i] + (long) BASE, bytes, i == Nso.DATA ? gameEnd - nso.start[i] : bytes.length, permissions[i]));
        }
        if (codeSize > 0) loads.add(new Segment(codeAt, code.array(), codeSize, READ | EXEC));
        loads.add(new Segment(slotsAt, writable.array(), writable.capacity(), READ | WRITE));
        loads.add(new Segment(readOnlyAt, readOnly.toByteArray(), readOnly.size(), READ));
        for (int i = 1; i < loads.size(); i++)
            if (align(loads.get(i - 1).address + loads.get(i - 1).memory, PAGE) > loads.get(i).address) throw new ConvertException("segments overlap");

        long ehSize = 0;
        if (ehStart > mod && inImage(ehStart, 12)) {
            if (image.getInt(ehStart) != 0x3B031B01) throw new ConvertException("eh_frame_hdr with an unexpected format");
            ehSize = 12 + image.getInt(ehStart + 8) * 8L;
        }

        int headers = 1 + 1 + loads.size() + 2 + (ehSize > 0 ? 1 : 0);
        int headSize = 64 + headers * 56;
        ByteArrayOutputStream out = new ByteArrayOutputStream();
        out.write(new byte[headSize], 0, headSize);
        long[] positions = new long[loads.size()];
        ByteBuffer table = buffer(headers * 56L);
        header(table, 6, READ, 64, 64, headers * 56L, headers * 56L, 8);
        header(table, 1, READ, 0, 0, headSize, headSize, PAGE);
        for (int i = 0; i < loads.size(); i++) {
            Segment s = loads.get(i);
            pad(out, PAGE);
            positions[i] = out.size();
            header(table, 1, s.flags, out.size(), s.address, s.bytes.length, s.memory, PAGE);
            out.write(s.bytes, 0, s.bytes.length);
        }
        header(table, 2, READ | WRITE, place(loads, positions, dynamicAt), dynamicAt, tags.length * 16L, tags.length * 16L, 8);
        header(table, 0x6474E551, READ | WRITE, 0, 0, 0, 0, 16);
        if (ehSize > 0) header(table, 0x6474E550, READ, place(loads, positions, ehStart + (long) BASE), ehStart + (long) BASE, ehSize, ehSize, 4);

        // bionic requires a section table that describes .dynamic and its .dynstr.
        Strings titles = new Strings();
        long text = nso.start[Nso.TEXT] + (long) BASE;
        long[][] sections = {
            {titles.add(".text"), 1, 6, text, place(loads, positions, text), nso.size[Nso.TEXT], 0, 0, 8, 0},
            {titles.add(".dynsym"), 11, 2, at[0], place(loads, positions, at[0]), count * 24L, 3, 1, 8, 24},
            {titles.add(".dynstr"), 3, 2, at[3], place(loads, positions, at[3]), tables[3].length, 0, 0, 8, 0},
            {titles.add(".dynamic"), 6, 3, dynamicAt, place(loads, positions, dynamicAt), tags.length * 16L, 3, 0, 8, 16},
            {titles.add(".shstrtab"), 3, 0, 0, out.size(), titles.blob.size(), 0, 0, 1, 0}};
        out.write(titles.blob.toByteArray(), 0, titles.blob.size());
        pad(out, 8);
        long sectionsAt = out.size();
        ByteBuffer list = buffer(64 * (sections.length + 1L));
        list.position(64);
        for (long[] s : sections)
            list.putInt((int) s[0]).putInt((int) s[1]).putLong(s[2]).putLong(s[3]).putLong(s[4]).putLong(s[5]).putInt((int) s[6])
                .putInt((int) s[7]).putLong(s[8]).putLong(s[9]);
        out.write(list.array(), 0, list.capacity());

        ByteBuffer elf = Nso.little(out.toByteArray());
        elf.putInt(0x464C457F).put((byte) 2).put((byte) 1).put((byte) 1);
        elf.position(16);
        elf.putShort((short) 3).putShort((short) 183).putInt(1).putLong(0).putLong(64).putLong(sectionsAt).putInt(0).putShort((short) 64)
           .putShort((short) 56).putShort((short) headers).putShort((short) 64).putShort((short) (sections.length + 1)).putShort((short) sections.length);
        elf.put(table.array());
        return elf.array();
    }

    private static void pad(ByteArrayOutputStream out, int to) {
        while (out.size() % to != 0) out.write(0);
    }

    private static void header(ByteBuffer out, int type, int flags, long offset, long address, long file, long memory, long alignment) {
        out.putInt(type).putInt(flags).putLong(offset).putLong(address).putLong(address).putLong(file).putLong(memory).putLong(alignment);
    }

    /** Position in the file of an address. */
    private static long place(List<Segment> loads, long[] positions, long address) throws ConvertException {
        for (int i = 0; i < positions.length; i++) {
            Segment s = loads.get(i);
            if (s.address <= address && address < s.address + s.bytes.length) return positions[i] + address - s.address;
        }
        throw new ConvertException("address without a segment");
    }

    /** For the tests, on the PC: main, output and width. */
    public static void main(String[] args) throws IOException, ConvertException {
        Files.write(Paths.get(args[1]), recompile(Files.readAllBytes(Paths.get(args[0])), args[2], Integer.parseInt(args[3])));
    }
}
