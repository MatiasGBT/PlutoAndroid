// BC7 decoder, from the public description of the format (Khronos Data Format Specification).

// Subset of each pixel in the 64 partitions of two subsets: bit i is pixel i.
const TWO = [
  0xcccc, 0x8888, 0xeeee, 0xecc8, 0xc880, 0xfeec, 0xfec8, 0xec80, 0xc800, 0xffec, 0xfe80, 0xe800, 0xffe8, 0xff00, 0xfff0, 0xf000,
  0xf710, 0x008e, 0x7100, 0x08ce, 0x008c, 0x7310, 0x3100, 0x8cce, 0x088c, 0x3110, 0x6666, 0x366c, 0x17e8, 0x0ff0, 0x718e, 0x399c,
  0xaaaa, 0xf0f0, 0x5a5a, 0x33cc, 0x3c3c, 0x55aa, 0x9696, 0xa55a, 0x73ce, 0x13c8, 0x324c, 0x3bdc, 0x6996, 0xc33c, 0x9966, 0x0660,
  0x0272, 0x04e4, 0x4e40, 0x2720, 0xc936, 0x936c, 0x39c6, 0x639c, 0x9336, 0x9cc6, 0x817e, 0xe718, 0xccf0, 0x0fcc, 0x7744, 0xee22,
];
// The same for three subsets, one digit per pixel.
const THREE = `
  0011001102212222 0001001122112221 0000200122112211 0222002200110111 0000000011221122 0011001100220022 0022002211111111 0011001122112211
  0000000011112222 0000111111112222 0000111122222222 0012001200120012 0112011201120112 0122012201220122 0011011211221222 0011200122002220
  0001001101121122 0111001120012200 0000112211221122 0022002200221111 0111011102220222 0001000122212221 0000001101220122 0000110022102210
  0122012200110000 0012001211222222 0110122112210110 0000011012211221 0022110211020022 0110011020022222 0011012201220011 0000200022112221
  0000000211221222 0222002200120011 0011001200220222 0120012001200120 0000111122220000 0120120120120120 0120201212010120 0011220011220011
  0011112222000011 0101010122222222 0000000021212121 0022112200221122 0022001100220011 0220122102201221 0101222222220101 0000212121212121
  0101010101012222 0222011102220111 0002111200021112 0000211221122112 0222011101110222 0002111211120002 0110011001102222 0000000021122112
  0110011022222222 0022001100110022 0022112211220022 0000000000002112 0002000100020001 0222122202221222 0101222222222222 0111201122012220`
  .trim().split(/\s+/);
const digits = (text) => text.trim().split(/\s+/).map(Number);
// Pixels, besides the first, whose index is stored with one bit less.
const ANCHOR_TWO = digits(`15 15 15 15 15 15 15 15 15 15 15 15 15 15 15 15 15 2 8 2 2 8 8 15 2 8 2 2 8 8 2 2
  15 15 6 8 2 8 15 15 2 8 2 2 2 15 15 6 6 2 6 8 15 15 2 2 15 15 15 15 15 2 2 15`);
const ANCHOR_THREE = [
  digits(`3 3 15 15 8 3 15 15 8 8 6 6 6 5 3 3 3 3 8 15 3 3 6 10 5 8 8 6 8 5 15 15
    8 15 3 5 6 10 8 15 15 3 15 5 15 15 15 15 3 15 5 5 5 8 5 10 5 10 8 13 15 12 3 3`),
  digits(`15 8 8 3 15 15 3 8 15 15 15 15 15 15 15 8 15 8 15 3 15 8 15 8 3 15 6 10 15 15 10 8
    15 3 15 10 10 8 9 10 6 15 8 15 3 6 6 8 15 3 15 15 15 15 15 15 15 15 15 15 3 15 15 8`),
];
const WEIGHTS = {
  2: Uint8Array.of(0, 21, 43, 64),
  3: Uint8Array.of(0, 9, 18, 27, 37, 46, 55, 64),
  4: Uint8Array.of(0, 4, 9, 13, 17, 21, 26, 30, 34, 38, 43, 47, 51, 55, 60, 64),
};
// subsets, partition bits, rotation bits, index selection bits, colour bits, alpha bits,
// p-bits (1: one per endpoint, 2: one per subset), index bits, second index bits
const MODES = [
  [3, 4, 0, 0, 4, 0, 1, 3, 0], [2, 6, 0, 0, 6, 0, 2, 3, 0], [3, 6, 0, 0, 5, 0, 0, 2, 0], [2, 6, 0, 0, 7, 0, 1, 2, 0],
  [1, 0, 2, 1, 5, 6, 0, 2, 3], [1, 0, 2, 0, 7, 8, 0, 2, 2], [1, 0, 0, 0, 7, 7, 1, 4, 0], [2, 6, 0, 0, 5, 5, 1, 2, 0],
];
// For each number of subsets and partition: the subset of every pixel and which ones are anchors.
const LAYOUT = [1, 2, 3].map((subsets) => Array.from({ length: 64 }, (_, p) => {
  const subset = new Uint8Array(16), anchor = new Uint8Array(16);
  anchor[0] = 1;
  for (let i = 0; i < 16; i++) subset[i] = subsets === 1 ? 0 : subsets === 2 ? (TWO[p] >> i) & 1 : +THREE[p][i];
  if (subsets === 2) anchor[ANCHOR_TWO[p]] = 1;
  if (subsets === 3) anchor[ANCHOR_THREE[0][p]] = anchor[ANCHOR_THREE[1][p]] = 1;
  return { subset, anchor };
}));

