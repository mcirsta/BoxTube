// Runs the native harness's player-cached scenario on the files lazy-check.mjs wrote and tabulates time and memory.
// Usage: node harness/slicer/measure.mjs [--exe build/harness/bt-quickjs-ng-x86.exe] [--dir build/work/slices] [--out results/<date>/player-slices.jsonl]
import { readdirSync, appendFileSync, mkdirSync } from "node:fs";
import { execFileSync } from "node:child_process";
import { join, dirname } from "node:path";
import { ROOT } from "../ref/net.mjs";

const args = process.argv.slice(2), arg = (k, d) => { const i = args.indexOf("--" + k); return i >= 0 ? args[i + 1] : d; };
const exe = arg("exe", "build/harness/bt-quickjs-ng-x86.exe"), dir = arg("dir", "build/work/slices"), out = arg("out", null);
const KINDS = ["full.pre", "lazy", "trim", "slim"];
const players = readdirSync(join(ROOT, dir)).filter((f) => f.endsWith(".slim.js")).map((f) => f.replace(".slim.js", ""));
if (out) mkdirSync(dirname(join(ROOT, out)), { recursive: true });
console.log(`engine: ${exe}`);
console.log("| player | file | bytes of JS | load ms | first n ms | warm n ms | peak private MB | heap after load MB | same answers as full |");
console.log("|---|---|---|---|---|---|---|---|---|");
for (const p of players) {
  let ref = null;
  for (const k of KINDS) {
    const rel = `${dir}/${p}.${k}.js`; let rows = [], err = null;
    try { rows = execFileSync(join(ROOT, exe), ["player-cached", rel], { cwd: ROOT, encoding: "utf8", maxBuffer: 1 << 26, timeout: 120000 }).split("\n").filter((l) => l.startsWith("{")).map((l) => JSON.parse(l)); }
    catch (e) { err = String(e.message || e).split("\n")[0].slice(0, 120); rows = String(e.stdout || "").split("\n").filter((l) => l.startsWith("{")).map((l) => { try { return JSON.parse(l); } catch { return null; } }).filter(Boolean); }
    const st = (n) => rows.find((r) => r.stage === n) || {};
    const answers = JSON.stringify([st("n_first").value, st("sig").value, st("n_x100").value]);
    const okAll = rows.length > 0 && rows.every((r) => r.ok) && !err;
    if (k === "full.pre") ref = okAll ? answers : null;
    const peak = Math.max(0, ...rows.filter((r) => r.stage !== "after_destroy").map((r) => r.peak_private_kb || 0));
    const rec = { engine: st("load").engine, arch: st("load").arch, player: p, file: k, bytes: st("load").bytes ?? null, load_ms: st("load").wall_ms, n_first_ms: st("n_first").wall_ms, n_warm_ms: st("n_warm").wall_ms, peak_private_kb: peak, heap_after_load_kb: st("load").heap_used_kb, ok: okAll, same_as_full: okAll && ref !== null && answers === ref, error: err || (rows.find((r) => !r.ok) || {}).value || null };
    if (out) appendFileSync(join(ROOT, out), JSON.stringify(rec) + "\n");
    const f1 = (v) => (typeof v === "number" ? v.toFixed(1) : "-");
    console.log(`| ${p.replace("player-", "")} | ${k} | ${rec.bytes ?? "-"} | ${f1(rec.load_ms)} | ${f1(rec.n_first_ms)} | ${f1(rec.n_warm_ms)} | ${f1(peak / 1024)} | ${f1(rec.heap_after_load_kb / 1024)} | ${rec.ok ? (rec.same_as_full ? "yes" : k === "full.pre" ? "(reference)" : "NO") : "FAILED " + String(rec.error).slice(0, 80)} |`);
  }
}
