// Draws app/icons/boxtube.svg (flat <polygon> shapes only) into the PNG sizes and the Windows .ico the apps use.
// Usage: tools/node/node scripts/make-icons.mjs        Writes app/icons/png/boxtube-<N>.png and app/icons/boxtube.ico.
// No libraries: each pixel is the average of 16x16 samples (4x4 from 128 px up), the shapes painted in order.
import fs from "node:fs";
import path from "node:path";
import zlib from "node:zlib";

const root = path.resolve(path.dirname(new URL(import.meta.url).pathname.replace(/^\/([A-Za-z]:)/, "$1")), "..");
const dir = path.join(root, "app", "icons");
const svg = fs.readFileSync(path.join(dir, "boxtube.svg"), "utf8");
const box = svg.match(/viewBox="0 0 ([\d.]+) ([\d.]+)"/);
const W = +box[1], H = +box[2];
const shapes = [...svg.matchAll(/<polygon points="([^"]+)" fill="#([0-9A-Fa-f]{6})"\/>/g)].map(m => ({
  pts: m[1].trim().split(/\s+/).map(p => p.split(",").map(Number)),
  rgb: [0, 2, 4].map(i => parseInt(m[2].substr(i, 2), 16)),
}));
if (!shapes.length) throw new Error("no polygons in boxtube.svg");

function inside(pts, x, y) {   // even-odd rule
  let c = false;
  for (let i = 0, j = pts.length - 1; i < pts.length; j = i++) {
    const [xi, yi] = pts[i], [xj, yj] = pts[j];
    if ((yi > y) !== (yj > y) && x < (xj - xi) * (y - yi) / (yj - yi) + xi) c = !c;
  }
  return c;
}

function render(size) {
  const S = size >= 128 ? 4 : 16, px = Buffer.alloc(size * size * 4);   // large sizes need fewer samples per pixel
  for (let y = 0; y < size; y++) for (let x = 0; x < size; x++) {
    let r = 0, g = 0, b = 0, a = 0;
    for (let sy = 0; sy < S; sy++) for (let sx = 0; sx < S; sx++) {
      const u = (x + (sx + 0.5) / S) * W / size, v = (y + (sy + 0.5) / S) * H / size;
      let hit = null;
      for (const s of shapes) if (inside(s.pts, u, v)) hit = s;   // the last shape on top
      if (hit) { r += hit.rgb[0]; g += hit.rgb[1]; b += hit.rgb[2]; a++; }
    }
    const o = (y * size + x) * 4;
    if (a) { px[o] = Math.round(r / a); px[o + 1] = Math.round(g / a); px[o + 2] = Math.round(b / a); px[o + 3] = Math.round(255 * a / (S * S)); }
  }
  return px;
}

const crcTable = Array.from({ length: 256 }, (_, n) => { let c = n; for (let k = 0; k < 8; k++) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1; return c >>> 0; });
function crc(buf) { let c = 0xffffffff; for (const b of buf) c = crcTable[(c ^ b) & 255] ^ (c >>> 8); return (c ^ 0xffffffff) >>> 0; }
function chunk(type, data) {
  const t = Buffer.from(type), len = Buffer.alloc(4), sum = Buffer.alloc(4);
  len.writeUInt32BE(data.length); sum.writeUInt32BE(crc(Buffer.concat([t, data])));
  return Buffer.concat([len, t, data, sum]);
}
function png(size, px) {
  const hdr = Buffer.alloc(13);
  hdr.writeUInt32BE(size, 0); hdr.writeUInt32BE(size, 4); hdr[8] = 8; hdr[9] = 6;   // 8-bit RGBA
  const raw = Buffer.alloc(size * (size * 4 + 1));
  for (let y = 0; y < size; y++) px.copy(raw, y * (size * 4 + 1) + 1, y * size * 4, (y + 1) * size * 4);
  return Buffer.concat([Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]), chunk("IHDR", hdr), chunk("IDAT", zlib.deflateSync(raw, { level: 9 })), chunk("IEND", Buffer.alloc(0))]);
}

const pngDir = path.join(dir, "png");
fs.mkdirSync(pngDir, { recursive: true });
const made = {};
for (const size of [16, 20, 24, 32, 40, 48, 64, 128, 256, 512]) {
  made[size] = png(size, render(size));
  fs.writeFileSync(path.join(pngDir, `boxtube-${size}.png`), made[size]);
}

// .ico with PNG entries (Windows Vista and later), the sizes Explorer, the taskbar and the title bar ask for
const icoSizes = [16, 20, 24, 32, 40, 48, 64, 256];
const head = Buffer.alloc(6 + 16 * icoSizes.length);
head.writeUInt16LE(0, 0); head.writeUInt16LE(1, 2); head.writeUInt16LE(icoSizes.length, 4);
let offset = head.length;
icoSizes.forEach((size, i) => {
  const e = 6 + 16 * i, data = made[size];
  head[e] = size >= 256 ? 0 : size; head[e + 1] = size >= 256 ? 0 : size;
  head.writeUInt16LE(1, e + 4); head.writeUInt16LE(32, e + 6);
  head.writeUInt32LE(data.length, e + 8); head.writeUInt32LE(offset, e + 12);
  offset += data.length;
});
fs.writeFileSync(path.join(dir, "boxtube.ico"), Buffer.concat([head, ...icoSizes.map(s => made[s])]));
console.log(`boxtube.ico (${icoSizes.join(", ")}) and ${Object.keys(made).length} PNGs in ${path.relative(root, dir)}`);
