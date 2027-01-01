// LZ4 block format, from its public description.

export function decompress(input, out) {
  let from = 0, to = 0;
  const length = (start) => {
    let total = start, byte;
    if (start === 15) do total += byte = input[from++]; while (byte === 255);
    return total;
  };
  while (from < input.length) {
    const token = input[from++], literals = length(token >> 4);
    if (from + literals > input.length || to + literals > out.length) throw new Error("LZ4: block out of bounds");
    out.set(input.subarray(from, from + literals), to);
    from += literals, to += literals;
    if (from >= input.length) break;
    const distance = input[from++] | input[from++] << 8, size = length(token & 15) + 4;
    if (!distance || distance > to || to + size > out.length) throw new Error("LZ4: invalid match");
    if (distance >= size) out.copyWithin(to, to - distance, to - distance + size);
    else for (let i = 0; i < size; i++) out[to + i] = out[to + i - distance];
    to += size;
  }
  return to;
}

// Greedy, with a table of the last position of each group of 4 bytes.
export function compress(input) {
  const size = input.length, out = Buffer.allocUnsafe(size + Math.ceil(size / 255) + 16);
  const words = new DataView(input.buffer, input.byteOffset, size), table = new Int32Array(1 << 16).fill(-1);
  let to = 0, start = 0, at = 0;
  const extended = (value) => {
    for (value -= 15; value >= 255; value -= 255) out[to++] = 255;
    out[to++] = value;
  };
  const sequence = (end, distance, match) => {
    const literals = end - start;
    out[to++] = Math.min(literals, 15) << 4 | (distance ? Math.min(match - 4, 15) : 0);
    if (literals >= 15) extended(literals);
    out.set(input.subarray(start, end), to);
    to += literals;
    if (!distance) return;
    out[to++] = distance & 255, out[to++] = distance >> 8;
    if (match - 4 >= 15) extended(match - 4);
  };
  // The format reserves the end: no match starts in the last 12 bytes or covers the last 5.
  for (let misses = 0; at < size - 12;) {
    const word = words.getUint32(at, true), slot = Math.imul(word, 2654435761) >>> 16, seen = table[slot];
    table[slot] = at;
    if (seen < 0 || at - seen > 65535 || words.getUint32(seen, true) !== word) {
      at += 1 + (misses++ >> 6);
      continue;
    }
    let match = 4;
    while (at + match < size - 5 && input[at + match] === input[seen + match]) match++;
    sequence(at, at - seen, match);
    start = at += match;
    misses = 0;
  }
  sequence(size, 0, 0);
  return out.subarray(0, to);
}
