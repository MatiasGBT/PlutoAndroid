"""Packs the synthetic ELF linked with guest.ld as an uncompressed NSO."""
import hashlib
import struct


def convert(elf, is_data):
    """`is_data(name)`: which imports are data; the rest are marked as functions.

    The linker leaves undefined symbols without a type, but real NSOs do have it and the
    recompiler depends on it.
    """
    shoff = struct.unpack_from("<Q", elf, 40)[0]
    count, strings_index = struct.unpack_from("<2H", elf, 60)
    headers = [struct.unpack_from("<IIQQQQIIQQ", elf, shoff + i * 64) for i in range(count)]
    names_at = headers[strings_index][4]
    sections, image = {}, bytearray()
    for name, kind, flags, addr, off, size, *_ in headers:
        start = names_at + name
        sections[elf[start:elf.index(b"\0", start)].decode()] = (addr, size)
        if flags & 2 and kind != 8 and size:
            image = image.ljust(max(len(image), addr + size), b"\0")
            image[addr:addr + size] = elf[off:off + size]

    sym_at, sym_size = sections[".dynsym"]
    str_at = sections[".dynstr"][0]
    for at in range(sym_at + 24, sym_at + sym_size, 24):
        name, info, _, section = struct.unpack_from("<IBBH", image, at)
        start = str_at + name
        text = image[start:image.index(b"\0", start)].decode()
        if not section and not info & 15 and info >> 4 != 2:
            image[at + 4] = info & 0xF0 | (1 if is_data(text) else 2)

    ro, data = sections[".rodata"][0], sections[".data"][0]
    ro_end = max(a + s for a, s in sections.values() if a and a < data)
    bss_at, bss_size = sections[".bss"]
    parts = ((0, bytes(image[:max(a + s for a, s in sections.values() if a < ro)])),
             (ro, bytes(image[ro:ro_end])), (data, bytes(image[data:])))
    head = bytearray(0x100)
    struct.pack_into("<4sIII", head, 0, b"NSO0", 0, 0, 0x38)
    struct.pack_into("<I", head, 0x3C, bss_at + bss_size - len(image))
    struct.pack_into("<I", head, 0x9C, sym_size)
    body = b""
    for i, (addr, blob) in enumerate(parts):
        struct.pack_into("<3I", head, 0x10 + i * 16, 0x100 + len(body), addr, len(blob))
        struct.pack_into("<I", head, 0x60 + i * 4, len(blob))
        head[0xA0 + i * 32:0xC0 + i * 32] = hashlib.sha256(blob).digest()
        body += blob
    return bytes(head) + body
