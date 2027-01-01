package io.github.matiasgbt.plutoandroid.convert;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

/** NSO reader: segments, dynamic table, symbols and relocations. The same as tools/nso/nso.py. */
final class Nso {
    static final int TEXT = 0, RODATA = 1, DATA = 2;
    static final String[] NAMES = {"text", "rodata", "data"};

    static final class Symbol {
        String name;
        int type, bind;
        boolean defined;
        long value, size;
    }

    static final class Relocation {
        long offset, addend;
        int kind, symbol;
    }

    final int[] start = new int[3], size = new int[3];
    final int bssSize;
    final ByteBuffer image;
    final Map<Long, Long> dynamic = new HashMap<>();
    final List<Symbol> symbols = new ArrayList<>();
    final List<Relocation> relocations = new ArrayList<>();

    Nso(byte[] raw) throws ConvertException {
        ByteBuffer in = little(raw);
        if (raw.length < 0x100 || in.getInt(0) != 0x304F534E) throw new ConvertException("not an NSO (still encrypted, or another file?)");
        int flags = in.getInt(0xC);
        bssSize = in.getInt(0x3C);
        byte[][] blobs = new byte[3][];
        int end = 0;
        for (int i = 0; i < 3; i++) {
            int from = in.getInt(0x10 + i * 0x10);
            start[i] = in.getInt(0x14 + i * 0x10);
            size[i] = in.getInt(0x18 + i * 0x10);
            boolean compressed = (flags >> i & 1) != 0;
            int stored = compressed ? in.getInt(0x60 + i * 4) : size[i];
            if (from < 0 || stored < 0 || size[i] < 0 || start[i] < 0 || size[i] > 1 << 28 || start[i] > 1 << 28 || (long) from + stored > raw.length)
                throw new ConvertException(NAMES[i] + ": truncated segment");
            byte[] blob = Arrays.copyOfRange(raw, from, from + stored);
            if (compressed) blob = decompress(blob, size[i]);
            if ((flags >> (i + 3) & 1) != 0 && !Arrays.equals(sha256(blob), Arrays.copyOfRange(raw, 0xA0 + i * 0x20, 0xC0 + i * 0x20)))
                throw new ConvertException(NAMES[i] + ": the hash does not match");
            blobs[i] = blob;
            end = Math.max(end, start[i] + size[i]);
        }
        byte[] all = new byte[end];
        for (int i = 0; i < 3; i++) System.arraycopy(blobs[i], 0, all, start[i], size[i]);
        image = little(all);
        try {
            readTables(in.getInt(0x9C));
        } catch (IndexOutOfBoundsException e) {
            throw new ConvertException("address outside of the image");
        }
    }

    static ByteBuffer little(byte[] bytes) {
        return ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN);
    }

    private static byte[] sha256(byte[] data) {
        try {
            return MessageDigest.getInstance("SHA-256").digest(data);
        } catch (NoSuchAlgorithmException e) {
            throw new IllegalStateException(e);
        }
    }

    /** A raw LZ4 block, which has to give exactly `size` bytes. */
    static byte[] decompress(byte[] in, int size) throws ConvertException {
        byte[] out = new byte[size];
        int i = 0, o = 0;
        try {
            while (i < in.length) {
                int token = in[i++] & 255, length = token >> 4;
                if (length == 15) for (int b = 255; b == 255; length += b) b = in[i++] & 255;
                System.arraycopy(in, i, out, o, length);
                i += length;
                o += length;
                if (i == in.length) break;
                int offset = in[i] & 255 | (in[i + 1] & 255) << 8;
                i += 2;
                length = token & 15;
                if (length == 15) for (int b = 255; b == 255; length += b) b = in[i++] & 255;
                if (offset == 0 || offset > o) throw new ConvertException("LZ4: invalid offset");
                for (length += 4; length > 0; length--, o++) out[o] = out[o - offset];
            }
        } catch (IndexOutOfBoundsException e) {
            throw new ConvertException("LZ4: damaged block");
        }
        if (o != size) throw new ConvertException("LZ4: size " + o + ", expected " + size);
        return out;
    }

    long dyn(long tag) {
        return dynamic.getOrDefault(tag, 0L);
    }

    private int at(long offset) {
        if (offset < 0 || offset >= image.capacity()) throw new IndexOutOfBoundsException();
        return (int) offset;
    }

    private void readTables(int symbolBytes) throws ConvertException {
        int mod = at(image.getInt(start[TEXT] + 4));
        if (image.getInt(mod) != 0x30444F4D) throw new ConvertException("the MOD0 header is missing");
        for (int off = at(mod + image.getInt(mod + 4)); image.getLong(off) != 0; off += 16)
            dynamic.putIfAbsent(image.getLong(off), image.getLong(off + 8));
        if (dynamic.containsKey(6L) && dynamic.containsKey(5L)) {
            for (int i = 0, off = at(dyn(6)); i < symbolBytes / 24; i++, off += 24) {
                Symbol s = new Symbol();
                int from = at(dyn(5) + image.getInt(off)), to = from;
                while (image.get(to) != 0) to++;
                s.name = new String(image.array(), from, to - from, StandardCharsets.UTF_8);
                int info = image.get(off + 4) & 255;
                s.type = info & 15;
                s.bind = info >> 4;
                s.defined = image.getShort(off + 6) != 0;
                s.value = image.getLong(off + 8);
                s.size = image.getLong(off + 16);
                symbols.add(s);
            }
        }
        long[][] tables = {{7, 8}, {23, 2}};
        for (long[] table : tables) {
            if (!dynamic.containsKey(table[0])) continue;
            int off = at(dyn(table[0]));
            for (long i = dyn(table[1]) / 24; i > 0; i--, off += 24) {
                Relocation r = new Relocation();
                r.offset = image.getLong(off);
                r.kind = image.getInt(off + 8);
                r.symbol = image.getInt(off + 12);
                r.addend = image.getLong(off + 16);
                relocations.add(r);
            }
        }
    }
}
