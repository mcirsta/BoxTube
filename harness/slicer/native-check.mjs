// Runs the native slicer (harness scenario player-slim) on the fixture players and checks that the lazy and slim
// files it writes are byte-identical to the ones the JavaScript prototype wrote (lazy-check.mjs, build/work/slices).
// Prints per-stage time and the process peak for the whole first-run flow, then the cached start (player-slim-cached).
// Usage: node harness/slicer/native-check.mjs [--exe build/harness/bt-quickjs-ng-x86.exe] [--out results/<date>/player-slim-native.jsonl] [player.js ...]
import { readFileSync, readdirSync, appendFileSync, mkdirSync, existsSync } from "node:fs";
import { execFileSync } from "node:child_process";
import { join, basename, dirname } from "node:path";
import { ROOT } from "../ref/net.mjs";

const args = process.argv.slice(2), arg = (k, d) => { const i = args.indexOf("--" + k); return i >= 0 ? args.splice(i, 2)[1] : d; };
const exe = arg("exe", "build/harness/bt-quickjs-ng-x86.exe"), out = arg("out", null), ref = arg("ref", "build/work/slices"), dir = "build/work/native-slices";
let files = args.filter((a) => !a.startsWith("--"));
if (!files.length) files = readdirSync(join(ROOT, "fixtures/2026-12-06")).filter((f) => /^player-.*\.js$/.test(f)).map((f) => "fixtures/2026-12-06/" + f);
mkdirSync(join(ROOT, dir), { recursive: true }); if (out) mkdirSync(dirname(join(ROOT, out)), { recursive: true });
const run = (argv) => { let txt; try { txt = execFileSync(join(ROOT, exe), argv, { cwd: ROOT, encoding: "utf8", maxBuffer: 1 << 26, timeout: 180000 }); } catch (e) { txt = String(e.stdout || ""); }
  return txt.split("\n").filter((l) => l.startsWith("{")).map((l) => JSON.parse(l)); };
const same = (a, b) => (existsSync(a) && existsSync(b) ? (readFileSync(a).equals(readFileSync(b)) ? "identical" : "DIFFERENT") : "missing");
const f1 = (v) => (typeof v === "number" ? v.toFixed(1) : "-");
console.log(`engine: ${exe}`);
console.log("| player | entry | scan ms | lazy emit ms | lazy load ms | record ms | slim emit ms | first run total ms | first run peak MB | lazy file vs prototype | slim file vs prototype | cached: boot+load ms | cached: first n ms | cached: peak MB | ok |");
console.log("|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|");
let bad = 0;
for (const f of files) {
  const name = basename(f, ".js"), prefix = `${dir}/${name}`;
  const rows = run(["player-slim", f, "--pre", prefix]);
  const st = (n, list = rows) => list.find((r) => r.stage === n) || {};
  const first = ["read", "scan", "lazy_emit", "boot", "lazy_load", "record", "lazy_destroy", "slim_emit"].reduce((t, n) => t + (st(n).wall_ms || 0), 0);
  const peak1 = st("slim_emit").peak_private_kb / 1024;
  const cached = run(["player-slim-cached", prefix]);
  const peak2 = Math.max(0, ...cached.filter((r) => r.stage !== "after_destroy").map((r) => r.peak_private_kb || 0)) / 1024;
  const lazyCmp = same(join(ROOT, `${prefix}.lazy.js`), join(ROOT, `${ref}/${name}.lazy.js`)), slimCmp = same(join(ROOT, `${prefix}.slim.js`), join(ROOT, `${ref}/${name}.slim.js`));
  const ok = rows.length > 0 && rows.every((r) => r.ok) && cached.length > 0 && cached.every((r) => r.ok) && st("n_x100").value === st("n_x100", cached).value;
  if (!ok || lazyCmp !== "identical" || slimCmp !== "identical") bad++;
  const rec = { engine: st("boot").engine, arch: st("scan").arch, player: name, entry: (st("scan").value || "").split(",")[0], scan_ms: st("scan").wall_ms, lazy_emit_ms: st("lazy_emit").wall_ms, lazy_load_ms: st("lazy_load").wall_ms, record_ms: st("record").wall_ms, slim_emit_ms: st("slim_emit").wall_ms,
    first_run_total_ms: first, first_run_peak_private_kb: st("slim_emit").peak_private_kb, lazy_vs_prototype: lazyCmp, slim_vs_prototype: slimCmp, slim_bytes: parseInt(st("slim_emit").value) || null,
    cached_boot_ms: st("boot", cached).wall_ms, cached_load_ms: st("slim_load", cached).wall_ms, cached_n_first_ms: st("n_first", cached).wall_ms, cached_peak_private_kb: peak2 * 1024, ok, error: (rows.concat(cached).find((r) => !r.ok) || {}).value || null };
  if (out) appendFileSync(join(ROOT, out), JSON.stringify(rec) + "\n");
  console.log(`| ${name.replace("player-", "")} | ${rec.entry.replace("entry ", "")} | ${f1(rec.scan_ms)} | ${f1(rec.lazy_emit_ms)} | ${f1(rec.lazy_load_ms)} | ${f1(rec.record_ms)} | ${f1(rec.slim_emit_ms)} | ${f1(first)} | ${f1(peak1)} | ${lazyCmp} | ${slimCmp} | ${f1(rec.cached_boot_ms + rec.cached_load_ms)} | ${f1(rec.cached_n_first_ms)} | ${f1(peak2)} | ${ok ? "yes" : "NO " + String(rec.error).slice(0, 100)} |`);
}
process.exit(bad ? 1 : 0);