const words = new Uint32Array(5);  // the last one stays at 0
let position = 0;
function bits(count) {
  const word = position >> 5, shift = position & 31;
  position += count;
  let value = words[word] >>> shift;
  if (shift + count > 32) value |= words[word + 1] << (32 - shift);
  return value & ((1 << count) - 1);
}
const ends = new Uint8Array(24);  // subset * 8 + endpoint * 4 + channel
const first = new Uint8Array(16), second = new Uint8Array(16);

// Writes a 4x4 block as RGBA8 at out[at], with `stride` bytes per row.
function decodeBlock(input, from, out, at, stride) {
  for (let i = 0; i < 4; i++)
    words[i] = input[from + i * 4] | input[from + i * 4 + 1] << 8 | input[from + i * 4 + 2] << 16 | input[from + i * 4 + 3] << 24;
  let mode = 0;
  while (mode < 8 && !(input[from] >> mode & 1)) mode++;
  if (mode === 8) {  // reserved: transparent black
    for (let y = 0; y < 4; y++) out.fill(0, at + y * stride, at + y * stride + 16);
    return;
  }
  const [subsets, partitionBits, rotationBits, selectionBits, colour, alpha, shared, indexBits, secondBits] = MODES[mode];
  position = mode + 1;
  const { subset, anchor } = LAYOUT[subsets - 1][partitionBits ? bits(partitionBits) : 0];
  const rotation = rotationBits ? bits(rotationBits) : 0, selection = selectionBits ? bits(selectionBits) : 0;
  const total = subsets * 2, channels = alpha ? 4 : 3;
  for (let c = 0; c < channels; c++)
    for (let e = 0; e < total; e++) ends[e * 4 + c] = bits(c === 3 ? alpha : colour);
  let extra = 0;
  if (shared) {
    extra = 1;
    for (let e = 0; e < total; e++) {
      if (shared === 1 || !(e & 1)) var p = bits(1);
      for (let c = 0; c < channels; c++) ends[e * 4 + c] = ends[e * 4 + c] << 1 | p;
    }
  }
  for (let e = 0; e < total; e++) {
    for (let c = 0; c < channels; c++) {
      const size = (c === 3 ? alpha : colour) + extra, value = ends[e * 4 + c] << (8 - size);
      ends[e * 4 + c] = value | value >> size;
    }
    if (!alpha) ends[e * 4 + 3] = 255;
  }
  for (let i = 0; i < 16; i++) first[i] = bits(indexBits - anchor[i]);
  if (secondBits) for (let i = 0; i < 16; i++) second[i] = bits(secondBits - (i ? 0 : 1));
  const own = WEIGHTS[indexBits], other = secondBits ? WEIGHTS[secondBits] : own;
  for (let i = 0; i < 16; i++) {
    const a = own[first[i]], b = secondBits ? other[second[i]] : a;
    const colourWeight = selection ? b : a, alphaWeight = selection ? a : b;
    const base = subset[i] * 8, to = at + (i >> 2) * stride + (i & 3) * 4;
    for (let c = 0; c < 4; c++) {
      const w = c === 3 ? alphaWeight : colourWeight;
      out[to + c] = (ends[base + c] * (64 - w) + ends[base + 4 + c] * w + 32) >> 6;
    }
    if (rotation) {
      const swap = out[to + 3];
      out[to + 3] = out[to + rotation - 1];
      out[to + rotation - 1] = swap;
    }
  }
}

// Whole image, with sides that are multiples of 4, to RGBA8.
export function decodeBc7(input, width, height, out = new Uint8Array(width * height * 4)) {
  for (let y = 0, from = 0; y < height; y += 4)
    for (let x = 0; x < width; x += 4, from += 16) decodeBlock(input, from, out, (y * width + x) * 4, width * 4);
  return out;
}
