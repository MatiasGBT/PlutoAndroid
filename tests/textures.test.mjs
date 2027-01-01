// Tests of the texture converter with synthetic data. Run by test_textures.py.
import assert from "node:assert/strict";
import crypto from "node:crypto";
import { test } from "node:test";
import { decodeBc7 } from "../tools/assets/bc7.mjs";
import { compress, decompress } from "../tools/assets/lz4.mjs";
import { textures } from "../tools/assets/textures.mjs";

test("LZ4 gives back what it compressed", () => {
  const noise = crypto.randomBytes(70000);
  for (const data of [Buffer.alloc(1), Buffer.alloc(13), Buffer.alloc(100000, 7), noise, Buffer.from("abcdefg".repeat(999)),
                      Buffer.concat([noise, Buffer.alloc(300), noise])]) {
    const packed = Buffer.from(compress(data)), out = Buffer.alloc(data.length);
    assert.equal(decompress(packed, out), data.length);
    assert.ok(out.equals(data));
  }
  assert.throws(() => decompress(Uint8Array.of(0x10, 1, 9, 0, 0), Buffer.alloc(99)));
});

// Checked against a hardware decoder with random blocks of every mode; the digest keeps that result.
test("BC7 decodes every mode", () => {
  const size = 1024, data = new Uint8Array(size * size);
  let state = 12345;
  for (let i = 0; i < data.length; i++) {
    state ^= state << 13, state ^= state >>> 17, state ^= state << 5;
    data[i] = state >>> 9;
  }
  for (let b = 0; b < data.length / 16; b++) {
    const mode = b % 9;
    data[b * 16] = mode === 8 ? 0 : data[b * 16] >> (mode + 1) << (mode + 1) | 1 << mode;
  }
  const digest = crypto.createHash("sha1").update(decodeBc7(data, size, size)).digest("hex");
  assert.equal(digest.slice(0, 12), "5f32297ffc2b");
});

const texture = (format, width, height, levels, size) => {
  const file = Buffer.alloc(30 + size);
  file.write("XNBw\x06", "latin1");
  [format, width, height, levels, size].forEach((v, i) => file.writeUInt32LE(v, 10 + i * 4));
  return file;
};

test("finds BC7 textures and rejects the ones it cannot replace", () => {
  const block = Buffer.concat([Buffer.alloc(7), texture(0, 4, 4, 1, 64), texture(28, 8, 4, 1, 32)]);
  assert.deepEqual(textures(block), [{ data: 7 + 94 + 30, width: 8, height: 4, size: 32 }]);
  for (const bad of [[28, 6, 4, 1, 32], [28, 8, 4, 2, 32], [28, 8, 4, 1, 16]]) assert.throws(() => textures(texture(...bad)));
});
