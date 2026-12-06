// Captures the real workloads used by every engine test:
//   - current YouTube player JS (several variants) + one older player from the EJS test list
//   - a BotGuard challenge (interpreter JS + bytecode program) from the YouTube jnn endpoint
// Writes fixtures/<date>/... and fixtures/manifest.json (URLs, sha256, sizes, timestamps).
// Usage: node scripts/capture-fixtures.mjs [--old-player <id>]
import { createHash } from "node:crypto";
import { mkdirSync, writeFileSync, existsSync, readFileSync } from "node:fs";
import { join, dirname } from "node:path";
import { fileURLToPath } from "node:url";

const ROOT = join(dirname(fileURLToPath(import.meta.url)), "..");
const UA =
  "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36";
const REQUEST_KEY = "O43z0dpjhgX20SCx4KAo"; // YouTube web BotGuard request key (from BgUtils)
const GOOG_API_KEY = "AIzaSyDyT5W0Jh49F30Pqqtyfdf7pDLFKLJoAnw";

const VARIANTS = {
  main: "player_ias.vflset/en_US/base.js",
  es6: "player_es6.vflset/en_US/base.js",
  tv: "tv-player-ias.vflset/tv-player-ias.js",
  tv_es6: "tv-player-es6.vflset/tv-player-es6.js",
  tcl: "player_ias_tcl.vflset/en_US/base.js",
};

const sha256 = (buf) => createHash("sha256").update(buf).digest("hex");
const stamp = new Date().toISOString();
const day = stamp.slice(0, 10);
const outDir = join(ROOT, "fixtures", day);
mkdirSync(outDir, { recursive: true });

const manifestPath = join(ROOT, "fixtures", "manifest.json");
const manifest = existsSync(manifestPath)
  ? JSON.parse(readFileSync(manifestPath, "utf8"))
  : { entries: [] };

function record(kind, name, url, buf, extra = {}) {
  const rel = `fixtures/${day}/${name}`;
  writeFileSync(join(ROOT, rel), buf);
  const e = { kind, file: rel, url, acquired: stamp, bytes: buf.length, sha256: sha256(buf), ...extra };
  manifest.entries = manifest.entries.filter((x) => x.file !== rel);
  manifest.entries.push(e);
  console.log(`${kind.padEnd(10)} ${String(buf.length).padStart(8)}  ${rel}`);
  return e;
}

async function get(url, init = {}) {
  const r = await fetch(url, { ...init, headers: { "user-agent": UA, ...(init.headers || {}) } });
  if (!r.ok) throw new Error(`${r.status} ${url}`);
  return Buffer.from(await r.arrayBuffer());
}

// --- player ---------------------------------------------------------------
const iframeApi = (await get("https://www.youtube.com/iframe_api")).toString("utf8");
const m = iframeApi.match(/\/s\/player\/([0-9a-f]{8})\//) || iframeApi.match(/player\\?\/([0-9a-f]{8})\\?\//);
if (!m) throw new Error("could not find player id in iframe_api");
const currentId = m[1];
console.log("current player id:", currentId);

const oldIdx = process.argv.indexOf("--old-player");
const ids = [currentId];
if (oldIdx > 0) ids.push(process.argv[oldIdx + 1]);

for (const id of ids) {
  for (const [variant, path] of Object.entries(VARIANTS)) {
    const url = `https://www.youtube.com/s/player/${id}/${path}`;
    try {
      const buf = await get(url);
      record("player", `player-${id}-${variant}.js`, url, buf, { playerId: id, variant });
    } catch (e) {
      console.log(`player ${id} ${variant}: ${e.message}`);
    }
  }
}

// --- BotGuard challenge ----------------------------------------------------
const descramble = (s) =>
  Buffer.from(Buffer.from(s, "base64").map((b) => (b + 97) & 0xff)).toString("utf8");

const url = "https://www.youtube.com/api/jnn/v1/Create";
const raw = await get(url, {
  method: "POST",
  headers: {
    "content-type": "application/json+protobuf",
    "x-goog-api-key": GOOG_API_KEY,
    "x-user-agent": "grpc-web-javascript/0.1",
  },
  body: JSON.stringify([REQUEST_KEY]),
});
record("bg-raw", "botguard-create-raw.json", url, raw, { requestKey: REQUEST_KEY });
const rawData = JSON.parse(raw.toString("utf8"));
let data = [];
if (rawData.length > 1 && typeof rawData[1] === "string") data = JSON.parse(descramble(rawData[1]));
else if (rawData.length && typeof rawData[0] === "object") data = rawData[0];
const [messageId, wrappedScript, wrappedUrl, interpreterHash, program, globalName] = data;
const pick = (a) => (Array.isArray(a) ? a.find((v) => v && typeof v === "string") : undefined);
let interpreterJs = pick(wrappedScript);
const interpreterUrl = pick(wrappedUrl);
if (!interpreterJs && interpreterUrl) {
  const u = interpreterUrl.startsWith("//") ? "https:" + interpreterUrl : interpreterUrl;
  interpreterJs = (await get(u)).toString("utf8");
}
if (!interpreterJs || !program) throw new Error("challenge incomplete");
record("bg-vm", "botguard-interpreter.js", interpreterUrl || url, Buffer.from(interpreterJs, "utf8"), {
  interpreterHash,
  globalName,
});
record(
  "bg-challenge",
  "botguard-challenge.json",
  url,
  Buffer.from(JSON.stringify({ messageId, interpreterHash, globalName, program, requestKey: REQUEST_KEY }), "utf8"),
  { interpreterHash, globalName, programChars: program.length },
);

manifest.updated = stamp;
writeFileSync(manifestPath, JSON.stringify(manifest, null, 2));
