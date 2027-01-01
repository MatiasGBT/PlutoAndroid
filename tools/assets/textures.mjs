// Converts the BC7 textures of the game to ASTC 4x4, which the Mali does have.
//
// Usage: node tools/assets/textures.mjs --astcenc EXE [--rom game/romfs] [--out build/textures]
//            [--quality medium] [--jobs 6] [--only NAME]
//
// Both formats store 4x4 pixels in 16 bytes, so each texture is replaced in place: headers,
// sizes and manifests stay the same, and the game still believes it is BC7. The runtime tells
// Vulkan the real format when it finds textures.astc in the RomFS folder; this writes it last.
import { execFile } from "node:child_process";
import fs from "node:fs";
import os from "node:os";
import path from "node:path";
import { promisify } from "node:util";
import v8 from "node:v8";
import { isMainThread, parentPort, Worker, workerData } from "node:worker_threads";
import { decodeBc7 } from "./bc7.mjs";
import { compress, decompress } from "./lz4.mjs";

// Node 26.15 compiles the LZ4 decoder wrong with Maglev: the output changes from run to run.
// It is why every block is also decompressed again and compared.
v8.setFlagsFromString("--no-maglev");

const BC7 = 28, HEADER = 30, MAX_BLOCK = 0x2000000;  // the game reads each block into 32 MiB
const PACKAGES = "Content/Win/Packages";

// Offset of the data and size of each BC7 texture of a block.
export function textures(block) {
  const found = [];
  for (let at = 0; (at = block.indexOf("XNBw\x06", at, "latin1")) >= 0; at++) {
    if (at + HEADER > block.length || block.readUInt32LE(at + 10) !== BC7) continue;
    const [width, height, levels, size] = [14, 18, 22, 26].map((o) => block.readUInt32LE(at + o));
    if (width % 4 || height % 4 || levels !== 1 || size !== width * height || at + HEADER + size > block.length)
      throw new Error(`unexpected BC7 texture: ${width}x${height}, ${levels} levels, ${size} bytes`);
    found.push({ data: at + HEADER, width, height, size });
  }
  return found;
}

// Uncompressed TGA with the first row on top.
function tga(rgba, width, height) {
  const file = Buffer.alloc(18 + rgba.length);
  file[2] = 2;
  file.writeUInt16LE(width, 12), file.writeUInt16LE(height, 14);
  file[16] = 32, file[17] = 0x28;
  for (let i = 0; i < rgba.length; i += 4) {
    file[18 + i] = rgba[i + 2], file[19 + i] = rgba[i + 1], file[20 + i] = rgba[i], file[21 + i] = rgba[i + 3];
  }
  return file;
}

async function encode(astcenc, quality, folder, texture, block) {
  const { data, width, height, size } = texture;
  const input = path.join(folder, "in.tga"), output = path.join(folder, "out.astc");
  fs.writeFileSync(input, tga(decodeBc7(block.subarray(data, data + size), width, height), width, height));
  await promisify(execFile)(astcenc, ["-cl", input, output, "4x4", `-${quality}`, "-decode_unorm8", "-j", "2", "-silent"]);
  const result = fs.readFileSync(output);
  if (result.readUInt32LE(0) !== 0x5ca1ab13 || result[4] !== 4 || result[5] !== 4 || result.length !== 16 + size ||
      result.readUIntLE(7, 3) !== width || result.readUIntLE(10, 3) !== height) throw new Error("unexpected astcenc output");
  result.copy(block, data, 16);
}

async function convert(from, to, { astcenc, quality, folder }) {
  const raw = fs.readFileSync(from), out = [raw.subarray(0, 4)], buffer = Buffer.alloc(MAX_BLOCK), again = Buffer.alloc(MAX_BLOCK);
  let count = 0;
  for (let at = 4; at < raw.length;) {
    const size = raw.readUInt32BE(at + 1);
    if (raw[at] !== 1 || at + 5 + size > raw.length) throw new Error(`unexpected block at ${at}`);
    const block = buffer.subarray(0, decompress(raw.subarray(at + 5, at + 5 + size), buffer));
    const found = textures(block);
    if (!found.length) out.push(raw.subarray(at, at + 5 + size));
    else {
      for (const texture of found) await encode(astcenc, quality, folder, texture, block);
      const packed = Buffer.from(compress(block)), head = Buffer.alloc(5);
      if (packed.length > MAX_BLOCK) throw new Error("a block does not fit in the game's buffer");
      if (decompress(packed, again) !== block.length || again.compare(block, 0, block.length, 0, block.length))
        throw new Error("LZ4: the result does not match");
      head[0] = 1, head.writeUInt32BE(packed.length, 1);
      out.push(head, packed);
    }
    count += found.length;
    at += 5 + size;
  }
  fs.mkdirSync(path.dirname(to), { recursive: true });
  fs.writeFileSync(to + ".part", Buffer.concat(out));
  fs.renameSync(to + ".part", to);
  return count;
}

function main() {
  const options = { rom: "game/romfs", out: "build/textures", quality: "medium", jobs: "6", only: "" };
  for (let i = 2; i < process.argv.length; i += 2) {
    const name = process.argv[i].slice(2);
    if (!["astcenc", ...Object.keys(options)].includes(name) || !process.argv[i + 1]) throw new Error(`unknown option: ${process.argv[i]}`);
    options[name] = process.argv[i + 1];
  }
  if (!fs.existsSync(options.astcenc ?? "")) throw new Error("--astcenc has to point to the program");
  const source = path.join(options.rom, PACKAGES), marker = path.join(options.out, "textures.astc");
  const files = fs.readdirSync(source, { recursive: true }).filter((f) => f.endsWith(".pkg") && f.includes(options.only))
    .map((name) => ({ name, size: fs.statSync(path.join(source, name)).size })).sort((a, b) => b.size - a.size);
  if (!files.length) throw new Error("there are no packages");
  fs.mkdirSync(options.out, { recursive: true });
  fs.rmSync(marker, { force: true });
  const start = Date.now(), queue = [...files];
  let total = 0, done = 0;
  for (let i = 0; i < Math.min(options.jobs, files.length); i++) {
    const folder = fs.mkdtempSync(path.join(os.tmpdir(), "textures-"));
    const worker = new Worker(new URL(import.meta.url), { workerData: { ...options, folder } });
    let current;
    const step = () => {
      if (!queue.length) return worker.postMessage(null);
      current = queue.shift();
      worker.postMessage([path.join(source, current.name), path.join(options.out, PACKAGES, current.name)]);
    };
    worker.on("message", (count) => {
      total += count, done++;
      console.log(`${done}/${files.length} ${current.name}: ${count} textures`);
      step();
    });
    worker.on("error", (error) => { console.error(`error: ${current?.name}: ${error.message}`); process.exit(1); });
    worker.on("exit", () => {
      fs.rmSync(folder, { recursive: true, force: true });
      if (done === files.length && !fs.existsSync(marker)) {
        if (!options.only) fs.writeFileSync(marker, "");
        console.log(`${total} textures in ${((Date.now() - start) / 1000).toFixed(0)} s`);
      }
    });
    step();
  }
}

if (!isMainThread) {
  parentPort.on("message", async (job) => {
    if (!job) return parentPort.close();
    parentPort.postMessage(await convert(...job, workerData));
  });
} else if (process.argv[1] && import.meta.filename === path.resolve(process.argv[1])) {
  try { main(); } catch (error) { console.error(`error: ${error.message}`); process.exit(1); }
}
